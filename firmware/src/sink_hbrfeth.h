// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// sink_hbrfeth.h — Emulation einer HB-RF-ETH-Platine über UDP.
//
// Die Gegenstelle ist das Kernelmodul hb_rf_eth aus alexreinert/piVCCU
// (kernel/hb_rf_eth.c, darunter kernel/generic_raw_uart.c; beide GPL-2.0-
// or-later).  Das Protokoll hier ist allein aus diesen beiden Dateien
// abgeleitet.  Die CCU lädt das Modul mit der IP des Geräts und sieht das
// Funkmodul dann unter /dev/raw-uart wie an einer echten HB-RF-ETH.
//
//   UDP-Port 3008.
//   Paket:  [Typ:1] [Zähler:1] [Nutzdaten:n] [CRC16:2, big-endian]
//   CRC16:  Startwert 0xd77f, Polynom 0x8005, MSB zuerst, über Typ, Zähler
//           und Nutzdaten (hb_rf_eth_calc_crc).
//
//   Typ  Richtung        Bedeutung
//   0    Host → Gerät    Connect.  V2: Nutzdaten [2, ep_id], Antwort
//                        [2, gespiegelter Zähler, ep_id] (7 Byte gesamt).
//                        V1 (piVCCU bis 08/2020): Nutzdaten [1], Antwort
//                        [1, gespiegelter Zähler].
//   1    Host → Gerät    Disconnect.
//   2    beide           Keepalive, je 1 s.  Der Host gibt nach 5 s ohne
//                        Typ 2 oder 7 auf und verbindet neu.
//   3    Host → Gerät    LED, ein Byte Bits R/G/B.  Hier ohne Wirkung.
//   4    Host → Gerät    Funkmodul zurücksetzen: nach dem ersten Connect
//                        (hb_rf_eth_connect) und wenn generic_raw_uart das
//                        Modul zurücksetzt (beim Anmelden, per ioctl, per
//                        sysfs).  Hier ein Puls am Reset-Pin des Moduls.
//   5    Host → Gerät    StartConn: beim ersten open() von /dev/raw-uart.
//                        Erst danach gehen Bytes des Moduls an den Host.
//   6    Host → Gerät    StopConn: beim letzten close().
//   7    beide           Bytes des Funkmoduls, roh.
//
// Jeder Host (IP) belegt einen Slot, höchstens SINK_HBRFETH_MAX_CLIENTS.
// Verbindet derselbe Host neu, von einem neuen Quellport, übernimmt er
// seinen Slot samt Session (ep_id, StartConn); erst Disconnect vergisst
// sie.  Gedacht ist ein Host; mehrere sind für Diagnose zugelassen.

#ifndef HMXIAO_SINK_HBRFETH_H
#define HMXIAO_SINK_HBRFETH_H

#include "source.h"

#define SINK_HBRFETH_DEFAULT_PORT  3008
#define SINK_HBRFETH_MAX_CLIENTS   4

// Legt den Sink an.  Gebunden wird beim Start, sobald die Station eine
// IPv4-Adresse hat.  port 0 = 3008.
sink_t *sink_hbrfeth_init(uint16_t port);

typedef struct {
    uint16_t port;
    int      active_clients;
    uint32_t total_connects;
    uint32_t total_disconnects;
    uint32_t bad_crc;
    uint32_t unknown_type;
    uint32_t keepalive_timeouts;
    uint32_t rx_frames_from_clients;   // Typ 7 Richtung Modul
    uint32_t tx_frames_to_clients;     // Typ 7 Richtung Host
    uint32_t tx_dropped_not_started;   // Bytes des Moduls, aber noch kein StartConn
    uint32_t tx_dropped_eagain;        // sendto: lwIP-Sendewarteschlange voll
} sink_hbrfeth_stats_t;

void sink_hbrfeth_get_stats(sink_hbrfeth_stats_t *out);

#endif // HMXIAO_SINK_HBRFETH_H
