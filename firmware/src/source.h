// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// source_t / sink_t — Quelle und Abnehmer der Bytes des Funkmoduls.
//
// Datenfluss:
//
//   ┌────────────┐  rx (Bytes)       ┌────────┐  fanout  ┌──────────────┐
//   │ source     │ ─────────────────▶│ bridge │─────────▶│ sink[N]      │
//   │ (UART zum  │                   │        │          │ (USB,        │
//   │  Modul)    │◀──────────────────│        │◀─────────│  HB-RF-ETH)  │
//   └────────────┘  tx (Bytes)       └────────┘  tx-req  └──────────────┘
//
// Die source_t ist der UART zum Funkmodul (source_uart).  Ein sink_t ist
// ein Weg zur Zentrale: USB (sink_usb) oder die HB-RF-ETH-Emulation
// (sink_hbrfeth).  Jeder Sink bekommt jedes Byte, das die Quelle liefert,
// und kann selbst Bytes zum Modul schicken.
//
// Quelle und Sinks wissen nichts voneinander; die bridge (bridge.h) hält
// die Verdrahtung und als einzige die Liste der Sinks.

#ifndef HMXIAO_SOURCE_H
#define HMXIAO_SOURCE_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

typedef struct source source_t;
typedef struct sink   sink_t;

// ───── source-Interface ─────────────────────────────────────────────────

// Source-side "wir haben gerade RX-Bytes vom Wire bekommen"-Hook.
// Wird von der Source intern aufgerufen sobald RX-Bytes da sind; die
// Implementation liefert das an `bridge_on_source_rx()`.
typedef void (*source_rx_sink_t)(void *ctx, const uint8_t *data, size_t len);

struct source_ops {
    // Bytes zum Modul schicken.  Darf warten; Ergebnis ESP_OK oder ein
    // Fehler.  Die Implementierung darf intern serialisieren.
    esp_err_t (*tx)(source_t *src, const uint8_t *data, size_t len);

    // Zeitpunkt (esp_timer_get_time, µs), zu dem alles bisher über tx()
    // Angenommene die Leitung verlassen hat oder verlassen haben wird.
    // Fehlt die Funktion oder liefert sie 0: unbekannt.
    int64_t   (*tx_done_at)(source_t *src);

    // True, wenn die Quelle Bytes annimmt.  Solange nicht, verwirft die
    // Bridge, was Sinks senden wollen.
    bool      (*ready)(source_t *src);

    // Setzt das Modul zurück (source_uart: Puls am Reset-Pin).
    esp_err_t (*reset)(source_t *src);

    // Kurzer Text für Log-Ausgaben.
    const char* (*describe)(source_t *src);
};

struct source {
    const struct source_ops *ops;
    source_rx_sink_t         rx_sink;   // gesetzt von bridge_attach_source
    void                    *rx_sink_ctx;
    void                    *user;      // implementation-private
    const char              *short_id;  // "uart" — kurz, stabil
};

// Convenience-Wrappers.
static inline esp_err_t source_tx(source_t *src, const uint8_t *data, size_t len) {
    return src && src->ops && src->ops->tx ? src->ops->tx(src, data, len) : ESP_ERR_INVALID_STATE;
}
static inline int64_t source_tx_done_at(source_t *src) {
    return src && src->ops && src->ops->tx_done_at ? src->ops->tx_done_at(src) : 0;
}
static inline bool source_ready(source_t *src) {
    return src && src->ops && src->ops->ready && src->ops->ready(src);
}
static inline esp_err_t source_reset(source_t *src) {
    return src && src->ops && src->ops->reset ? src->ops->reset(src) : ESP_ERR_NOT_SUPPORTED;
}
static inline const char *source_describe(source_t *src) {
    return src && src->ops && src->ops->describe ? src->ops->describe(src) : "no-source";
}

// ───── sink-Interface ───────────────────────────────────────────────────

struct sink_ops {
    // Die Quelle hat Bytes geliefert; der Sink reicht sie weiter (über
    // USB, als UDP-Typ 7).  Die Bridge ruft das je Sink synchron in der
    // RX-Pumpe des UART.  Ein Sink darf hier NICHT warten: Er hielte die
    // anderen Sinks mit auf.
    void (*on_source_rx)(sink_t *sink, const uint8_t *data, size_t len);

    // Optional: start() legt Tasks und Sockets an, stop() räumt auf.
    esp_err_t (*start)(sink_t *sink);
    esp_err_t (*stop)(sink_t *sink);

    const char *(*describe)(sink_t *sink);
};

struct sink {
    const struct sink_ops *ops;
    void                  *user;
};

static inline void sink_on_source_rx(sink_t *s, const uint8_t *d, size_t n) {
    if (s && s->ops && s->ops->on_source_rx) s->ops->on_source_rx(s, d, n);
}
static inline esp_err_t sink_start(sink_t *s) {
    return s && s->ops && s->ops->start ? s->ops->start(s) : ESP_OK;
}
static inline esp_err_t sink_stop(sink_t *s) {
    return s && s->ops && s->ops->stop ? s->ops->stop(s) : ESP_OK;
}
static inline const char *sink_describe(sink_t *s) {
    return s && s->ops && s->ops->describe ? s->ops->describe(s) : "no-sink";
}

#endif // HMXIAO_SOURCE_H
