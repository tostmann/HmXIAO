// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// source_uart.h — das Funkmodul HM-MOD-RPI-PCB an UART1 des XIAO ESP32-C6.
//
//   GPIO16 (D6) → UART1 TX → Modul-RX   (R3 bzw. 1k auf dem ELV-Träger)
//   GPIO17 (D7) ← UART1 RX ← Modul-TX
//   GPIO0  (D0) → Reset des Moduls, aktiv Low (R1 1k in Reihe, R2 4k7
//                 nach 3V3 auf der XIAO-Seite)
//   115200 Baud, 8N1.
//
// Die Source reicht nur durch.  Sie verwaltet das Modul nicht: kein
// Abfangen des Banners, kein Wechsel vom Bootloader in die Applikation.
// Das tut der Client — die CCU über hb_rf_eth.ko oder über USB.  Verwaltete
// die Firmware das Modul zusätzlich, stritten zwei Verwalter um dasselbe
// Modul; der Handshake des Clients schlüge fehl.

#ifndef HMXIAO_SOURCE_UART_H
#define HMXIAO_SOURCE_UART_H

#include "source.h"

#ifdef __cplusplus
extern "C" {
#endif

// Richtet UART1 ein, startet die RX-Pumpe und — nach 300 ms — einen
// Reset-Puls ans Modul (siehe source_uart.c, warum).  Die Source ist sofort
// bereit.  NULL, wenn der UART nicht eingerichtet werden konnte.
source_t *source_uart_init(void);

// Ein Reset-Puls ans Modul: 50 ms Low, 50 ms High, dann Eingang mit
// Pull-up.  Vorher geht hinaus, was schon für das Modul eingereiht ist;
// was während des Pulses gesendet wird, geht erst danach hinaus.  Danach
// meldet sich das Modul im Bootloader; sein Banner fließt über die
// RX-Pumpe zu den Sinks.  Blockiert rund 150 ms, mit vollem Sendepuffer
// bis rund 0,85 s; auf das Leeren wartet er höchstens 1 s.  Schreibt gerade
// ein Sink (tx_mtx), kommt dessen Dauer dazu, bei Dauerflut über USB bis
// zu deren Ende.
esp_err_t source_uart_reset_module(void);

#ifdef __cplusplus
}
#endif

#endif // HMXIAO_SOURCE_UART_H
