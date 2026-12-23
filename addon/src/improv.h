// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// improv.h — Improv über die serielle Schnittstelle, Seite des Rechners.
// Protokoll: https://www.improv-wifi.com/serial/
//
// Rahmen: "IMPROV", Version 1, Typ, Länge, Daten, Prüfsumme (Summe aller
// Bytes davor, modulo 256).

#ifndef HMXIAO_IMPROV_H
#define HMXIAO_IMPROV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// Rahmentypen
#define IMPROV_STATE        0x01
#define IMPROV_ERROR        0x02
#define IMPROV_RPC          0x03
#define IMPROV_RESULT       0x04

// Zustände
#define IMPROV_READY        0x02
#define IMPROV_PROVISIONING 0x03
#define IMPROV_PROVISIONED  0x04

// RPC-Befehle
#define IMPROV_CMD_WIFI     0x01
#define IMPROV_CMD_STATE    0x02
#define IMPROV_CMD_INFO     0x03
#define IMPROV_CMD_SCAN     0x04

#define IMPROV_FRAME_MAX    (6 + 1 + 1 + 1 + 255 + 1)

typedef struct {
    uint8_t type;
    uint8_t len;
    uint8_t data[255];
} improv_frame_t;

// Sucht Rahmen in einem Bytestrom, in dem auch anderes stehen darf.
typedef struct {
    size_t         n;       // schon erkannte Bytes des Rahmens
    uint8_t        sum;
    improv_frame_t f;
} improv_parser_t;

void improv_parser_reset(improv_parser_t *p);
// true, wenn mit diesem Byte ein Rahmen mit richtiger Prüfsumme vollständig
// ist; er steht dann in p->f.
bool improv_parse(improv_parser_t *p, uint8_t byte);

// Baut einen Rahmen; out braucht IMPROV_FRAME_MAX Bytes.  Gibt die Länge zurück.
size_t improv_build(uint8_t *out, uint8_t type, const uint8_t *data, uint8_t len);
// Befehl ohne Parameter.
size_t improv_build_cmd(uint8_t *out, uint8_t cmd);

// Zeichenkette Nr. idx aus einem Ergebnis (Typ 4) zum Befehl cmd.  false,
// wenn es nicht zu cmd gehört, fehlerhaft ist oder idx nicht enthält.
bool improv_string(const improv_frame_t *f, uint8_t cmd, int idx,
                   const uint8_t **s, size_t *n);

typedef struct {
    char name[64];
    char version[32];
    char chip[32];
} improv_info_t;

// Liest Name, Version und Chip aus einem Ergebnis zu IMPROV_CMD_INFO.
bool improv_info(const improv_frame_t *f, improv_info_t *out);

#endif // HMXIAO_IMPROV_H
