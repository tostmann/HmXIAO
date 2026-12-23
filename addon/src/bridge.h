// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// bridge.h — Dienst zwischen dem Kernelmodul hb_rf_eth und dem Stick am USB.
//
// Die CCU spricht mit dem Funkmodul über /dev/raw-uart.  Steckt das Modul
// an einer HB-RF-ETH, legt das Kernelmodul hb_rf_eth dieses Gerät an und
// tauscht die Bytes über UDP mit der Platine.  Dieser Dienst antwortet auf
// 127.0.0.1:3008 wie eine solche Platine und reicht die Bytes an den Stick
// weiter.  Ein eigenes Kernelmodul braucht es dafür nicht.
//
// Das Protokoll ist aus dem Kernelmodul abgelesen (hb_rf_eth.c aus
// github.com/alexreinert/piVCCU und github.com/OpenCCU/piVCCU, GPL).
// Ein Paket ist [Typ, Zähler, Daten …, CRC16], die CRC mit dem höheren Byte
// zuerst.  Vom Kernel kommen:
//   0 Verbinden: Daten [2, ep].  ep 0 = neue Sitzung, sonst die Nummer der
//     Sitzung, die er fortsetzen will.  Antwort binnen 50 ms:
//     [2, Zähler des Kernels, ep]
//   1 Trennen          2 Lebenszeichen, je Sekunde, in beide Richtungen
//   3 LED              4 Funkmodul zurücksetzen
//   5 raw-uart offen   6 raw-uart zu
//   7 Bytes, in beide Richtungen
//
// Sitzungsnummer: Antwortet der Dienst auf den Wunsch, eine Sitzung
// fortzusetzen, mit einer anderen Nummer, weiß die OpenCCU, dass der Zustand
// des Funkmoduls verloren ist, und startet ihre Funkdienste neu: hb_rf_eth
// ab 1.26 meldet es in session_lost, eine Regel für monit wertet das aus
// (geprüft mit OpenCCU 3.89.14).  Genau das tut der Dienst, wenn der Stick
// zwischendurch weg war oder neu gestartet ist.

#ifndef HMXIAO_BRIDGE_H
#define HMXIAO_BRIDGE_H

#include <stdint.h>

#define BRIDGE_PORT      3008
#define BRIDGE_CTL_PATH  "/var/run/hmxiao.sock"

typedef struct {
    const char *serial;     // Seriennummer des Sticks
    const char *tty;        // statt serial: fester Gerätepfad (Prüfstand)
    const char *bind_ip;
    uint16_t    port;
    const char *ctl_path;
} bridge_config_t;

// Läuft bis SIGTERM oder SIGINT.  Rückgabe = Exit-Code.
int bridge_run(const bridge_config_t *cfg);

// Steuerverbindung zum laufenden Dienst (ein Unix-Socket):
//   "status" → eine Zeile JSON
//   "hold"   → der Dienst gibt den Stick frei und antwortet "ok"; er nimmt
//              ihn wieder, sobald die Verbindung endet, auch wenn das
//              andere Programm abstürzt.
// Gibt den Deskriptor zurück, -1 ohne Dienst, -2 bei einer Ablehnung.
int bridge_request(const char *ctl_path, const char *cmd, char *reply, int n);

#endif // HMXIAO_BRIDGE_H
