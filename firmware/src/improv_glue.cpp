// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// improv_glue.cpp — Improv über den USB-Serial-JTAG des ESP32-C6.
//
// Improv läuft über dieselbe Schnittstelle, über die geflasht wird; beim
// C6 ist das der USB-Serial-JTAG-Controller (die UART0-Pins GPIO16/17
// führen hier zum Funkmodul).  Den Treiber besitzt sink_usb; dieser Glue hängt nur einen
// Tap an und schreibt über dessen API zurück.
//
//   - Solange das Fenster offen ist, gehören die Bytes vom Host dem Tap.
//     Der SerialFilter der Lib trennt Improv-Rahmen ab.  Alles andere
//     sammelt usb_tap_fn und gibt es je Aufruf in einem Stück über
//     sink_usb_forward() ans Modul.  Kein Improv-Rahmen erreicht das
//     Modul, auch nicht SSID und Passwort darin.
//   - Der Filter hält Bytes, die wie der Anfang von "IMPROV" aussehen,
//     bis zum nächsten Byte zurück.  Bei Stille (sink_usb ruft den Tap
//     dann mit len 0) gibt usb_tap_fn sie frei; sonst bliebe ein Rahmen
//     der CCU, der zufällig auf 'I' (0x49) endet, unvollständig liegen.
//   - Improv-Rahmen gehen über einen StreamBuffer an improv_task, der als
//     einziger die Lib aufruft (feedBytes und tick): Die Lib ist nicht
//     für zwei Tasks zugleich gebaut.
//
// Nur Improv-Rahmen verlängern das Fenster, nicht jedes Byte vom Host:
// Über denselben Port spricht womöglich schon die CCU mit dem Modul.
// Zählte jedes Byte, bliebe das Fenster bis zur Obergrenze von 1 h offen.
// Aus demselben Grund übernimmt Improv die Steuerung des WLAN
// (net_set_external_control) erst mit dem ersten Improv-Rahmen; ohne
// Improv-Verkehr ruht der eigene Reconnect nie.
//
// Eine Weboberfläche hat diese Firmware nicht.  Als Geräte-URL (in ESP Web
// Tools „Visit Device“) meldet sie deshalb die Seite des Web-Flashers mit
// ihrer IP-Adresse (DEVICE_URL); die Seite zeigt die Adresse an.

#include "improv_glue.h"
#include "net.h"
#include "sink_usb.h"

#include "improv_wifi/improv_wifi.h"
#include "improv_wifi/idf_backend.h"
#include "improv_wifi/types.h"

#include "esp_app_desc.h"
#include "version.h"

#include "improv_wifi/serial_filter.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

#include <cstdint>
#include <cstring>

static const char *TAG = "improv";

namespace ipw = improv_wifi;

namespace {

constexpr uint32_t    WRITE_TIMEOUT_MS = 100;
// Das Fenster schließt nach so viel Stille ohne Improv-Rahmen, gezählt
// ab dem Start bzw. ab dem letzten Rahmen:
//   - ohne Zugangsdaten 120 s (Ersteinrichtung),
//   - mit Zugangsdaten   30 s (Wechsel des WLAN).
// windowMs der Lib steht auf der Obergrenze; das eigentliche Fenster
// steuert improv_task.
constexpr uint32_t    IDLE_MS_FRESH      = 120 * 1000;
constexpr uint32_t    IDLE_MS_HASCREDS   =  30 * 1000;
constexpr uint32_t    LIB_WINDOW_MS_CAP  =  60 * 60 * 1000;  // 1 h hard-cap

constexpr size_t      RX_STREAM_BYTES  = 512;   // mehr als ein Improv-Rahmen (max. ~260 B)

// docs/index.html liest die Adresse.  Was hinter dem '#' steht, schickt der
// Browser nicht an den Server.
constexpr char        DEVICE_URL[]     = "https://tostmann.github.io/HmXIAO/#ip={LOCAL_IPV4}";

ipw::EspIdfWiFiBackend *s_backend          = nullptr;
ipw::ImprovWiFi        *s_inst             = nullptr;
bool                    s_inited           = false;
uint32_t                s_idle_ms          = IDLE_MS_FRESH;

// Nur improv_task schreibt (nach dem Start):
int64_t                 s_last_activity_us = 0;   // letzter Improv-Rahmen, sonst Boot
bool                    s_session          = false; // erster Improv-Rahmen gesehen

// Nur der RX-Task von sink_usb (über den Tap) fasst diese an:
ipw::SerialFilter       s_filter;
uint32_t                s_fed              = 0;   // Bytes in den Filter
uint32_t                s_out              = 0;   // Bytes aus dem Filter (beide Ausgänge)
StreamBufferHandle_t    s_rx_stream        = nullptr;

// Sammelt, was der Filter während eines feed() ans Modul gibt.  Der Filter
// reicht jedes Byte einzeln weiter.  Einzeln an den UART gegeben, belegt
// jedes im Sendepuffer des Treibers 32 B (Beschreibungseintrag 20 B,
// Datenkopf 8 B, Daten auf 4 B aufgerundet; IDF 5.5.3), und solange das
// Fenster offen war, gingen USB-Stöße über rund 4,2 KB verloren (0.1.4).
// sink_usb liest je Aufruf höchstens 256 B, dazu kommen bis zu 5
// zurückgehaltene Bytes.  Wird der Puffer trotzdem voll, geht er vorher
// hinaus.
constexpr size_t        FWD_BATCH          = 320;
uint8_t                 s_fwd[FWD_BATCH];
size_t                  s_fwd_n            = 0;

const char              MAGIC[]            = "IMPROV";

void write_fn(const uint8_t *data, size_t len, void * /*user*/)
{
    if (!data || len == 0) return;
    sink_usb_write(data, len, WRITE_TIMEOUT_MS);
}

void fwd_flush()
{
    if (s_fwd_n == 0) return;
    sink_usb_forward(s_fwd, s_fwd_n);
    s_fwd_n = 0;
}

// Ausgänge des Filters — beide laufen im RX-Task von sink_usb.
void filter_to_module(const uint8_t *d, size_t n, void * /*user*/)
{
    s_out += static_cast<uint32_t>(n);
    while (n > 0) {
        if (s_fwd_n == FWD_BATCH) fwd_flush();
        const size_t k = n < FWD_BATCH - s_fwd_n ? n : FWD_BATCH - s_fwd_n;
        memcpy(s_fwd + s_fwd_n, d, k);
        s_fwd_n += k;
        d       += k;
        n       -= k;
    }
}

void filter_to_improv(const uint8_t *d, size_t n, void * /*user*/)
{
    // Läuft der StreamBuffer über (improv_task hängt), geht der Rest des
    // Rahmens verloren; der Host wiederholt dann.  Nie blockieren: Das
    // hier hält sonst den Datenweg zum Modul an.
    if (s_rx_stream) xStreamBufferSend(s_rx_stream, d, n, 0);
    s_out += static_cast<uint32_t>(n);
}

// Tap aus sink_usb — läuft in dessen RX-Task.  Ihm gehören die Bytes,
// solange er hängt: Was kein Improv ist, gibt der Filter ans Modul weiter.
void usb_tap_fn(const uint8_t *data, size_t len, void * /*ctx*/)
{
    if (data && len) {
        s_fed += static_cast<uint32_t>(len);
        s_filter.feed(data, len);
        fwd_flush();   // was der Filter ans Modul gab, in einem Stück
        return;
    }

    // Stille: Was der Filter noch zurückhält, freigeben.  Er hält nur im
    // Magic-Zustand zurück, und dann genau die ersten `held` Zeichen von
    // "IMPROV" (1 bis 5) — Kopf und Rumpf eines Rahmens gibt er sofort
    // weiter.  Die Bytes stehen also fest, eine Kopie braucht es nicht.
    const uint32_t held = s_fed - s_out;
    if (held == 0) return;
    if (held < sizeof(MAGIC) - 1) {
        sink_usb_forward(reinterpret_cast<const uint8_t *>(MAGIC), held);
    } else {
        // Kann nach dem Code des Filters nicht vorkommen.  Nicht raten,
        // welche Bytes das wären: verwerfen und laut sagen.
        ESP_LOGE(TAG, "filter holds %u bytes, expected at most 5 — dropped",
                 static_cast<unsigned>(held));
    }
    s_filter.reset();
    s_out = s_fed;
}

void on_error_cb(ipw::Error e, void * /*user*/)
{
    ESP_LOGW(TAG, "improv error 0x%02x", static_cast<unsigned>(e));
}

void on_connected_cb(const char *ssid, const char *psk, void * /*user*/)
{
    ESP_LOGI(TAG, "provisioned to '%s' — persisting in hmxiao NVS",
             ssid ? ssid : "?");
    esp_err_t err = net_persist_creds(ssid ? ssid : "", psk ? psk : "");
    if (err != ESP_OK) {
        // Die Station ist verbunden, aber der NVS-Eintrag fehlt: Nach dem
        // nächsten Start wartet sie wieder auf Improv.  Die Lib hat den
        // Erfolg schon gemeldet; mehr als das Log bleibt nicht.
        ESP_LOGE(TAG, "net_persist_creds failed (%s) — credentials NOT stored",
                 esp_err_to_name(err));
    }
    // Kein Neustart: Die Lib hat die Station schon verbunden.  Nach dem
    // nächsten Start ist das Fenster 30 s lang, kurz, aber nicht zu — ein
    // WLAN-Wechsel bleibt über USB jederzeit möglich.
}

void improv_task(void * /*arg*/)
{
    uint8_t buf[64];
    while (true) {
        const int64_t  now_us = esp_timer_get_time();
        const uint32_t now_ms = static_cast<uint32_t>(now_us / 1000);
        s_inst->tick(now_ms);

        // Offen, solange der letzte Improv-Rahmen weniger als s_idle_ms
        // zurückliegt und die Lib ihre Obergrenze (1 h) nicht erreicht hat.
        const int64_t idle_us = now_us - s_last_activity_us;
        const bool    expired = idle_us > static_cast<int64_t>(s_idle_ms) * 1000;
        if (!s_inst->isArmed() || expired) {
            ESP_LOGI(TAG, "window closed (idle %us, lib_armed=%d)",
                     static_cast<unsigned>(idle_us / 1000000),
                     static_cast<int>(s_inst->isArmed()));
            // Abhängen führt der RX-Task von sink_usb aus, nach einem
            // letzten Freigabe-Aufruf.  Der Treiber bleibt installiert:
            // sink_usb braucht ihn für den Datenstrom zum Modul.
            sink_usb_set_tap(nullptr, nullptr);
            // Nur zurückgeben, was genommen wurde: Ohne Improv-Rahmen hat
            // net die Steuerung nie abgegeben.
            if (s_session) net_set_external_control(false);
            break;
        }

        const size_t got = xStreamBufferReceive(s_rx_stream, buf, sizeof(buf),
                                                pdMS_TO_TICKS(100));
        if (got > 0) {
            // Nur Improv-Rahmen landen hier (SerialFilter), also zählt nur
            // Improv-Verkehr als Aktivität.
            s_last_activity_us = esp_timer_get_time();
            if (!s_session) {
                // Erst jetzt dem eigenen Reconnect das Steuer abnehmen —
                // die Lib verbindet gleich selbst neu.
                s_session = true;
                net_set_external_control(true);
            }
            s_inst->feedBytes(buf, got);
        }
    }
    vTaskDelete(nullptr);
}

}  // namespace

extern "C" esp_err_t improv_init(void)
{
    if (s_inited) return ESP_OK;

    // Den USB-Serial-JTAG-Treiber besitzt sink_usb; der muss vorher
    // initialisiert sein (main ruft sink_usb_init() davor).
    s_rx_stream = xStreamBufferCreate(RX_STREAM_BYTES, 1);
    if (!s_rx_stream) {
        ESP_LOGE(TAG, "xStreamBufferCreate failed");
        return ESP_ERR_NO_MEM;
    }
    s_filter.setSinks(&filter_to_module, nullptr, &filter_to_improv, nullptr);

    // Lib-Backend + Instanz statisch — Lebensdauer = Programm.
    static ipw::EspIdfWiFiBackend s_be;
    s_backend = &s_be;

    s_idle_ms = net_has_creds() ? IDLE_MS_HASCREDS : IDLE_MS_FRESH;
    s_last_activity_us = esp_timer_get_time();

    ipw::Config c;
    c.backend                  = s_backend;
    c.write                    = &write_fn;
    c.userCtx                  = nullptr;
    c.windowMs                 = LIB_WINDOW_MS_CAP;
    c.device.chipFamily        = ipw::ChipFamily::Esp32C6;
    c.device.firmwareName      = FW_NAME;
    c.device.firmwareVersion   = esp_app_get_description()->version;
    c.device.deviceName        = FW_NAME;
    c.device.deviceUrl         = DEVICE_URL;
    c.onError                  = &on_error_cb;
    c.onConnected              = &on_connected_cb;

    static ipw::ImprovWiFi s_improv_inst{c};
    s_inst = &s_improv_inst;

    // net_set_external_control(true) erst mit dem ersten Improv-Rahmen
    // (improv_task), nicht hier: Ohne Provisionierung soll der eigene
    // Reconnect nie ruhen.

    // Tap erst setzen, wenn die Lib-Instanz steht — sonst könnte der
    // RX-Task von sink_usb in eine halb gebaute Instanz feeden.
    sink_usb_set_tap(&usb_tap_fn, nullptr);

    BaseType_t r = xTaskCreate(&improv_task, "improv", 4096, nullptr, 4, nullptr);
    if (r != pdPASS) {
        ESP_LOGE(TAG, "xTaskCreate failed");
        return ESP_FAIL;
    }

    s_inited = true;
    ESP_LOGI(TAG, "improv-serial armed on usb-serial-jtag: idle-timeout=%us "
                  "(creds %spresent), extends on Improv frames only",
             static_cast<unsigned>(s_idle_ms / 1000),
             net_has_creds() ? "" : "not ");
    return ESP_OK;
}
