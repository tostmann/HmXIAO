// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// loader.h — Boot-Lader im ROM des ESP32-C6 über USB ansprechen.
// Protokoll: https://docs.espressif.com/projects/esptool/en/latest/esp32c6/
//            advanced-topics/serial-protocol.html

#ifndef HMXIAO_LOADER_H
#define HMXIAO_LOADER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LOADER_CHIP_ESP32C6  13

// Bringt den Chip in den Boot-Lader und prüft, dass es ein ESP32-C6 ohne
// Flash-Verschlüsselung und ohne Secure Boot ist.  Die Größe des Flash wird
// nicht gelesen, sondern mit 4 MB angenommen (XIAO ESP32-C6).  Bei Fehlern
// steht der Grund (englisch, für die Oberfläche) in *err.
bool loader_open(int fd, const char **err);

// Schreibt len Bytes ab addr (Vielfaches von 4096) und vergleicht die
// Prüfsumme.  progress bekommt die Zahl der geschriebenen Bytes.
bool loader_write(int fd, uint32_t addr, const uint8_t *data, size_t len,
                  void (*progress)(size_t done, void *ctx), void *ctx,
                  const char **err);

// MD5 eines Flash-Bereichs, 32 Hexziffern.
bool loader_md5(int fd, uint32_t addr, uint32_t len, char out[33]);

#endif // HMXIAO_LOADER_H
