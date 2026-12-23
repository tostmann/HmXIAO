// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// bridge.c — Vermittlung zwischen Quelle und Sinks, mit Sende-Lock.
// Beschreibung in bridge.h.

#include "bridge.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "bridge";

static struct {
    source_t          *source;
    sink_t            *sinks[BRIDGE_MAX_SINKS];
    char               sink_ids[BRIDGE_MAX_SINKS][BRIDGE_SINK_ID_MAXLEN];
    size_t             sink_count;
    SemaphoreHandle_t  mtx;            // schützt alles hier
    int                tx_owner_idx;   // -1: niemand
    int64_t            tx_last_us;     // Ende des letzten Sendens (letztes Byte auf der Leitung)
    uint32_t           tx_rejected[BRIDGE_MAX_SINKS];
} s_br;

static const char *sink_name_locked(int idx)
{
    return (idx >= 0 && s_br.sink_ids[idx][0]) ? s_br.sink_ids[idx] : "-";
}

void bridge_init(void)
{
    memset(&s_br, 0, sizeof(s_br));
    s_br.mtx          = xSemaphoreCreateMutex();
    s_br.tx_owner_idx = -1;
}

void bridge_attach_source(source_t *src)
{
    if (!src) return;
    xSemaphoreTake(s_br.mtx, portMAX_DELAY);
    s_br.source      = src;
    src->rx_sink     = bridge_on_source_rx;
    src->rx_sink_ctx = NULL;
    xSemaphoreGive(s_br.mtx);
    ESP_LOGI(TAG, "source attached: %s", source_describe(src));
}

esp_err_t bridge_attach_sink(sink_t *sink, const char *short_id)
{
    if (!sink) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_br.mtx, portMAX_DELAY);
    if (s_br.sink_count >= BRIDGE_MAX_SINKS) {
        xSemaphoreGive(s_br.mtx);
        return ESP_ERR_NO_MEM;
    }
    size_t idx = s_br.sink_count++;
    s_br.sinks[idx] = sink;
    strlcpy(s_br.sink_ids[idx], short_id ? short_id : "", BRIDGE_SINK_ID_MAXLEN);
    xSemaphoreGive(s_br.mtx);
    ESP_LOGI(TAG, "sink attached: %s ('%s')", sink_describe(sink), s_br.sink_ids[idx]);
    return ESP_OK;
}

void bridge_on_source_rx(void *ctx, const uint8_t *data, size_t len)
{
    (void)ctx;
    if (!data || !len) return;

    // Liste unter dem Mutex kopieren, Sinks ohne ihn aufrufen: Ein Sink,
    // der in einen Socket schreibt, soll andere Aufrufe nicht aufhalten.
    sink_t *snap[BRIDGE_MAX_SINKS];
    xSemaphoreTake(s_br.mtx, portMAX_DELAY);
    size_t n = s_br.sink_count;
    memcpy(snap, s_br.sinks, n * sizeof(sink_t *));
    xSemaphoreGive(s_br.mtx);

    for (size_t i = 0; i < n; i++) {
        sink_on_source_rx(snap[i], data, len);
    }
}

esp_err_t bridge_tx_to_source(sink_t *who, const uint8_t *data, size_t len)
{
    xSemaphoreTake(s_br.mtx, portMAX_DELAY);
    source_t *src = s_br.source;
    if (!src || !source_ready(src)) {
        xSemaphoreGive(s_br.mtx);
        return ESP_ERR_INVALID_STATE;
    }

    int me = -1;
    for (size_t i = 0; i < s_br.sink_count; i++) {
        if (s_br.sinks[i] == who) { me = (int)i; break; }
    }
    const int64_t now  = esp_timer_get_time();
    const bool    free = s_br.tx_owner_idx < 0 ||
                         (now - s_br.tx_last_us) > BRIDGE_TX_IDLE_US;
    if (me < 0 || !(free || me == s_br.tx_owner_idx)) {
        uint32_t rej = 0;
        if (me >= 0) rej = ++s_br.tx_rejected[me];
        const char *mine  = sink_name_locked(me);
        const char *owner = sink_name_locked(s_br.tx_owner_idx);
        xSemaphoreGive(s_br.mtx);
        if ((rej & 63u) == 1u) {   // eine Zeile je 64 Ablehnungen
            ESP_LOGW(TAG, "TX from '%s' rejected, '%s' holds the lock (#%u)",
                     mine, owner, (unsigned)rej);
        }
        return BRIDGE_ERR_TX_LOCKED;
    }
    if (me != s_br.tx_owner_idx) {
        ESP_LOGI(TAG, "TX lock: '%s' (was '%s')",
                 sink_name_locked(me), sink_name_locked(s_br.tx_owner_idx));
        s_br.tx_owner_idx = me;
    }
    // Zeitstempel schon beim Ergreifen setzen: Sonst sähe ein zweiter
    // Sink während eines langsamen source_tx() noch den alten Wert und
    // hielte den Lock für frei.  Nach dem Senden rückt er auf das Ende des
    // Sendens vor.
    s_br.tx_last_us = now;
    xSemaphoreGive(s_br.mtx);

    esp_err_t err = source_tx(src, data, len);
    if (err == ESP_OK) {
        // Die 5 s zählen ab dem letzten Byte auf der Leitung, nicht ab dem
        // Einreihen: Der Sendepuffer des UART hält bis rund 0,7 s zurück.
        const int64_t t    = esp_timer_get_time();
        const int64_t done = source_tx_done_at(src);
        xSemaphoreTake(s_br.mtx, portMAX_DELAY);
        s_br.tx_last_us = done > t ? done : t;
        xSemaphoreGive(s_br.mtx);
    }
    return err;
}
