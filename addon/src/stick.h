// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// stick.h — den XIAO am USB finden, öffnen und zurücksetzen.
//
// Der USB-Serial-JTAG-Controller meldet sich bei allen Chips von Espressif,
// die ihn haben, mit denselben Nummern (303a:1001).  Ein Gerät mit diesen
// Nummern ist also nicht unbedingt ein HmXIAO.  Unterscheiden lässt es sich
// nur an der Seriennummer, das ist die MAC-Adresse des Chips.  Deshalb
// arbeitet hier alles mit der Seriennummer, und geöffnet wird nur das
// Gerät, das der Benutzer gewählt hat.

#ifndef HMXIAO_STICK_H
#define HMXIAO_STICK_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#define STICK_SERIAL_LEN  17          // "AA:BB:CC:DD:EE:FF"
#define STICK_MAX         16

typedef struct {
    char serial[STICK_SERIAL_LEN + 1];
    char tty[32];                     // "ttyACM0", leer ohne Treiber
    char port[32];                    // USB-Steckplatz, z. B. "1-1.3"
} stick_t;

// Seriennummer der Form AA:BB:CC:DD:EE:FF (Großbuchstaben)?
bool stick_serial_valid(const char *s);

// Alle Geräte mit 303a:1001.  Öffnet keines.
int  stick_scan(stick_t *out, int max);
bool stick_find(const char *serial, stick_t *out);

// Hat ein anderer Prozess das Gerät offen?  Seine PID, sonst 0; der Name
// steht dann in comm.
pid_t stick_used_by(const char *tty, char *comm, size_t n);

// Öffnet /dev/<tty> (oder einen absoluten Pfad) roh und nicht blockierend.
// -1 bei Fehler, errno gesetzt.
int  stick_open(const char *tty);

// Startet den Chip neu, in die Firmware oder in den Boot-Lader des ROM.
// Das Gerät bleibt dabei in der Regel am USB angemeldet.  An einem ESP32-C6
// gemessen: Beim Start der Firmware meldete es sich in etwa einem von
// hundert Fällen kurz ab und gleich wieder an; ein offener Port ist danach
// tot.
// Die Leitungen haben laut ESP32-C6 TRM, Tab. 32.3-2, diese Bedeutung:
//   RTS DTR
//    0   0   Merker für den Boot-Lader löschen
//    0   1   Merker für den Boot-Lader setzen
//    1   0   Chip zurücksetzen
//    1   1   keine Wirkung
bool stick_restart(int fd);
bool stick_restart_to_loader(int fd);

// Setzt nur das Funkmodul zurück (Firmware ab 0.1.7): Der Rechner stellt
// abwechselnd 134 und 150 Baud ein, jeder Wechsel löst einen Reset aus.
// Für den Datenstrom hat die Baudrate am USB keine Bedeutung.
bool stick_reset_module(int fd);
#define STICK_MODULE_RESET_SINCE  0x000107u

#endif // HMXIAO_STICK_H
