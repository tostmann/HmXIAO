// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// md5.h — MD5 nach RFC 1321.  Der Boot-Lader im ROM bildet über den Flash
// diese Prüfsumme; sie dient hier nur dem Vergleich nach dem Schreiben.

#ifndef HMXIAO_MD5_H
#define HMXIAO_MD5_H

#include <stddef.h>
#include <stdint.h>

// 32 Hexziffern (klein) und das Nullbyte nach out.
void md5_hex(const uint8_t *data, size_t len, char out[33]);

#endif // HMXIAO_MD5_H
