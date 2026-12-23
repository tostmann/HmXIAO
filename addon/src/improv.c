// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann

#include "improv.h"

#include <string.h>

static const uint8_t MAGIC[7] = { 'I', 'M', 'P', 'R', 'O', 'V', 1 };

void improv_parser_reset(improv_parser_t *p)
{
    p->n   = 0;
    p->sum = 0;
}

static void restart_with(improv_parser_t *p, uint8_t byte)
{
    improv_parser_reset(p);
    if (byte == MAGIC[0]) {
        p->n   = 1;
        p->sum = byte;
    }
}

bool improv_parse(improv_parser_t *p, uint8_t byte)
{
    // Kopf.  Kein Zeichen von "IMPROV" außer dem ersten ist ein 'I', nach
    // einem Fehlgriff kann also höchstens dieses Byte ein neuer Anfang sein.
    if (p->n < sizeof(MAGIC)) {
        if (byte != MAGIC[p->n]) {
            restart_with(p, byte);
            return false;
        }
        p->n++;
        p->sum = (uint8_t)(p->sum + byte);
        return false;
    }
    if (p->n == 7) {
        p->f.type = byte;
    } else if (p->n == 8) {
        p->f.len = byte;
    } else if (p->n < 9u + p->f.len) {
        p->f.data[p->n - 9] = byte;
    } else {
        const bool ok = byte == p->sum;
        improv_parser_reset(p);
        return ok;
    }
    p->n++;
    p->sum = (uint8_t)(p->sum + byte);
    return false;
}

size_t improv_build(uint8_t *out, uint8_t type, const uint8_t *data, uint8_t len)
{
    memcpy(out, MAGIC, sizeof(MAGIC));
    out[7] = type;
    out[8] = len;
    if (len) memcpy(out + 9, data, len);
    uint8_t sum = 0;
    for (size_t i = 0; i < 9u + len; i++) sum = (uint8_t)(sum + out[i]);
    out[9 + len] = sum;
    return 10u + len;
}

size_t improv_build_cmd(uint8_t *out, uint8_t cmd)
{
    const uint8_t d[2] = { cmd, 0 };
    return improv_build(out, IMPROV_RPC, d, sizeof(d));
}

bool improv_string(const improv_frame_t *f, uint8_t cmd, int idx,
                   const uint8_t **s, size_t *n)
{
    if (f->type != IMPROV_RESULT || f->len < 2 || f->data[0] != cmd) return false;
    size_t end = 2u + f->data[1];
    if (end > f->len) return false;
    size_t pos = 2;
    for (int i = 0; pos < end; i++) {
        const size_t k = f->data[pos];
        if (pos + 1 + k > end) return false;
        if (i == idx) {
            *s = f->data + pos + 1;
            *n = k;
            return true;
        }
        pos += 1 + k;
    }
    return false;
}

static bool copy_text(const improv_frame_t *f, int idx, char *out, size_t max)
{
    const uint8_t *s;
    size_t         n;
    if (!improv_string(f, IMPROV_CMD_INFO, idx, &s, &n) || n >= max) return false;
    for (size_t i = 0; i < n; i++) {
        if (s[i] < 0x20 || s[i] > 0x7e) return false;
    }
    memcpy(out, s, n);
    out[n] = '\0';
    return true;
}

bool improv_info(const improv_frame_t *f, improv_info_t *out)
{
    return copy_text(f, 0, out->name, sizeof(out->name)) &&
           copy_text(f, 1, out->version, sizeof(out->version)) &&
           copy_text(f, 2, out->chip, sizeof(out->chip));
}
