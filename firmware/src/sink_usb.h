// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// sink_usb.h — das Funkmodul über USB erreichbar machen.
//
// Auf dem XIAO ESP32-C6 gibt es genau eine USB-Schnittstelle: den
// USB-Serial-JTAG-Controller des Chips (kein USB-OTG wie beim S3).  Sie
// trägt deshalb alles, was über USB läuft:
//
//   - den Datenstrom zum Funkmodul (dieser Sink),
//   - das Improv-Window beim Start (siehe improv_glue),
//   - und sie ist dieselbe Schnittstelle, über die geflasht wird.
//
// Weil ein Treiber nur einmal installiert werden kann, besitzt dieser
// Sink ihn.  Empfangene Bytes gehen an die Bridge, also ans Modul —
// außer solange ein Tap hängt (das Improv-Window): Dann gehören die
// Bytes dem Tap.  Er trennt Improv-Rahmen ab und gibt alles andere über
// sink_usb_forward() ans Modul weiter.  So erreicht kein Improv-Rahmen
// (mit SSID und Passwort darin) das Funkmodul, und das Gerät ist trotzdem
// vom ersten Moment an nutzbar, nicht erst nach Ablauf des Windows.
//
// Antworten von Improv und Bytes des Moduls teilen sich die Richtung zum
// Host.  Jeder Schreibaufruf kommt am Stück an, aber zwischen zwei
// Aufrufen kann das jeweils andere stehen.  Wer Improv spricht, lässt den
// Datenstrom zum Modul so lange ruhen.
//
// Modul-Reset über USB: Ein Reset des C6 (RTS, ESP32-C6 TRM Tab. 32.4-2)
// setzt auch das Modul zurück (source_uart.c), dauert aber rund 1 s und
// trennt das WLAN.  Schneller geht es über die Baudrate.  Für den Datenstrom
// hat sie keine Bedeutung, der Controller überträgt immer mit USB-Tempo.
// Stellt der Host sie auf 134 oder 150 Baud (unter Linux B134 und B150),
// setzt die Firmware nur das Modul zurück.  Es sind zwei Werte, weil der
// Treiber des Hosts (cdc_acm) den Befehl nur schickt, wenn sich etwas
// ändert; für den nächsten Reset nimmt der Host also den anderen.
//
// Eine Konsole gibt es nicht: Die Konsolenpins GPIO16/17 führen zum
// Funkmodul, und USB trägt Nutzdaten.  Nach einer Panic liegt ein Coredump im Flash.

#ifndef HMXIAO_SINK_USB_H
#define HMXIAO_SINK_USB_H

#include "source.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SINK_USB_RESET_BAUD_A  134
#define SINK_USB_RESET_BAUD_B  150

typedef struct {
    uint32_t rx_bytes_from_host;   // Host → Modul
    uint32_t tx_bytes_to_host;     // Modul → Host
    uint32_t tx_dropped;           // Sendepuffer voll (kein Host liest)
    bool     driver_installed;
} sink_usb_stats_t;

// Installiert den USB-Serial-JTAG-Treiber und legt den RX-Task an.
// Muss vor improv_init() laufen, weil Improv den Treiber hier mitbenutzt.
sink_t *sink_usb_init(void);

// Bytes zum Host schreiben.  Auch für improv_glue — damit der Treiber
// genau einen Besitzer hat.  Blockiert höchstens timeout_ms.
int sink_usb_write(const uint8_t *data, size_t len, uint32_t timeout_ms);

// Tap für das Improv-Window.
//
// Solange er hängt, gehören ihm die vom Host empfangenen Bytes: Was kein
// Improv-Verkehr ist, MUSS er über sink_usb_forward() weitergeben.
// Er läuft im RX-Task dieses Sinks, also immer in demselben Task.
//
// len == 0 (data == NULL) heißt: Die Leitung war SINK_USB_TAP_IDLE_MS
// lang still.  Dann gibt der Tap frei, was er noch zurückhält — der
// Improv-Filter hält ein Byte, das wie der Anfang von "IMPROV" aussieht,
// bis zum nächsten Byte zurück, und das käme am Ende eines Rahmens nie.
//
// sink_usb_set_tap(NULL, NULL) hängt ihn ab, aber nicht sofort: Der
// RX-Task ruft ihn noch einmal mit len == 0 und lässt ihn erst dann los.
// So geht kein zurückgehaltenes Byte verloren.
#define SINK_USB_TAP_IDLE_MS  10
typedef void (*sink_usb_tap_t)(const uint8_t *data, size_t len, void *ctx);
void sink_usb_set_tap(sink_usb_tap_t tap, void *ctx);

// Bytes ans Modul weitergeben (für den Tap).  Nur aus dem Tap aufrufen.
void sink_usb_forward(const uint8_t *data, size_t len);

void sink_usb_get_stats(sink_usb_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif // HMXIAO_SINK_USB_H
