// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// sink_usb.c — Funkmodul über USB, auf dem USB-Serial-JTAG des C6.
//
// Entwurf und Begründung stehen in sink_usb.h.  Kurz: ein Treiber, ein
// Besitzer, zwei Mitleser (Bridge und — während des Windows — Improv).

#include "sink_usb.h"
#include "bridge.h"
#include "source_uart.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "driver/usb_serial_jtag.h"
#include "soc/soc.h"
#include "soc/usb_serial_jtag_reg.h"

static const char *TAG = "sink-usb";

// Der Treiber puffert selbst.  RX großzügig: Die ISR des IDF-Treibers legt
// jedes USB-Paket ohne Prüfung in den Ringpuffer (usb_serial_jtag.c,
// xRingbufferSendFromISR); passt es nicht mehr hinein, ist es weg, der
// Host wird nicht gebremst.  Mit 1 KB gingen Stöße über rund 1,2 KB verloren
// (Prüfstand 21.12.2026).
#define USB_RX_BUF      4096
#define USB_TX_BUF      1024
#define USB_READ_CHUNK  256

static struct {
    sink_t                  self;
    sink_usb_stats_t        stats;
    volatile sink_usb_tap_t tap;
    void * volatile         tap_ctx;
    volatile bool           tap_detach;   // Abhängen angefordert, RX-Task führt aus
    bool                    started;
} S;

// ───── sink-Interface ───────────────────────────────────────────────────

// Bytes vom Modul → Host.  Läuft synchron in der RX-Pumpe des UART, und
// die versorgt auch den HB-RF-ETH-Sink.  Deshalb wird hier NIE gewartet:
// Liest kein Host (Port zu, nur WLAN in Betrieb), läuft der Sendepuffer
// voll und wird nie wieder leer (ESP32-C6 TRM §32.4).  Mit Wartezeit
// stünde dann jeder Rahmen des Moduls so lange, auch für das WLAN.
//
// usb_serial_jtag_write_bytes() nimmt einen Aufruf ganz oder gar nicht
// (ein xRingbufferSend), Teilschreiben gibt es also nicht.  Mit lesendem
// Host ist der Puffer nie voll: USB Full Speed leert ihn weit schneller,
// als 115 200 Baud vom Modul nachliefern.
static void usb_on_source_rx(sink_t *sink, const uint8_t *data, size_t len)
{
    (void)sink;
    if (!S.started || !data || len == 0) return;

    if (usb_serial_jtag_write_bytes(data, len, 0) > 0) {
        S.stats.tx_bytes_to_host += (uint32_t)len;
    } else {
        S.stats.tx_dropped += (uint32_t)len;
    }
}

static const char *usb_describe(sink_t *sink)
{
    (void)sink;
    return S.stats.driver_installed ? "usb-serial-jtag" : "usb (not installed)";
}

// ───── Modul-Reset vom Host ─────────────────────────────────────────────

// Stellt der Host die Baudrate auf einen der beiden Werte, heißt das: Modul
// zurücksetzen (sink_usb.h).  Der Controller merkt sich den letzten
// SET_LINE_CODING-Befehl und setzt dafür ein Bit in INT_RAW, auch ohne
// freigegebenen Interrupt.  Der IDF-Treiber benutzt beides nicht.
static bool module_reset_requested(void)
{
    if (!(REG_READ(USB_SERIAL_JTAG_INT_RAW_REG) & USB_SERIAL_JTAG_SET_LINE_CODE_INT_RAW)) return false;
    // Erst löschen, dann lesen: Kommt dazwischen ein neuer Befehl, bleibt
    // sein Bit für die nächste Runde stehen.
    REG_WRITE(USB_SERIAL_JTAG_INT_CLR_REG, USB_SERIAL_JTAG_SET_LINE_CODE_INT_CLR);
    const uint32_t rate = REG_READ(USB_SERIAL_JTAG_SET_LINE_CODE_W0_REG);   // dwDTERate
    return rate == SINK_USB_RESET_BAUD_A || rate == SINK_USB_RESET_BAUD_B;
}

// ───── RX: Host → Modul ─────────────────────────────────────────────────

static void usb_rx_task(void *arg)
{
    (void)arg;
    uint8_t buf[USB_READ_CHUNK];

    while (1) {
        sink_usb_tap_t tap = S.tap;

        // Abhängen hier ausführen, nicht im Task, der es anfordert: Nur so
        // bekommt der Tap seinen letzten Freigabe-Aufruf, bevor er losgelassen
        // wird, und ruft nie zugleich aus zwei Tasks in den Improv-Filter.
        if (tap && S.tap_detach) {
            tap(NULL, 0, S.tap_ctx);
            S.tap        = NULL;
            S.tap_detach = false;
            tap          = NULL;
        }

        // Der Host wartet nach dem Befehl, bis das Modul zurückgesetzt ist.
        // Was er kurz davor schickte, kann erst nach dem Puls hinausgehen.
        if (module_reset_requested()) source_uart_reset_module();

        // Kurz warten: Der Tap gibt nach SINK_USB_TAP_IDLE_MS Stille frei,
        // und der Host soll nicht lange auf seinen Reset warten.
        int got = usb_serial_jtag_read_bytes(buf, sizeof(buf), pdMS_TO_TICKS(SINK_USB_TAP_IDLE_MS));
        if (got <= 0) {
            if (tap) tap(NULL, 0, S.tap_ctx);
            continue;
        }

        S.stats.rx_bytes_from_host += (uint32_t)got;

        // Mit Tap gehören ihm die Bytes; er gibt alles, was kein Improv ist,
        // über sink_usb_forward() weiter.  Ohne Tap direkt ans Modul.  Die
        // Bridge verwirft, solange ein anderer Sink den TX-Lock hält.
        if (tap) tap(buf, (size_t)got, S.tap_ctx);
        else     bridge_tx_to_source(&S.self, buf, (size_t)got);
    }
}

// ───── API ──────────────────────────────────────────────────────────────

static const struct sink_ops USB_OPS = {
    .on_source_rx = usb_on_source_rx,
    .start        = NULL,
    .stop         = NULL,
    .describe     = usb_describe,
};

sink_t *sink_usb_init(void)
{
    if (S.started) return &S.self;

    memset(&S, 0, sizeof(S));
    S.self.ops  = &USB_OPS;
    S.self.user = NULL;

    usb_serial_jtag_driver_config_t cfg = {
        .tx_buffer_size = USB_TX_BUF,
        .rx_buffer_size = USB_RX_BUF,
    };
    esp_err_t err = usb_serial_jtag_driver_install(&cfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "usb_serial_jtag_driver_install failed: %s", esp_err_to_name(err));
        return &S.self;   // Sink bleibt bestehen, nur ohne Treiber
    }
    S.stats.driver_installed = true;
    S.started = true;
    module_reset_requested();   // was vor dem Start kam, zählt nicht

    // Priorität 5 wie die RX-Pumpe des UART, über Improv und dem
    // WLAN-Wächter (je 4).
    if (xTaskCreate(usb_rx_task, "usb-rx", 3072, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "xTaskCreate(usb-rx) failed");
        S.started = false;
        return &S.self;
    }

    ESP_LOGI(TAG, "usb-serial-jtag ready (rx %d B, tx %d B)", USB_RX_BUF, USB_TX_BUF);
    return &S.self;
}

int sink_usb_write(const uint8_t *data, size_t len, uint32_t timeout_ms)
{
    if (!S.stats.driver_installed || !data || len == 0) return 0;
    int w = usb_serial_jtag_write_bytes(data, len, pdMS_TO_TICKS(timeout_ms));
    if (w > 0) S.stats.tx_bytes_to_host += (uint32_t)w;
    return w;
}

void sink_usb_set_tap(sink_usb_tap_t tap, void *ctx)
{
    if (tap) {
        S.tap_ctx    = ctx;
        S.tap_detach = false;
        S.tap        = tap;   // zuletzt, damit der Task nie einen Tap ohne ctx sieht
    } else {
        S.tap_detach = true;  // der RX-Task gibt frei und hängt ab
    }
}

void sink_usb_forward(const uint8_t *data, size_t len)
{
    if (data && len) bridge_tx_to_source(&S.self, data, len);
}

void sink_usb_get_stats(sink_usb_stats_t *out)
{
    if (out) *out = S.stats;
}
