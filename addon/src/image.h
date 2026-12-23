// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// image.h — Firmware-Abbild einlesen und prüfen, bevor es in den Flash kommt.

#ifndef HMXIAO_IMAGE_H
#define HMXIAO_IMAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IMAGE_TABLE_ADDR  0x8000u     // Partitionstabelle
#define IMAGE_TABLE_LEN   0x1000u

typedef struct {
    uint8_t *data;
    size_t   len;
    char     version[33];
    uint32_t nvs_addr, nvs_len;       // Bereich der gespeicherten Einstellungen
} image_t;

// Nimmt nur ein Gesamtabbild (Bootloader, Partitionstabelle, Firmware ab
// Adresse 0) der HmXIAO-Firmware für den ESP32-C6.
bool image_load(const char *path, image_t *img, const char **err);
void image_free(image_t *img);

#endif // HMXIAO_IMAGE_H
