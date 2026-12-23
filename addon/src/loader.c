// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann

#include "loader.h"
#include "common.h"
#include "md5.h"
#include "stick.h"

#include <string.h>

#define CMD_FLASH_BEGIN    0x02
#define CMD_FLASH_DATA     0x03
#define CMD_SYNC           0x08
#define CMD_WRITE_REG      0x09
#define CMD_READ_REG       0x0a
#define CMD_SPI_PARAMS     0x0b
#define CMD_SPI_ATTACH     0x0d
#define CMD_FLASH_MD5      0x13
#define CMD_SECURITY_INFO  0x14

#define BLOCK              1024u           // so groß darf ein Datenblock im ROM sein
#define SECTOR             4096u
#define FLASH_SIZE         0x400000u       // XIAO ESP32-C6: 4 MB

// Wächter des ESP32-C6 (TRM, Kapitel „Watchdog Timers“).  Der Boot-Lader
// bedient sie nicht; ohne Abschalten startete der Chip mitten im Schreiben neu.
#define LP_WDT_CONFIG0     0x600b1c00u
#define LP_WDT_WPROTECT    0x600b1c18u
#define LP_WDT_SWD_CONFIG  0x600b1c1cu
#define LP_WDT_SWD_WPROT   0x600b1c20u
#define LP_WDT_KEY         0x50d83aa1u
#define SWD_AUTO_FEED      (1u << 18)

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// ───── SLIP ─────────────────────────────────────────────────────────────

static size_t slip_byte(uint8_t *out, uint8_t b)
{
    if (b == 0xc0) { out[0] = 0xdb; out[1] = 0xdc; return 2; }
    if (b == 0xdb) { out[0] = 0xdb; out[1] = 0xdd; return 2; }
    out[0] = b;
    return 1;
}

static bool send_packet(int fd, uint8_t cmd, uint32_t check,
                        const uint8_t *data, size_t len)
{
    static uint8_t out[2 * (8 + 16 + BLOCK) + 2];
    uint8_t        head[8] = { 0, cmd, (uint8_t)len, (uint8_t)(len >> 8) };
    if (len > 16 + BLOCK) return false;
    put32(head + 4, check);
    size_t n = 0;
    out[n++] = 0xc0;
    for (size_t i = 0; i < sizeof(head); i++) n += slip_byte(out + n, head[i]);
    for (size_t i = 0; i < len; i++) n += slip_byte(out + n, data[i]);
    out[n++] = 0xc0;
    return write_full(fd, out, n, 3000);
}

// Nächstes Paket, entpackt.  Text des ROM zwischen den Paketen wird überlesen.
typedef struct {
    uint8_t raw[512];
    size_t  have, pos;
} reader_t;

static reader_t R;

static int next_byte(int fd, int64_t end)
{
    if (R.pos == R.have) {
        const int64_t left = end - now_ms();
        if (left <= 0) return -1;
        ssize_t r = read_wait(fd, R.raw, sizeof(R.raw), (int)left);
        if (r <= 0) return -1;
        R.have = (size_t)r;
        R.pos  = 0;
    }
    return R.raw[R.pos++];
}

static size_t recv_packet(int fd, uint8_t *out, size_t max, int64_t end)
{
    size_t n    = 0;
    bool   in   = false, esc = false;
    int    c;
    while ((c = next_byte(fd, end)) >= 0) {
        if (c == 0xc0) {
            if (in && n > 0) return n;
            in  = true;
            n   = 0;
            esc = false;
            continue;
        }
        if (!in) continue;
        if (esc) {
            esc = false;
            if      (c == 0xdc) c = 0xc0;
            else if (c == 0xdd) c = 0xdb;
            else { in = false; continue; }
        } else if (c == 0xdb) {
            esc = true;
            continue;
        }
        if (n == max) { in = false; continue; }
        out[n++] = (uint8_t)c;
    }
    return 0;
}

// Schickt einen Befehl und wartet auf seine Antwort.  Die Antwort trägt
// dlen Bytes Daten, danach den Status (erstes Byte 0 = gelungen).
static bool command(int fd, uint8_t cmd, uint32_t check, const uint8_t *req, size_t len,
                    uint32_t *value, uint8_t *data, size_t dlen, int timeout_ms)
{
    if (!send_packet(fd, cmd, check, req, len)) return false;
    const int64_t end = now_ms() + timeout_ms;
    uint8_t       p[128];
    size_t        n;
    while ((n = recv_packet(fd, p, sizeof(p), end)) > 0) {
        if (n < 8 || p[0] != 1 || p[1] != cmd) continue;
        const size_t body = n - 8;
        if (body < dlen + 2) {
            // Nur Status, also abgelehnt; sonst wären Daten dabei.
            return false;
        }
        if (p[8 + dlen] != 0) return false;
        if (value) *value = get32(p + 4);
        if (dlen) memcpy(data, p + 8, dlen);
        return true;
    }
    return false;
}

static bool write_reg(int fd, uint32_t addr, uint32_t v)
{
    uint8_t d[16];
    put32(d, addr);
    put32(d + 4, v);
    put32(d + 8, 0xffffffff);
    put32(d + 12, 0);
    return command(fd, CMD_WRITE_REG, 0, d, sizeof(d), NULL, NULL, 0, 1000);
}

static bool read_reg(int fd, uint32_t addr, uint32_t *v)
{
    uint8_t d[4];
    put32(d, addr);
    return command(fd, CMD_READ_REG, 0, d, sizeof(d), v, NULL, 0, 1000);
}

static bool sync_loader(int fd)
{
    uint8_t d[36];
    memset(d, 0x55, sizeof(d));
    d[0] = 0x07;
    d[1] = 0x07;
    d[2] = 0x12;
    d[3] = 0x20;
    for (int i = 0; i < 10; i++) {
        if (command(fd, CMD_SYNC, 0, d, sizeof(d), NULL, NULL, 0, 150)) {
            // Der Boot-Lader antwortet auf SYNC mehrfach; die übrigen
            // Antworten wegwerfen.
            uint8_t p[64];
            while (recv_packet(fd, p, sizeof(p), now_ms() + 60) > 0) { }
            return true;
        }
    }
    return false;
}

bool loader_open(int fd, const char **err)
{
    R.have = R.pos = 0;
    bool ok = false;
    for (int i = 0; i < 3 && !ok; i++) {
        if (!stick_restart_to_loader(fd)) {
            *err = "cannot control the USB port";
            return false;
        }
        sleep_ms(80);
        ok = sync_loader(fd);
    }
    if (!ok) {
        *err = "the chip does not answer in boot mode";
        return false;
    }

    // Merkmale: 4 B Schalter, 1 B Zähler der Verschlüsselung, 7 B
    // Schlüsselzwecke, 4 B Chip, 4 B Version
    uint8_t s[20];
    if (!command(fd, CMD_SECURITY_INFO, 0, NULL, 0, NULL, s, sizeof(s), 1000)) {
        *err = "the chip does not identify itself";
        return false;
    }
    if (get32(s + 12) != LOADER_CHIP_ESP32C6) {
        *err = "this is not an ESP32-C6";
        return false;
    }
    const bool secure_boot = get32(s) & 1u;
    const bool encrypted   = __builtin_popcount(s[4]) & 1;
    if (secure_boot || encrypted) {
        *err = "the chip is locked (secure boot or flash encryption)";
        return false;
    }

    uint32_t swd;
    if (!write_reg(fd, LP_WDT_WPROTECT, LP_WDT_KEY) ||
        !write_reg(fd, LP_WDT_CONFIG0, 0) ||
        !write_reg(fd, LP_WDT_WPROTECT, 0) ||
        !write_reg(fd, LP_WDT_SWD_WPROT, LP_WDT_KEY) ||
        !read_reg(fd, LP_WDT_SWD_CONFIG, &swd) ||
        !write_reg(fd, LP_WDT_SWD_CONFIG, swd | SWD_AUTO_FEED) ||
        !write_reg(fd, LP_WDT_SWD_WPROT, 0)) {
        *err = "cannot stop the watchdog";
        return false;
    }

    uint8_t a[8] = { 0 };
    uint8_t g[24];
    put32(g, 0);
    put32(g + 4, FLASH_SIZE);
    put32(g + 8, 0x10000);
    put32(g + 12, SECTOR);
    put32(g + 16, 256);
    put32(g + 20, 0xffff);
    if (!command(fd, CMD_SPI_ATTACH, 0, a, sizeof(a), NULL, NULL, 0, 3000) ||
        !command(fd, CMD_SPI_PARAMS, 0, g, sizeof(g), NULL, NULL, 0, 3000)) {
        *err = "cannot access the flash";
        return false;
    }
    return true;
}

bool loader_md5(int fd, uint32_t addr, uint32_t len, char out[33])
{
    uint8_t d[16] = { 0 };
    put32(d, addr);
    put32(d + 4, len);
    uint8_t   m[32];
    const int timeout = 3000 + (int)(len >> 20) * 8000;
    if (!command(fd, CMD_FLASH_MD5, 0, d, sizeof(d), NULL, m, sizeof(m), timeout)) return false;
    memcpy(out, m, 32);
    out[32] = '\0';
    return true;
}

bool loader_write(int fd, uint32_t addr, const uint8_t *data, size_t len,
                  void (*progress)(size_t done, void *ctx), void *ctx,
                  const char **err)
{
    if (addr % SECTOR || len == 0 || len > FLASH_SIZE || addr > FLASH_SIZE - len) {
        *err = "bad flash range";
        return false;
    }
    const uint32_t blocks = (uint32_t)((len + BLOCK - 1) / BLOCK);
    uint8_t        b[20];
    put32(b, (uint32_t)len);
    put32(b + 4, blocks);
    put32(b + 8, BLOCK);
    put32(b + 12, addr);
    put32(b + 16, 0);                       // ohne Flash-Verschlüsselung
    // Der Boot-Lader löscht zuerst den ganzen Bereich und antwortet dann.
    const int erase = 10000 + (int)((len + 0xfffff) >> 20) * 30000;
    if (!command(fd, CMD_FLASH_BEGIN, 0, b, sizeof(b), NULL, NULL, 0, erase)) {
        *err = "erasing the flash failed";
        return false;
    }
    for (uint32_t i = 0; i < blocks; i++) {
        uint8_t      d[16 + BLOCK];
        const size_t off = (size_t)i * BLOCK;
        const size_t n   = len - off < BLOCK ? len - off : BLOCK;
        put32(d, BLOCK);
        put32(d + 4, i);
        put32(d + 8, 0);
        put32(d + 12, 0);
        memcpy(d + 16, data + off, n);
        if (n < BLOCK) memset(d + 16 + n, 0xff, BLOCK - n);
        uint8_t sum = 0xef;
        for (size_t k = 0; k < BLOCK; k++) sum ^= d[16 + k];
        if (!command(fd, CMD_FLASH_DATA, sum, d, sizeof(d), NULL, NULL, 0, 5000)) {
            *err = "writing the flash failed";
            return false;
        }
        if (progress) progress(off + n, ctx);
    }
    char want[33], got[33];
    md5_hex(data, len, want);
    if (!loader_md5(fd, addr, (uint32_t)len, got) || memcmp(want, got, 32) != 0) {
        *err = "verification failed, the flash content differs";
        return false;
    }
    return true;
}
