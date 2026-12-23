// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// bridge.h — verbindet die Quelle (UART zum Modul) mit N Sinks.
//
// Die Bridge weiß als einzige, welche Sinks an der Quelle hängen; Quelle
// und Sinks kennen einander nicht (source.h).  Eigene Tasks hat sie
// nicht, sie vermittelt nur.
//
//   - Die Quelle liefert Bytes → bridge_on_source_rx() → jeder Sink
//     bekommt sie synchron über on_source_rx.
//   - Ein Sink will Bytes zum Modul → bridge_tx_to_source() → geht
//     durch, wenn die Quelle bereit ist und der Sink den Sende-Lock hält.
//
// Sende-Lock: Das Funkmodul verträgt nur eine Zentrale — sie führt die
// Nachrichtenzähler und den Zustand des Moduls.  Der erste Sink, der
// sendet, bekommt den Lock; 5 s nachdem sein letztes Byte die Leitung
// verlassen hat (geschätzt aus Bytezahl und Baudrate), ist er frei, und
// der nächste bekommt ihn.  So stören sich USB und Netz nicht, wenn nur
// einer von beiden benutzt wird.  Benutzen zwei Zentralen das Modul
// zugleich, hilft das nicht: Antworten des Moduls gehen immer an alle
// Sinks.

#ifndef HMXIAO_BRIDGE_H
#define HMXIAO_BRIDGE_H

#include "source.h"

#define BRIDGE_MAX_SINKS         4
#define BRIDGE_SINK_ID_MAXLEN    16
#define BRIDGE_TX_IDLE_US        5000000     // 5 s ohne Senden: Lock frei

// Sende-Lock gehört einem anderen Sink.
#define BRIDGE_ERR_TX_LOCKED     ESP_ERR_NOT_ALLOWED

// Einmal beim Start, vor allem anderen.
void bridge_init(void);

// Hängt die Quelle an; ab dann gehen ihre Bytes an die Sinks.
void bridge_attach_source(source_t *src);

// Hängt einen Sink an.  short_id ist eine kurze Kennung für Log-Ausgaben
// ("usb", "hbrfeth").  ESP_ERR_NO_MEM, wenn BRIDGE_MAX_SINKS erreicht ist.
esp_err_t bridge_attach_sink(sink_t *sink, const char *short_id);

// Ruft die Quelle aus ihrer RX-Pumpe auf; verteilt an alle Sinks.
void bridge_on_source_rx(void *ctx, const uint8_t *data, size_t len);

// Bytes eines Sinks zum Modul.  who ist der sink_t des Aufrufers.
//   ESP_OK                 — beim UART angekommen
//   ESP_ERR_INVALID_STATE  — keine Quelle oder nicht bereit
//   BRIDGE_ERR_TX_LOCKED   — ein anderer Sink hält den Sende-Lock
//   sonst                  — Fehler der Quelle
esp_err_t bridge_tx_to_source(sink_t *who, const uint8_t *data, size_t len);

#endif // HMXIAO_BRIDGE_H
