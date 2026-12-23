// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann

#include "common.h"

#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static bool s_syslog;

int64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void sleep_ms(int ms)
{
    struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };
    while (nanosleep(&t, &t) < 0 && errno == EINTR) { }
}

void log_to_syslog(void)
{
    s_syslog = true;
}

void log_line(int prio, const char *fmt, ...)
{
    char    text[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    if (!s_syslog) {
        fprintf(stderr, "%s\n", text);
        return;
    }
    // Ohne Zeitstempel, den ergänzt dann der Empfänger.  syslog() aus musl
    // schriebe ihn in UTC, das Protokoll der CCU läuft aber in Ortszeit.
    // Ohne connect(), damit ein Neustart des Empfängers nicht stört.
    static int               fd = -1;
    const struct sockaddr_un to = { .sun_family = AF_UNIX, .sun_path = "/dev/log" };
    char                     line[450];
    snprintf(line, sizeof(line), "<%d>hmxiao[%ld]: %s", LOG_DAEMON | prio, (long)getpid(), text);
    if (fd < 0) fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sendto(fd, line, strlen(line), MSG_NOSIGNAL, (const struct sockaddr *)&to, sizeof(to));
}

bool write_full(int fd, const void *buf, size_t len, int timeout_ms)
{
    const uint8_t *p   = buf;
    const int64_t  end = now_ms() + timeout_ms;
    while (len > 0) {
        ssize_t w = write(fd, p, len);
        if (w > 0) {
            p   += w;
            len -= (size_t)w;
            continue;
        }
        if (w < 0 && errno != EAGAIN && errno != EINTR) return false;
        const int64_t left = end - now_ms();
        if (left <= 0) return false;
        struct pollfd pf = { .fd = fd, .events = POLLOUT };
        if (poll(&pf, 1, (int)left) < 0 && errno != EINTR) return false;
        if (pf.revents & (POLLERR | POLLHUP | POLLNVAL)) return false;
    }
    return true;
}

ssize_t read_wait(int fd, void *buf, size_t len, int timeout_ms)
{
    const int64_t end = now_ms() + timeout_ms;
    while (true) {
        ssize_t r = read(fd, buf, len);
        if (r > 0) return r;
        if (r == 0) return -1;                    // Gerät abgemeldet
        if (errno != EAGAIN && errno != EINTR) return -1;
        const int64_t left = end - now_ms();
        if (left <= 0) return 0;
        struct pollfd pf = { .fd = fd, .events = POLLIN };
        if (poll(&pf, 1, (int)left) < 0 && errno != EINTR) return -1;
        if ((pf.revents & (POLLERR | POLLHUP | POLLNVAL)) && !(pf.revents & POLLIN)) return -1;
    }
}

// Länge der UTF-8-Folge ab s (höchstens n Bytes) oder 0, wenn sie ungültig
// ist (auch überlange Formen, Surrogate und alles über U+10FFFF).
static size_t utf8_len(const uint8_t *s, size_t n)
{
    const uint8_t c = s[0];
    if (c < 0x80) return 1;
    size_t   k;
    uint32_t v, min;
    if      ((c & 0xe0) == 0xc0) { k = 2; v = c & 0x1f; min = 0x80; }
    else if ((c & 0xf0) == 0xe0) { k = 3; v = c & 0x0f; min = 0x800; }
    else if ((c & 0xf8) == 0xf0) { k = 4; v = c & 0x07; min = 0x10000; }
    else return 0;
    if (n < k) return 0;
    for (size_t i = 1; i < k; i++) {
        if ((s[i] & 0xc0) != 0x80) return 0;
        v = (v << 6) | (s[i] & 0x3f);
    }
    if (v < min || v > 0x10ffff || (v >= 0xd800 && v <= 0xdfff)) return 0;
    return k;
}

void json_string(FILE *f, const void *str, size_t n)
{
    const uint8_t *s = str;
    fputc('"', f);
    for (size_t i = 0; i < n; ) {
        const uint8_t c = s[i];
        if (c == '"' || c == '\\') {
            fputc('\\', f);
            fputc(c, f);
            i++;
        } else if (c < 0x20 || c == 0x7f) {
            fprintf(f, "\\u%04x", c);
            i++;
        } else {
            const size_t k = utf8_len(s + i, n - i);
            if (k == 0) {
                fputs("\\ufffd", f);
                i++;
            } else {
                fwrite(s + i, 1, k, f);
                i += k;
            }
        }
    }
    fputc('"', f);
}

uint32_t version_number(const char *s)
{
    unsigned a, b, c;
    int      n = 0;
    if (!s || sscanf(s, "%3u.%3u.%3u%n", &a, &b, &c, &n) != 3) return 0;
    if (a > 255 || b > 255 || c > 255) return 0;
    if (s[n] != '\0' && s[n] != '-' && s[n] != '+') return 0;
    return a << 16 | b << 8 | c;
}
