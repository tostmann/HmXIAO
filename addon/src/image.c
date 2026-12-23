// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// Aufbau der Dateien: ESP-IDF, „App Image Format“ und „Partition Tables“.

#include "image.h"
#include "loader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LEN       0x400000L
#define PROJECT_NAME  "hmxiao"

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// Beginnt bei off ein Programm für den ESP32-C6?
static bool is_program(const image_t *img, size_t off)
{
    if (off + 24 > img->len) return false;
    const uint8_t *p = img->data + off;
    return p[0] == 0xe9 && (p[12] | p[13] << 8) == LOADER_CHIP_ESP32C6;
}

void image_free(image_t *img)
{
    free(img->data);
    memset(img, 0, sizeof(*img));
}

bool image_load(const char *path, image_t *img, const char **err)
{
    memset(img, 0, sizeof(*img));
    FILE *f = fopen(path, "rb");
    if (!f) {
        *err = "cannot read the firmware file";
        return false;
    }
    long len = -1;
    if (fseek(f, 0, SEEK_END) == 0) len = ftell(f);
    if (len > 0 && len <= MAX_LEN) {
        rewind(f);
        img->data = malloc((size_t)len);
        if (img->data && fread(img->data, 1, (size_t)len, f) == (size_t)len) img->len = (size_t)len;
    }
    fclose(f);
    *err = "this is not a HmXIAO firmware image";
    if (img->len < IMAGE_TABLE_ADDR + IMAGE_TABLE_LEN || !is_program(img, 0)) goto bad;

    size_t app = 0;
    for (size_t o = IMAGE_TABLE_ADDR; o < IMAGE_TABLE_ADDR + 0xc00; o += 32) {
        const uint8_t *e = img->data + o;
        if (e[0] != 0xaa || e[1] != 0x50) break;
        const uint32_t addr = le32(e + 4), size = le32(e + 8);
        if (e[2] == 1 && e[3] == 2 && !img->nvs_len) {
            img->nvs_addr = addr;
            img->nvs_len  = size;
        } else if (e[2] == 0 && !app) {
            app = addr;
        }
    }
    if (!app || !is_program(img, app)) goto bad;
    if (!img->nvs_len || img->nvs_addr % 4096 || img->nvs_len % 4096 ||
        img->nvs_addr < IMAGE_TABLE_ADDR + IMAGE_TABLE_LEN || img->nvs_addr >= app ||
        img->nvs_len > app - img->nvs_addr) goto bad;

    // Beschreibung der Anwendung (esp_app_desc_t): hinter dem Kopf des
    // Programms (24 B) und dem des ersten Abschnitts (8 B)
    const size_t d = app + 32;
    if (d + 256 > img->len || le32(img->data + d) != 0xabcd5432u) goto bad;
    if (strncmp((const char *)img->data + d + 48, PROJECT_NAME, 32) != 0) goto bad;
    memcpy(img->version, img->data + d + 16, 32);
    for (const char *c = img->version; *c; c++) {
        if (*c < 0x20 || *c > 0x7e) goto bad;
    }
    *err = NULL;
    return true;

bad:
    image_free(img);
    return false;
}
