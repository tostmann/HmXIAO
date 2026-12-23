// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// common.h — Kleinteile, die alle Teile des Programms brauchen.

#ifndef HMXIAO_COMMON_H
#define HMXIAO_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <syslog.h>

#ifndef HMXIAO_VERSION
#define HMXIAO_VERSION "0.0.0"
#endif

// Monotone Uhr in Millisekunden.
int64_t now_ms(void);
void    sleep_ms(int ms);

// Meldungen gehen auf stderr oder, im Dienst, ins Syslog.
void log_to_syslog(void);
void log_line(int prio, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#define log_err(...)   log_line(LOG_ERR, __VA_ARGS__)
#define log_warn(...)  log_line(LOG_WARNING, __VA_ARGS__)
#define log_info(...)  log_line(LOG_INFO, __VA_ARGS__)

// Schreibt alles in einen nicht blockierenden Deskriptor oder gibt nach
// timeout_ms auf.
bool write_full(int fd, const void *buf, size_t len, int timeout_ms);

// Wartet höchstens timeout_ms auf Daten und liest dann, was da ist.
// >0 Bytes, 0 Zeit abgelaufen, -1 Fehler oder Gerät weg.
ssize_t read_wait(int fd, void *buf, size_t len, int timeout_ms);

// Gibt s als JSON-Zeichenkette aus, samt Anführungszeichen.  Bytes, die
// kein gültiges UTF-8 sind, werden zu U+FFFD.
void json_string(FILE *f, const void *s, size_t n);

// "1.2.3" → 0x010203; 0, wenn es keine solche Nummer ist.
uint32_t version_number(const char *s);

#endif // HMXIAO_COMMON_H
