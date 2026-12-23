// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann

#include "stick.h"
#include "common.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

#define USB_DEVICES  "/sys/bus/usb/devices"

bool stick_serial_valid(const char *s)
{
    if (!s || strlen(s) != STICK_SERIAL_LEN) return false;
    for (int i = 0; i < STICK_SERIAL_LEN; i++) {
        if (i % 3 == 2) {
            if (s[i] != ':') return false;
        } else if (!isdigit((unsigned char)s[i]) && !(s[i] >= 'A' && s[i] <= 'F')) {
            return false;
        }
    }
    return true;
}

// Eine Zeile aus sysfs, ohne Zeilenende.
static bool read_attr(const char *dir, const char *name, char *out, size_t n)
{
    char path[512];
    if (snprintf(path, sizeof(path), "%s/%s", dir, name) >= (int)sizeof(path)) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    if (r < 0) return false;
    out[r] = '\0';
    out[strcspn(out, "\r\n")] = '\0';
    return true;
}

// Name der seriellen Schnittstelle unter <dir>/<port>:<cfg>.<if>/tty/.
static void find_tty(const char *dir, const char *port, char *out, size_t n)
{
    out[0] = '\0';
    DIR *d = opendir(dir);
    if (!d) return;
    const size_t   plen = strlen(port);
    struct dirent *e;
    while (!out[0] && (e = readdir(d))) {
        if (strncmp(e->d_name, port, plen) != 0 || e->d_name[plen] != ':') continue;
        char sub[768];
        if (snprintf(sub, sizeof(sub), "%s/%s/tty", dir, e->d_name) >= (int)sizeof(sub)) continue;
        DIR *t = opendir(sub);
        if (!t) continue;
        struct dirent *f;
        while ((f = readdir(t))) {
            if (strncmp(f->d_name, "tty", 3) == 0 && strlen(f->d_name) < n) {
                strcpy(out, f->d_name);
                break;
            }
        }
        closedir(t);
    }
    closedir(d);
}

int stick_scan(stick_t *out, int max)
{
    DIR *d = opendir(USB_DEVICES);
    if (!d) return 0;
    int            n = 0;
    struct dirent *e;
    while (n < max && (e = readdir(d))) {
        // Schnittstellen ("1-1:1.0") und "."/".." überspringen
        if (e->d_name[0] == '.' || strchr(e->d_name, ':')) continue;
        if (strlen(e->d_name) >= sizeof(out[n].port)) continue;
        char dir[300], v[16];
        snprintf(dir, sizeof(dir), USB_DEVICES "/%s", e->d_name);
        if (!read_attr(dir, "idVendor", v, sizeof(v)) || strcmp(v, "303a") != 0) continue;
        if (!read_attr(dir, "idProduct", v, sizeof(v)) || strcmp(v, "1001") != 0) continue;
        stick_t *s = &out[n];
        memset(s, 0, sizeof(*s));
        if (!read_attr(dir, "serial", s->serial, sizeof(s->serial))) continue;
        if (!stick_serial_valid(s->serial)) continue;
        strcpy(s->port, e->d_name);
        find_tty(dir, e->d_name, s->tty, sizeof(s->tty));
        n++;
    }
    closedir(d);
    return n;
}

bool stick_find(const char *serial, stick_t *out)
{
    stick_t   all[STICK_MAX];
    const int n = stick_scan(all, STICK_MAX);
    for (int i = 0; i < n; i++) {
        if (strcmp(all[i].serial, serial) == 0) {
            *out = all[i];
            return true;
        }
    }
    return false;
}

pid_t stick_used_by(const char *tty, char *comm, size_t n)
{
    char want[64];
    snprintf(want, sizeof(want), "/dev/%s", tty);
    if (n) comm[0] = '\0';
    DIR *p = opendir("/proc");
    if (!p) return 0;
    pid_t          found = 0;
    struct dirent *e;
    while (!found && (e = readdir(p))) {
        char *end;
        long  pid = strtol(e->d_name, &end, 10);
        if (*end || pid <= 0 || pid == (long)getpid()) continue;
        char dir[64];
        snprintf(dir, sizeof(dir), "/proc/%ld/fd", pid);
        DIR *f = opendir(dir);
        if (!f) continue;
        struct dirent *g;
        while ((g = readdir(f))) {
            char link[400], target[128];
            snprintf(link, sizeof(link), "%s/%s", dir, g->d_name);
            ssize_t r = readlink(link, target, sizeof(target) - 1);
            if (r <= 0) continue;
            target[r] = '\0';
            if (strcmp(target, want) == 0) {
                found = (pid_t)pid;
                snprintf(dir, sizeof(dir), "/proc/%ld", pid);
                if (n) read_attr(dir, "comm", comm, n);
                break;
            }
        }
        closedir(f);
    }
    closedir(p);
    return found;
}

int stick_open(const char *tty)
{
    char path[300];
    snprintf(path, sizeof(path), tty[0] == '/' ? "%s" : "/dev/%s", tty);
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;

    // Zwei Prozesse am selben Gerät nähmen sich gegenseitig Bytes weg.
    // TIOCEXCL hält root nicht ab, flock schon, solange beide es benutzen.
    struct stat st;
    if (fstat(fd, &st) < 0 || !S_ISCHR(st.st_mode)) {
        close(fd);
        errno = ENOTTY;
        return -1;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        close(fd);
        errno = EBUSY;
        return -1;
    }
    ioctl(fd, TIOCEXCL);

    struct termios t;
    if (tcgetattr(fd, &t) < 0) goto fail;
    cfmakeraw(&t);
    t.c_cflag |= CLOCAL | CREAD;
    t.c_cflag &= ~(tcflag_t)(CRTSCTS | CSTOPB);
    t.c_cc[VMIN]  = 1;
    t.c_cc[VTIME] = 0;
    cfsetispeed(&t, B115200);
    cfsetospeed(&t, B115200);
    if (tcsetattr(fd, TCSANOW, &t) < 0) goto fail;
    return fd;

fail:;
    int e = errno;
    close(fd);
    errno = e;
    return -1;
}

// Beide Leitungen in einem Schritt: Der Treiber schickt je TIOCMSET eine
// Nachricht, einen Zwischenzustand sieht der Chip so nie.
static bool set_lines(int fd, bool rts, bool dtr)
{
    int m = (rts ? TIOCM_RTS : 0) | (dtr ? TIOCM_DTR : 0);
    return ioctl(fd, TIOCMSET, &m) == 0;
}

// Der Reset beginnt mit der Flanke; der Chip läuft weiter, noch während RTS
// ansteht (am C6 gemessen).  Ein kurzer Puls genügt.
#define LINE_PULSE_MS  20

bool stick_restart(int fd)
{
    if (!set_lines(fd, false, false)) return false;
    tcflush(fd, TCIOFLUSH);
    if (!set_lines(fd, true, false)) return false;
    sleep_ms(LINE_PULSE_MS);
    return set_lines(fd, false, false);
}

bool stick_restart_to_loader(int fd)
{
    if (!set_lines(fd, false, false)) return false;
    sleep_ms(LINE_PULSE_MS);
    if (!set_lines(fd, false, true)) return false;
    sleep_ms(LINE_PULSE_MS);
    tcflush(fd, TCIOFLUSH);
    if (!set_lines(fd, true, false)) return false;
    sleep_ms(LINE_PULSE_MS);
    return set_lines(fd, false, false);
}

bool stick_reset_module(int fd)
{
    struct termios t;
    if (tcgetattr(fd, &t) < 0) return false;
    const speed_t next = cfgetospeed(&t) == B134 ? B150 : B134;
    cfsetispeed(&t, next);
    cfsetospeed(&t, next);
    return tcsetattr(fd, TCSANOW, &t) == 0;
}
