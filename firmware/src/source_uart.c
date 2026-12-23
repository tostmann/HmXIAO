// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// source_uart.c — HM-MOD-RPI-PCB an UART1, durchreichend.  Siehe source_uart.h.

#include "source_uart.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/uart.h"

static const char *TAG = "src-uart";

#define PIN_TX          16   // D6, zugleich U0TXD des C6: Dorthin schreibt das ROM beim Start
#define PIN_RX          17   // D7
#define PIN_RST         0    // D0, aktiv Low
#define UART_NUM        UART_NUM_1
#define BAUD            115200
#define UART_RX_BUF     2048
#define UART_TX_BUF     8192 // entkoppelt USB und UDP vom Takt des UART (op_tx)
#define TX_PIECE        256  // op_tx schreibt in Stücken bis zu dieser Größe,
#define TX_PIECE_MIN    32   // kleinere nur am Ende eines Aufrufs
#define UART_BYTE_US    ((10 * 1000000 + BAUD - 1) / BAUD)   // 8N1: 10 Bit, 87 µs
#define RX_CHUNK        256
#define RST_PHASE_MS    50   // Low, High, Eingang — je 50 ms wie generic_raw_uart
                             // (piVCCU, generic_raw_uart_reset_radio_module)
#define RST_DRAIN_MS    1000 // höchstens so lange vor dem Puls auf den Sendepuffer warten;
                             // voll sind es 8192 B x 10 Bit / 115200 Baud = 711 ms
#define BOOT_SETTLE_MS  300  // nach dem UART-Start, vor dem ersten Puls

static struct {
    source_t          source;
    SemaphoreHandle_t tx_mtx;         // ein Schreiber zur Zeit; der Reset hält ihn auch
    SemaphoreHandle_t rst_mtx;        // Startpuls und T_RESET nie gleichzeitig
    size_t            tx_room_empty;  // uart_get_tx_buffer_free_size() bei leerem Puffer
} S;

// ───── Senden ───────────────────────────────────────────────────────────
//
// Der Treiber hat einen Sendepuffer (UART_TX_BUF), damit USB und UDP nicht
// im Takt des UART warten müssen.  Ist er voll, wartet uart_write_bytes()
// aber nicht schlafend, sondern fragt in einer Schleife nach Platz (IDF
// 5.5.3, uart.c, uart_tx_all).  Der schreibende Task — usb-rx hat
// Priorität 5 — hielte dann die CPU, und alles darunter (hb_rx, Improv,
// Netzwächter) stünde, solange der Rechner mehr schickt, als der UART
// sendet.  Deshalb schreibt op_tx() in Stücken, jedes erst, wenn der
// Treiber Platz dafür meldet (uart_get_tx_buffer_free_size), und schläft
// dazwischen.
//
// Ein Stück ist höchstens halb so groß wie der gemeldete Platz.  Die
// Meldung zählt den freien Platz am Ende und am Anfang des Rings zusammen,
// jeder Eintrag im Ring liegt aber an einem Stück.  Ist der freie Teil am
// Anfang größer, legt uart_tx_all() das Stück dorthin, so viel hineinpasst,
// und lässt das Ende leer.  Bleibt etwas übrig, ist der Ring voll, und die
// Schleife dreht, bis die ISR einen Eintrag ganz in den FIFO übernommen hat
// (256 B bei 115200 Baud: rund 20 ms).  Mit Platz >= 2 x Stück kommt das in
// keiner Stellung des Rings vor; nachgerechnet für IDF 5.5.3 und Ringe von
// 4096 und 8192 B über alle Stellungen und Stückgrößen bis 256 B.  Unter
// TX_PIECE_MIN geht ein Stück nur am Ende eines Aufrufs; sonst wartet
// op_tx(), bis 2 x TX_PIECE_MIN gemeldet sind.
//
// s_done_at schätzt, wann das zuletzt eingereihte Byte die Leitung
// verlassen hat: 8N1 sind 10 Bit je Byte, und der UART sendet ohne Pause,
// solange etwas im Puffer liegt.  Die Bridge zählt ihren Sende-Lock ab
// diesem Zeitpunkt (source_tx_done_at), nicht ab dem Einreihen.

static portMUX_TYPE s_done_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t      s_done_at;

// Wartet auf Platz und gibt die Größe des nächsten Stücks zurück: höchstens
// want, höchstens die Hälfte des Platzes, wenigstens TX_PIECE_MIN (oder want,
// wenn das weniger ist).
static size_t tx_wait_piece(size_t want)
{
    const size_t least = want < TX_PIECE_MIN ? want : TX_PIECE_MIN;
    size_t room = 0;
    for (;;) {
        if (uart_get_tx_buffer_free_size(UART_NUM, &room) != ESP_OK) return want;
        if (room >= 2 * least) return room / 2 < want ? room / 2 : want;
        vTaskDelay(1);   // 1 ms (CONFIG_FREERTOS_HZ 1000): rund 11 Byte gehen derweil hinaus
    }
}

static void tx_done_add(size_t n)
{
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_done_mux);
    if (s_done_at < now) s_done_at = now;
    s_done_at += (int64_t)n * UART_BYTE_US;
    portEXIT_CRITICAL(&s_done_mux);
}

// Warten, bis alles Eingereihte die Leitung verlassen hat: erst bis der
// Ring des Treibers leer ist (uart_wait_tx_done sieht nur FIFO und
// Schieberegister), dann auf diese beiden.  Nur mit tx_mtx aufrufen, sonst
// kommt währenddessen Neues dazu.
static esp_err_t tx_drain(uint32_t timeout_ms)
{
    const int64_t end = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    size_t room = 0;
    while (uart_get_tx_buffer_free_size(UART_NUM, &room) == ESP_OK && room < S.tx_room_empty) {
        if (esp_timer_get_time() >= end) return ESP_ERR_TIMEOUT;
        vTaskDelay(1);
    }
    const int64_t left_ms = (end - esp_timer_get_time()) / 1000;
    return uart_wait_tx_done(UART_NUM, pdMS_TO_TICKS(left_ms > 0 ? (uint32_t)left_ms : 0));
}

// ───── Reset ────────────────────────────────────────────────────────────

esp_err_t source_uart_reset_module(void)
{
    if (!S.rst_mtx || !S.tx_mtx) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(S.rst_mtx, portMAX_DELAY);

    // Erst hinaus, was schon für das Modul eingereiht ist, und bis nach dem
    // Puls nichts Neues annehmen.  Sonst liefen Bytes aus dem Sendepuffer
    // während und nach dem Puls ins Modul.  So bleibt die Reihenfolge, in
    // der gesendet wurde: alles davor vor dem Reset, alles danach danach.
    xSemaphoreTake(S.tx_mtx, portMAX_DELAY);
    esp_err_t drained = tx_drain(RST_DRAIN_MS);
    if (drained != ESP_OK) {
        ESP_LOGW(TAG, "TX not drained before reset (%s)", esp_err_to_name(drained));
    }

    // Pegel setzen, bevor der Pin Ausgang wird: kein Zwischenzustand.
    gpio_set_level(PIN_RST, 0);
    gpio_config_t out = {
        .pin_bit_mask = 1ULL << PIN_RST,
        .mode         = GPIO_MODE_OUTPUT,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&out);
    vTaskDelay(pdMS_TO_TICKS(RST_PHASE_MS));

    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(RST_PHASE_MS));

    // Loslassen als Eingang mit Pull-up, wie generic_raw_uart (dort ohne
    // Pull-up).  Auf HmXIAO hält R2 4k7 die Leitung ohnehin oben; der
    // interne Pull-up deckt den Kabelaufbau ohne R2 ab.  Ob das Modul selbst
    // einen Pull-up hat, ist nicht dokumentiert.
    gpio_config_t in = {
        .pin_bit_mask = 1ULL << PIN_RST,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&in);
    vTaskDelay(pdMS_TO_TICKS(RST_PHASE_MS));

    xSemaphoreGive(S.tx_mtx);
    xSemaphoreGive(S.rst_mtx);
    ESP_LOGI(TAG, "module reset (GPIO%d)", PIN_RST);
    return ESP_OK;
}

// ───── source_t ─────────────────────────────────────────────────────────

static esp_err_t op_tx(source_t *src, const uint8_t *data, size_t len)
{
    (void)src;
    if (!data || !len) return ESP_ERR_INVALID_ARG;
    esp_err_t err = ESP_OK;
    xSemaphoreTake(S.tx_mtx, portMAX_DELAY);
    for (size_t off = 0; off < len; ) {
        const size_t want  = len - off < TX_PIECE ? len - off : TX_PIECE;
        const size_t piece = tx_wait_piece(want);
        if (uart_write_bytes(UART_NUM, data + off, piece) != (int)piece) {
            err = ESP_FAIL;
            break;
        }
        tx_done_add(piece);
        off += piece;
    }
    xSemaphoreGive(S.tx_mtx);
    return err;
}

static int64_t op_tx_done_at(source_t *src)
{
    (void)src;
    portENTER_CRITICAL(&s_done_mux);
    const int64_t t = s_done_at;
    portEXIT_CRITICAL(&s_done_mux);
    return t;
}

static bool op_ready(source_t *src)
{
    (void)src;
    return true;   // durchreichend: Der Client entscheidet, was er sendet
}

static esp_err_t op_reset(source_t *src)
{
    (void)src;
    return source_uart_reset_module();
}

static const char *op_describe(source_t *src)
{
    (void)src;
    return "UART HM-MOD-RPI-PCB (passthrough)";
}

static const struct source_ops UART_OPS = {
    .tx         = op_tx,
    .tx_done_at = op_tx_done_at,
    .ready      = op_ready,
    .reset      = op_reset,
    .describe   = op_describe,
};

// ───── Tasks ────────────────────────────────────────────────────────────

// Bytes vom Modul unverändert an die Bridge — Bootloader-Banner wie
// Applikations-Rahmen; was gerade kommt, entscheidet der Client.
//
// Erst auf ein Byte warten, dann holen, was schon im Puffer liegt.  Ein
// uart_read_bytes() über den ganzen Puffer mit Wartezeit kehrt dagegen
// erst zurück, wenn der Puffer voll ist oder nach dem letzten Byte die
// ganze Wartezeit verstrichen ist (IDF 5.5, uart.c) — jede Antwort des
// Moduls käme so um diese Zeit verspätet bei der Zentrale an.  Der
// Treiber reicht Bytes nach RX-Timeout der Hardware weiter (10 Zeichen,
// bei 115200 Baud rund 1 ms) oder wenn der FIFO fast voll ist.
static void uart_rx_task(void *arg)
{
    (void)arg;
    static uint8_t buf[RX_CHUNK];
    while (1) {
        int rd = uart_read_bytes(UART_NUM, buf, 1, portMAX_DELAY);
        if (rd != 1) continue;
        size_t more = 0;
        uart_get_buffered_data_len(UART_NUM, &more);
        if (more > sizeof(buf) - 1) more = sizeof(buf) - 1;
        if (more) {
            int r2 = uart_read_bytes(UART_NUM, buf + 1, more, 0);
            if (r2 > 0) rd += r2;
        }
        if (S.source.rx_sink) {
            S.source.rx_sink(S.source.rx_sink_ctx, buf, (size_t)rd);
        }
    }
}

// Ein Puls nach dem Start.  Das ROM des C6 schreibt seine Bootmeldungen
// auf U0TXD = GPIO16, und das ist hier die Leitung ins Modul.  Ohne den
// Puls bliebe der Parser des Moduls womöglich mitten in diesem Müll
// stehen.  Der Banner danach fließt zu den Sinks — wer am USB lauscht,
// sieht ihn wie nach jedem anderen Reset.  Damit ist ein Reset des C6 über
// USB (RTS, ESP32-C6 TRM Tab. 32.4-2) zugleich ein Reset des Moduls: der
// Weg für einen USB-Client, der das Modul zurücksetzen will.
static void boot_reset_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(BOOT_SETTLE_MS));
    source_uart_reset_module();
    vTaskDelete(NULL);
}

// ───── Start ────────────────────────────────────────────────────────────

source_t *source_uart_init(void)
{
    memset(&S, 0, sizeof(S));
    S.tx_mtx          = xSemaphoreCreateMutex();
    S.rst_mtx         = xSemaphoreCreateMutex();
    S.source.ops      = &UART_OPS;
    S.source.short_id = "uart";
    if (!S.tx_mtx || !S.rst_mtx) {
        ESP_LOGE(TAG, "mutex create failed");
        return NULL;
    }

    const uart_config_t uc = {
        .baud_rate  = BAUD,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    if (uart_driver_install(UART_NUM, UART_RX_BUF, UART_TX_BUF, 0, NULL, 0) != ESP_OK ||
        uart_param_config(UART_NUM, &uc) != ESP_OK ||
        uart_set_pin(UART_NUM, PIN_TX, PIN_RX,
                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
        ESP_LOGE(TAG, "UART1 setup failed");
        return NULL;
    }
    uart_flush_input(UART_NUM);
    // Noch hat niemand geschrieben: Das ist der Wert für „Puffer leer“.
    uart_get_tx_buffer_free_size(UART_NUM, &S.tx_room_empty);
#ifdef HMXIAO_TEST_UART_LOOPBACK
    // Nur für den Prüfstand ohne Funkmodul (env hmxiao_loopback): TX intern
    // auf RX, damit jeder Weg zum Modul als Echo zurückkommt.
    uart_set_loop_back(UART_NUM, true);
    ESP_LOGW(TAG, "UART loopback active (test build)");
#endif

    xTaskCreate(uart_rx_task,    "src-uart-rx",  4096, NULL, 5, NULL);
    xTaskCreate(boot_reset_task, "src-uart-rst", 2048, NULL, 4, NULL);

    ESP_LOGI(TAG, "UART1 TX GPIO%d RX GPIO%d %d baud, RST GPIO%d, TX buffer %u B (%u B free)",
             PIN_TX, PIN_RX, BAUD, PIN_RST, (unsigned)UART_TX_BUF, (unsigned)S.tx_room_empty);
    return &S.source;
}
