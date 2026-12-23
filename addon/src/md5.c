// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann

#include "md5.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static uint32_t rotl(uint32_t v, unsigned n)
{
    return v << n | v >> (32 - n);
}

static void block(uint32_t h[4], const uint8_t *p, const uint32_t k[64])
{
    static const uint8_t shift[4][4] = {
        { 7, 12, 17, 22 }, { 5, 9, 14, 20 }, { 4, 11, 16, 23 }, { 6, 10, 15, 21 },
    };
    uint32_t w[16];
    for (int i = 0; i < 16; i++) {
        w[i] = (uint32_t)p[4 * i] | (uint32_t)p[4 * i + 1] << 8 |
               (uint32_t)p[4 * i + 2] << 16 | (uint32_t)p[4 * i + 3] << 24;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    for (int i = 0; i < 64; i++) {
        uint32_t f;
        int      g;
        switch (i / 16) {
        case 0:  f = (b & c) | (~b & d); g = i;                break;
        case 1:  f = (d & b) | (~d & c); g = (5 * i + 1) % 16; break;
        case 2:  f = b ^ c ^ d;          g = (3 * i + 5) % 16; break;
        default: f = c ^ (b | ~d);       g = (7 * i) % 16;     break;
        }
        const uint32_t t = a + f + k[i] + w[g];
        a = d;
        d = c;
        c = b;
        b += rotl(t, shift[i / 16][i % 4]);
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
}

void md5_hex(const uint8_t *data, size_t len, char out[33])
{
    // Konstanten nach RFC 1321: der ganze Teil von 2^32 · |sin(i + 1)|
    uint32_t k[64];
    for (int i = 0; i < 64; i++) k[i] = (uint32_t)(fabs(sin(i + 1.0)) * 4294967296.0);

    uint32_t h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
    size_t   i    = 0;
    for (; i + 64 <= len; i += 64) block(h, data + i, k);

    uint8_t      last[128] = { 0 };
    const size_t rest      = len - i;
    if (rest) memcpy(last, data + i, rest);
    last[rest]           = 0x80;
    const size_t   total = rest < 56 ? 64 : 128;
    const uint64_t bits  = (uint64_t)len * 8;
    for (int j = 0; j < 8; j++) last[total - 8 + (size_t)j] = (uint8_t)(bits >> (8 * j));
    for (size_t j = 0; j < total; j += 64) block(h, last + j, k);

    for (int j = 0; j < 16; j++) {
        snprintf(out + 2 * j, 3, "%02x", (unsigned)(h[j / 4] >> (8 * (j % 4)) & 0xff));
    }
}
