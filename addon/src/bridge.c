// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// bridge.c — Beschreibung in bridge.h.

#include "bridge.h"
#include "common.h"
#include "improv.h"
#include "stick.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define T_CONNECT      0
#define T_DISCONNECT   1
#define T_KEEPALIVE    2
#define T_LED          3
#define T_RESET        4
#define T_OPEN         5
#define T_CLOSE        6
#define T_DATA         7

#define FIRMWARE_NAME     "HmXIAO"

#define SEARCH_MS         1000    // so oft nach dem Stick sehen
#define KEEPALIVE_MS      1000
#define PEER_TIMEOUT_MS   5000    // so lange wartet auch der Kernel
#define ASK_FIRST_MS       700    // Start der Firmware bis zur ersten Frage
#define ASK_EVERY_MS       400
#define ASK_GIVE_UP_MS    8000
#define SETTLE_MS          150    // Stille nach der Antwort, dann frei
#define TX_STALL_MS       3000

// Reset über einen Neustart des Chips (Firmware vor 0.1.7).  Am C6
// gemessen: Der Text des ROM kommt bis 240 ms nach dem Reset, nach 810 ms
// nimmt die Firmware Daten an.
#define RESTART_DEAF_MS    500    // davor steht nur ROM-Text auf der Leitung
#define RESTART_OPEN_MS   1200
// Reset nur des Moduls (ab 0.1.7): Puls und Erholzeit dauern in der
// Firmware rund 150 ms.
#define MODULE_OPEN_MS     250

#define DATA_MAX           256    // Nutzdaten je Paket zum Kernel
#define CTL_MAX              4

typedef enum { ABSENT, HELD, STARTING, FOREIGN, READY, RESETTING } state_t;

static const char *const STATE_NAME[] = {
    "absent", "held", "starting", "foreign", "ready", "resetting",
};

static struct {
    const bridge_config_t *cfg;
    int      udp, ctl, sig, tty;
    int      clients[CTL_MAX];
    int      holder;            // Steuerverbindung, die den Stick hat, oder -1

    state_t  st;
    int64_t  t_state;           // Beginn des Zustands
    int64_t  t_next;            // nächster fälliger Schritt darin
    bool     answered;          // STARTING: Firmware hat sich gemeldet
    bool     by_restart;        // RESETTING: über Neustart des Chips
    bool     rx_open;           // RESETTING: Bytes vom Modul weiterreichen
    bool     told;              // Meldung zu diesem Zustand steht schon im Log
    stick_t  stick;
    improv_parser_t parser;
    improv_info_t   info;
    uint32_t fw;
    size_t   rom_match;         // erkannte Zeichen von ROM_MARK

    uint8_t  txq[16384];
    size_t   tx_len;
    int64_t  tx_progress;

    struct sockaddr_in peer;
    bool     connected, open, valid;
    uint8_t  ep, counter;
    int64_t  t_peer, t_keepalive, t_begin;

    uint64_t to_module, from_module, dropped;
    unsigned sessions, resets, losses;
} B;

// So beginnt jede Startmeldung des ROM.  Steht das im Datenstrom, ist der
// Chip von selbst neu gestartet und hat das Funkmodul zurückgesetzt.
static const char ROM_MARK[] = "ESP-ROM:";

static uint16_t crc16(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xd77f;
    while (n--) {
        crc ^= (uint16_t)(*p++ << 8);
        for (int i = 0; i < 8; i++) {
            crc = (uint16_t)(crc & 0x8000 ? crc << 1 ^ 0x8005 : crc << 1);
        }
    }
    return crc;
}

static void enter(state_t st)
{
    B.st       = st;
    B.t_state  = now_ms();
    B.t_next   = B.t_state;
    B.answered = false;
    B.told     = false;
}

// ───── Kernel ───────────────────────────────────────────────────────────

static void send_packet(uint8_t type, const uint8_t *data, size_t n)
{
    uint8_t p[DATA_MAX + 4];
    p[0] = type;
    p[1] = B.counter++;
    if (n) memcpy(p + 2, data, n);
    const uint16_t crc = crc16(p, n + 2);
    p[n + 2] = (uint8_t)(crc >> 8);
    p[n + 3] = (uint8_t)crc;
    // Ein Fehler (Gegenseite hat den Socket gerade geschlossen) ist egal:
    // Sie meldet sich neu oder läuft in ihre eigene Zeitgrenze.
    (void)!sendto(B.udp, p, n + 4, MSG_DONTWAIT, (struct sockaddr *)&B.peer, sizeof(B.peer));
}

// Verbindung und Sitzung ungültig machen.  Der Dienst schweigt dann, der
// Kernel trennt nach 5 s und will die Sitzung fortsetzen; er bekommt eine
// neue Nummer.
static void session_break(const char *why)
{
    if (B.connected || B.valid) log_warn("session ended: %s", why);
    if (B.connected) B.losses++;
    B.connected = false;
    B.valid     = false;
}

static bool serving(void)
{
    return B.st == READY || B.st == RESETTING;
}

static uint8_t next_ep(uint8_t not_this)
{
    do B.ep++; while (B.ep == 0 || B.ep == not_this);
    return B.ep;
}

static void on_connect(const uint8_t *d, size_t n, uint8_t counter, const struct sockaddr_in *from)
{
    if (n != 2 || d[0] != 2) {
        log_warn("connect request with unknown protocol version ignored");
        return;
    }
    // Ohne Stick nicht antworten: Sonst hielte die CCU das Funkmodul für da.
    if (!serving()) return;

    const uint8_t want = d[1];
    const char   *how;
    if (want != 0 && B.valid && want == B.ep) {
        how = "resumed";
    } else {
        // Ältere Kernelmodule melden nach dem Wiederverbinden nicht noch
        // einmal, dass raw-uart offen ist.  Hatte der Kernel eine Sitzung,
        // gilt es deshalb als offen; ist es das nicht, verwirft der Kernel
        // die Bytes selbst.
        how    = want ? "new, the old session is gone" : "new";
        B.open = want != 0;
        next_ep(want);
        B.sessions++;
    }
    B.valid     = true;
    B.connected = true;
    B.peer      = *from;
    B.t_peer    = now_ms();
    const uint8_t r[3] = { 2, counter, B.ep };
    send_packet(T_CONNECT, r, sizeof(r));
    log_info("kernel connected, session %u (%s)", B.ep, how);
}

static bool stick_write(void);

static void on_reset(void)
{
    B.resets++;
    B.tx_len = 0;                           // galt dem alten Zustand des Moduls
    B.by_restart = B.fw < STICK_MODULE_RESET_SINCE;
    const bool ok = B.by_restart ? stick_restart(B.tty) : stick_reset_module(B.tty);
    if (ok || B.cfg->tty) {
        log_info("radio module reset (%s)", B.by_restart ? "restart of the stick" : "module only");
    } else {
        log_warn("module reset failed: %s", strerror(errno));
    }
    enter(RESETTING);
    B.rx_open   = !B.by_restart;
    B.rom_match = 0;
}

static void on_packet(const uint8_t *p, size_t n, const struct sockaddr_in *from)
{
    if (n < 4 || crc16(p, n - 2) != (uint16_t)(p[n - 2] << 8 | p[n - 1])) return;
    const uint8_t *d  = p + 2;
    const size_t   dn = n - 4;
    if (p[0] == T_CONNECT) {
        on_connect(d, dn, p[1], from);
        return;
    }
    if (!B.connected || from->sin_addr.s_addr != B.peer.sin_addr.s_addr ||
        from->sin_port != B.peer.sin_port) return;
    B.t_peer = now_ms();
    switch (p[0]) {
    case T_DISCONNECT:
        log_info("kernel disconnected");
        B.connected = B.valid = B.open = false;
        break;
    case T_RESET:
        on_reset();
        break;
    case T_OPEN:
        // Öffnet das erste Programm das Funkmodul, kommt ein Reset: Es soll
        // den Boot-Lader vorfinden, gleich was das Programm davor
        // hinterlassen hat.  OpenCCU 3.89.14 für x86_64 erkennt beim Update
        // der Modul-Firmware die laufende Anwendung nicht und ließe das
        // Modul sonst ohne Firmware zurück.
        if (!B.open && serving() && B.fw >= STICK_MODULE_RESET_SINCE) on_reset();
        B.open = true;
        break;
    case T_CLOSE:
        B.open = false;
        break;
    case T_DATA:
        if (dn > sizeof(B.txq) - B.tx_len) {
            B.dropped += dn;
            log_warn("send buffer full, %zu bytes dropped", dn);
            break;
        }
        if (B.tx_len == 0) B.tx_progress = B.t_peer;
        memcpy(B.txq + B.tx_len, d, dn);
        B.tx_len += dn;
        if (B.st == READY) stick_write();
        break;
    default:                                // Lebenszeichen, LED
        break;
    }
}

// ───── Stick ────────────────────────────────────────────────────────────

static void stick_close(void)
{
    if (B.tty >= 0) close(B.tty);
    B.tty    = -1;
    B.tx_len = 0;
}

static void stick_lost(void)
{
    log_warn("stick lost");
    session_break("stick lost");
    stick_close();
    enter(ABSENT);
    B.t_next += 300;                        // udev Zeit für den Gerätenamen lassen
}

static void stick_search(void)
{
    B.t_next = now_ms() + SEARCH_MS;
    const char *tty = B.cfg->tty;
    if (!tty) {
        if (!stick_find(B.cfg->serial, &B.stick) || !B.stick.tty[0]) {
            if (!B.told) log_warn("stick %s not found, waiting for it", B.cfg->serial);
            B.told = true;
            return;
        }
        tty = B.stick.tty;
    }
    const int fd = stick_open(tty);
    if (fd < 0) {
        if (!B.told) log_warn("cannot open %s: %s", tty, strerror(errno));
        B.told = true;
        return;
    }
    B.tty = fd;
    // Aus einem bekannten Zustand beginnen: Der Neustart öffnet auch das
    // Improv-Fenster, darüber meldet die Firmware Namen und Version.
    if (!stick_restart(fd) && !B.cfg->tty) {
        log_warn("cannot restart the stick on %s: %s", tty, strerror(errno));
    }
    log_info("stick opened on %s", tty);
    improv_parser_reset(&B.parser);
    B.fw = 0;
    memset(&B.info, 0, sizeof(B.info));
    enter(STARTING);
    B.t_next += ASK_FIRST_MS;
}

static void to_kernel(const uint8_t *p, size_t n)
{
    if (!n) return;
    if (!B.connected || !B.open) {
        B.dropped += n;
        return;
    }
    B.from_module += n;
    while (n) {
        const size_t k = n < DATA_MAX ? n : DATA_MAX;
        send_packet(T_DATA, p, k);
        p += k;
        n -= k;
    }
}

static void starting_input(const uint8_t *p, size_t n)
{
    if (B.answered) {
        // Nur noch Stille abwarten: Auf jede Frage kommt eine Antwort, und
        // keine davon gehört in den Datenstrom.
        B.t_next = now_ms() + SETTLE_MS;
        return;
    }
    for (size_t i = 0; i < n; i++) {
        improv_info_t info;
        if (!improv_parse(&B.parser, p[i]) || !improv_info(&B.parser.f, &info)) continue;
        B.info     = info;
        B.fw       = version_number(info.version);
        B.answered = true;
        B.t_next   = now_ms() + SETTLE_MS;
        return;
    }
}

static void starting_tick(int64_t now)
{
    if (now < B.t_next) return;
    if (B.answered) {
        if (strcmp(B.info.name, FIRMWARE_NAME) != 0) {
            log_err("the stick runs \"%s\", not %s", B.info.name, FIRMWARE_NAME);
            stick_close();
            enter(FOREIGN);
            return;
        }
        log_info("ready: %s %s on %s", B.info.name, B.info.version, B.info.chip);
        enter(READY);
        B.rom_match = 0;
        return;
    }
    if (now - B.t_state > ASK_GIVE_UP_MS) {
        log_err("the stick does not answer as %s, is the firmware installed?", FIRMWARE_NAME);
        stick_close();
        enter(FOREIGN);
        return;
    }
    uint8_t q[IMPROV_FRAME_MAX];
    (void)!write(B.tty, q, improv_build_cmd(q, IMPROV_CMD_INFO));
    B.t_next = now + ASK_EVERY_MS;
}

// Sucht ROM_MARK über Lesegrenzen hinweg.  Gibt den Index hinter dem Ende
// zurück oder 0.
static size_t rom_mark_end(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (p[i] == (uint8_t)ROM_MARK[B.rom_match]) {
            if (++B.rom_match == sizeof(ROM_MARK) - 1) {
                B.rom_match = 0;
                return i + 1;
            }
        } else {
            B.rom_match = p[i] == (uint8_t)ROM_MARK[0];
        }
    }
    return 0;
}

static void stick_input(void)
{
    uint8_t       buf[4096];
    const ssize_t r = read(B.tty, buf, sizeof(buf));
    if (r < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (r <= 0) {
        stick_lost();
        return;
    }
    const uint8_t *p = buf;
    size_t         n = (size_t)r;

    if (B.st == STARTING) {
        starting_input(p, n);
        return;
    }
    if (B.st == RESETTING && B.by_restart && !B.rx_open) {
        // Der Chip startet neu: Alles bis zum ersten Rahmen des Moduls
        // (0xFD) ist Text des ROM oder ein Rest von vorher.
        if (now_ms() - B.t_state < RESTART_DEAF_MS) return;
        const uint8_t *fd = memchr(p, 0xfd, n);
        if (!fd) return;
        n -= (size_t)(fd - p);
        p  = fd;
        B.rx_open = true;
        enter(READY);                       // der Datenweg steht
    } else if (rom_mark_end(p, n)) {
        log_warn("the stick restarted by itself");
        session_break("stick restarted");
        B.tx_len = 0;
        improv_parser_reset(&B.parser);
        enter(STARTING);
        B.t_next += ASK_FIRST_MS;
        return;
    }
    to_kernel(p, n);
    if (B.st == READY) stick_write();
}

// Schreibt, was der Treiber annimmt.
static bool stick_write(void)
{
    while (B.tx_len) {
        const ssize_t w = write(B.tty, B.txq, B.tx_len);
        if (w < 0 && errno == EINTR) continue;
        if (w < 0 && errno != EAGAIN) {
            stick_lost();
            return false;
        }
        if (w <= 0) break;
        B.to_module  += (uint64_t)w;
        B.tx_len     -= (size_t)w;
        B.tx_progress = now_ms();
        memmove(B.txq, B.txq + w, B.tx_len);
    }
    return true;
}

// ───── Steuerung ────────────────────────────────────────────────────────

static void ctl_close(int i)
{
    const int fd = B.clients[i];
    close(fd);
    B.clients[i] = -1;
    if (fd == B.holder) {
        B.holder = -1;
        log_info("stick handed back");
        enter(ABSENT);
    }
}

static void ctl_status(int fd)
{
    char  *s = NULL;
    size_t n = 0;
    FILE  *f = open_memstream(&s, &n);
    if (!f) return;
    fprintf(f, "{\"ok\":true,\"version\":\"%s\",\"state\":\"%s\",\"serial\":", HMXIAO_VERSION, STATE_NAME[B.st]);
    const char *id = B.cfg->serial ? B.cfg->serial : "";
    json_string(f, id, strlen(id));
    fputs(",\"tty\":", f);
    json_string(f, B.stick.tty, strlen(B.stick.tty));
    fputs(",\"firmware\":", f);
    json_string(f, B.info.version, strlen(B.info.version));
    fprintf(f, ",\"connected\":%s,\"open\":%s,\"uptime\":%lld,\"sessions\":%u,\"losses\":%u,"
               "\"resets\":%u,\"to_module\":%llu,\"from_module\":%llu,\"dropped\":%llu}\n",
            B.connected ? "true" : "false", B.connected && B.open ? "true" : "false",
            (long long)(now_ms() - B.t_begin) / 1000, B.sessions, B.losses, B.resets,
            (unsigned long long)B.to_module, (unsigned long long)B.from_module,
            (unsigned long long)B.dropped);
    fclose(f);
    write_full(fd, s, n, 500);
    free(s);
}

static void ctl_input(int i)
{
    const int     fd = B.clients[i];
    char          cmd[32];
    const ssize_t r = read(fd, cmd, sizeof(cmd) - 1);
    if (r < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (r <= 0) {
        ctl_close(i);
        return;
    }
    if (fd == B.holder) return;             // hat schon, was es wollte
    cmd[r] = '\0';
    cmd[strcspn(cmd, "\r\n")] = '\0';
    if (strcmp(cmd, "status") == 0) {
        ctl_status(fd);
        ctl_close(i);
    } else if (strcmp(cmd, "hold") == 0 && B.holder < 0) {
        log_info("stick handed over on request");
        session_break("stick handed over");
        stick_close();
        enter(HELD);
        B.holder = fd;
        write_full(fd, "ok\n", 3, 500);
    } else {
        write_full(fd, "no\n", 3, 500);
        ctl_close(i);
    }
}

static void ctl_accept(void)
{
    const int fd = accept4(B.ctl, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0) return;
    for (int i = 0; i < CTL_MAX; i++) {
        if (B.clients[i] < 0) {
            B.clients[i] = fd;
            return;
        }
    }
    close(fd);
}

int bridge_request(const char *ctl_path, const char *cmd, char *reply, int n)
{
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (strlen(ctl_path) >= sizeof(a.sun_path)) return -1;
    strcpy(a.sun_path, ctl_path);
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
        close(fd);
        return -1;
    }
    fcntl(fd, F_SETFL, O_NONBLOCK);
    int have = 0;
    if (write_full(fd, cmd, strlen(cmd), 1000)) {
        const int64_t end = now_ms() + 3000;
        while (have < n - 1 && !memchr(reply, '\n', (size_t)have)) {
            const ssize_t r = read_wait(fd, reply + have, (size_t)(n - 1 - have),
                                        (int)(end - now_ms()));
            if (r <= 0) break;
            have += (int)r;
        }
    }
    reply[have] = '\0';
    reply[strcspn(reply, "\n")] = '\0';
    if (have == 0 || strcmp(reply, "no") == 0) {
        close(fd);
        return -2;
    }
    return fd;
}

// ───── Hauptschleife ────────────────────────────────────────────────────

static bool sockets_open(void)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(B.cfg->port) };
    if (inet_pton(AF_INET, B.cfg->bind_ip, &a.sin_addr) != 1) {
        log_err("bad address %s", B.cfg->bind_ip);
        return false;
    }
    B.udp = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (B.udp < 0 || bind(B.udp, (struct sockaddr *)&a, sizeof(a)) < 0) {
        log_err("cannot listen on %s:%u: %s", B.cfg->bind_ip, B.cfg->port, strerror(errno));
        return false;
    }

    struct sockaddr_un u = { .sun_family = AF_UNIX };
    if (strlen(B.cfg->ctl_path) >= sizeof(u.sun_path)) {
        log_err("control path too long");
        return false;
    }
    strcpy(u.sun_path, B.cfg->ctl_path);
    unlink(u.sun_path);                     // Rest eines früheren Laufs
    const mode_t old = umask(0177);
    B.ctl = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    const bool ok = B.ctl >= 0 && bind(B.ctl, (struct sockaddr *)&u, sizeof(u)) == 0 &&
                    listen(B.ctl, CTL_MAX) == 0;
    umask(old);
    if (!ok) log_err("cannot create %s: %s", B.cfg->ctl_path, strerror(errno));
    return ok;
}

static void tick(int64_t now)
{
    switch (B.st) {
    case ABSENT:
        if (now >= B.t_next) stick_search();
        break;
    case STARTING:
        starting_tick(now);
        break;
    case RESETTING:
        if (now - B.t_state >= (B.by_restart ? RESTART_OPEN_MS : MODULE_OPEN_MS)) {
            enter(READY);
            B.tx_progress = now;
            stick_write();
        }
        break;
    case READY:
        // Der Stick nimmt nichts mehr an: Seine Firmware hängt.
        if (B.tx_len && now - B.tx_progress > TX_STALL_MS) {
            log_err("the stick does not take data any more, restarting it");
            session_break("stick hangs");
            B.tx_len = 0;
            stick_restart(B.tty);
            improv_parser_reset(&B.parser);
            enter(STARTING);
            B.t_next += ASK_FIRST_MS;
        }
        break;
    case FOREIGN: {
        // Nicht dauernd neu starten: erst wieder versuchen, wenn der Stick
        // gezogen und gesteckt wurde (oder über "hold" geflasht).
        if (now < B.t_next) break;
        B.t_next = now + SEARCH_MS;
        stick_t s;
        if (!B.cfg->tty && !stick_find(B.cfg->serial, &s)) enter(ABSENT);
        break;
    }
    case HELD:
        break;
    }

    if (B.connected && now - B.t_peer > PEER_TIMEOUT_MS) {
        log_warn("kernel silent for %d s", PEER_TIMEOUT_MS / 1000);
        B.connected = false;                // Sitzung bleibt für die Fortsetzung
    }
    if (now >= B.t_keepalive) {
        B.t_keepalive = now + KEEPALIVE_MS;
        if (B.connected) send_packet(T_KEEPALIVE, NULL, 0);
    }
}

static int wait_ms(int64_t now)
{
    int64_t t = B.t_keepalive;
    if ((B.st == ABSENT || B.st == STARTING || B.st == FOREIGN) && B.t_next < t) t = B.t_next;
    if (B.st == RESETTING) {
        const int64_t e = B.t_state + (B.by_restart ? RESTART_OPEN_MS : MODULE_OPEN_MS);
        if (e < t) t = e;
    }
    return t > now ? (int)(t - now) : 0;
}

int bridge_run(const bridge_config_t *cfg)
{
    memset(&B, 0, sizeof(B));
    B.cfg = cfg;
    B.udp = B.ctl = B.sig = B.tty = B.holder = -1;
    for (int i = 0; i < CTL_MAX; i++) B.clients[i] = -1;
    B.t_begin = now_ms();
    // Zufälliger Beginn, damit nach einem Neustart des Dienstes nicht gleich
    // die Nummer herauskommt, die der Kernel noch hat.  Treffen können sie
    // sich trotzdem nicht: next_ep() meidet die Nummer des Kernels.
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    B.ep = (uint8_t)(ts.tv_nsec / 1000 ^ getpid());

    signal(SIGPIPE, SIG_IGN);
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGINT);
    sigprocmask(SIG_BLOCK, &set, NULL);
    B.sig = signalfd(-1, &set, SFD_NONBLOCK | SFD_CLOEXEC);
    if (B.sig < 0 || !sockets_open()) return 1;

    log_info("listening on %s:%u for stick %s", cfg->bind_ip, cfg->port,
             cfg->tty ? cfg->tty : cfg->serial);
    enter(ABSENT);

    while (true) {
        const int64_t now = now_ms();
        tick(now);

        struct pollfd pf[4 + CTL_MAX];
        pf[0] = (struct pollfd){ .fd = B.sig, .events = POLLIN };
        pf[1] = (struct pollfd){ .fd = B.udp, .events = POLLIN };
        pf[2] = (struct pollfd){ .fd = B.ctl, .events = POLLIN };
        pf[3] = (struct pollfd){ .fd = B.tty, .events = POLLIN };
        if (B.st == READY && B.tx_len) pf[3].events |= POLLOUT;
        for (int i = 0; i < CTL_MAX; i++) {
            pf[4 + i] = (struct pollfd){ .fd = B.clients[i], .events = POLLIN };
        }
        if (poll(pf, 4 + CTL_MAX, wait_ms(now_ms())) < 0) {
            if (errno == EINTR) continue;
            log_err("poll: %s", strerror(errno));
            break;
        }
        if (pf[0].revents) break;

        if (pf[3].revents & POLLIN) stick_input();
        else if (pf[3].revents & (POLLERR | POLLHUP | POLLNVAL)) stick_lost();
        if (B.tty >= 0 && B.st == READY && (pf[3].revents & POLLOUT)) stick_write();

        if (pf[1].revents) {
            uint8_t            p[2048];
            struct sockaddr_in from;
            socklen_t          fl = sizeof(from);
            ssize_t            r;
            while ((r = recvfrom(B.udp, p, sizeof(p), 0, (struct sockaddr *)&from, &fl)) >= 0) {
                on_packet(p, (size_t)r, &from);
                fl = sizeof(from);
            }
        }
        if (pf[2].revents) ctl_accept();
        for (int i = 0; i < CTL_MAX; i++) {
            if (pf[4 + i].revents && pf[4 + i].fd == B.clients[i]) ctl_input(i);
        }
    }
    log_info("stopping");
    stick_close();
    unlink(cfg->ctl_path);
    return 0;
}
