// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann
//
// hmxiao — Hilfsprogramm des AddOns.  Ein Programm, mehrere Aufgaben:
// der Dienst (bridge) und die Werkzeuge der Bedienseite.  Die Werkzeuge
// geben genau ein JSON-Objekt je Zeile auf stdout aus; Exit-Code 0 heißt
// gelungen.

#include "bridge.h"
#include "common.h"
#include "image.h"
#include "improv.h"
#include "loader.h"
#include "md5.h"
#include "stick.h"

#include <errno.h>
#include <getopt.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *s_ctl = BRIDGE_CTL_PATH;

static int fail(const char *msg)
{
    printf("{\"ok\":false,\"error\":");
    json_string(stdout, msg, strlen(msg));
    printf("}\n");
    fflush(stdout);
    return 1;
}

static void phase(const char *name, int percent)
{
    printf("{\"phase\":\"%s\",\"percent\":%d}\n", name, percent);
    fflush(stdout);
}

// ───── Stick belegen ────────────────────────────────────────────────────

// Läuft der Dienst, gibt er den Stick ab, solange dieses Programm lebt:
// Die Steuerverbindung bleibt absichtlich offen.
static int take_stick(const char *serial, const char **err)
{
    char reply[64];
    if (bridge_request(s_ctl, "hold", reply, sizeof(reply)) == -2) {
        *err = "the stick is in use by another task, try again";
        return -1;
    }
    stick_t s;
    if (!stick_find(serial, &s)) {
        *err = "the stick is not connected";
        return -1;
    }
    if (!s.tty[0]) {
        *err = "the stick has no serial port (driver cdc_acm missing?)";
        return -1;
    }
    static char msg[128];
    char        comm[32];
    const pid_t pid = stick_used_by(s.tty, comm, sizeof(comm));
    if (pid) {
        snprintf(msg, sizeof(msg), "the stick is in use by another program (%s, pid %ld)",
                 comm, (long)pid);
        *err = msg;
        return -1;
    }
    const int fd = stick_open(s.tty);
    if (fd < 0) {
        snprintf(msg, sizeof(msg), "cannot open %s: %s", s.tty, strerror(errno));
        *err = msg;
    }
    return fd;
}

// ───── Improv ───────────────────────────────────────────────────────────

static improv_parser_t s_parser;

// Nächster Improv-Rahmen bis end; alles andere auf der Leitung wird überlesen.
static bool next_frame(int fd, int64_t end, improv_frame_t *out)
{
    static uint8_t buf[512];
    static size_t  have, pos;
    while (true) {
        while (pos < have) {
            if (improv_parse(&s_parser, buf[pos++])) {
                *out = s_parser.f;
                return true;
            }
        }
        const int64_t left = end - now_ms();
        if (left <= 0) return false;
        const ssize_t r = read_wait(fd, buf, sizeof(buf), (int)left);
        if (r <= 0) return false;
        have = (size_t)r;
        pos  = 0;
    }
}

static bool send_cmd(int fd, uint8_t cmd)
{
    uint8_t      q[IMPROV_FRAME_MAX];
    const size_t n = improv_build_cmd(q, cmd);
    return write_full(fd, q, n, 1000);
}

// Selten meldet sich der Stick bei einem Neustart kurz vom USB ab (stick.h).
// Die Firmware läuft dann weiter, aber der offene Port ist tot: denselben
// Stick neu öffnen.  Gelingt das nicht, bleibt *fd, wie es war.
static void reopen(int *fd, const char *serial)
{
    stick_t s;
    if (!stick_find(serial, &s) || !s.tty[0]) return;
    const int n = stick_open(s.tty);
    if (n < 0) return;
    close(*fd);
    *fd = n;
    improv_parser_reset(&s_parser);
}

// Startet den Stick neu, damit das Improv-Fenster offen ist, und fragt
// nach der Firmware.  *fd kann danach ein anderer Deskriptor sein.
static bool start_firmware(int *fd, const char *serial, improv_info_t *info, const char **err)
{
    improv_parser_reset(&s_parser);
    if (!stick_restart(*fd)) {
        *err = "cannot restart the stick";
        return false;
    }
    sleep_ms(600);
    const int64_t end = now_ms() + 8000;
    while (now_ms() < end) {
        improv_frame_t f;
        if (!send_cmd(*fd, IMPROV_CMD_INFO)) {
            sleep_ms(100);
            reopen(fd, serial);
            continue;
        }
        const int64_t ask = now_ms() + 500;
        while (next_frame(*fd, ask, &f)) {
            if (improv_info(&f, info)) return true;
        }
    }
    stick_t s;
    *err = stick_find(serial, &s) ? "the stick does not answer, is the HmXIAO firmware installed?"
                                  : "the stick is not connected";
    return false;
}

static bool is_hmxiao(const improv_info_t *info, const char **err)
{
    if (strcmp(info->name, "HmXIAO") == 0) return true;
    *err = "the stick runs a different firmware";
    return false;
}

static void print_info(const improv_info_t *i)
{
    printf("\"name\":");
    json_string(stdout, i->name, strlen(i->name));
    printf(",\"version\":");
    json_string(stdout, i->version, strlen(i->version));
    printf(",\"chip\":");
    json_string(stdout, i->chip, strlen(i->chip));
}

// ───── Befehle ──────────────────────────────────────────────────────────

static int cmd_list(void)
{
    stick_t   s[STICK_MAX];
    const int n = stick_scan(s, STICK_MAX);
    printf("{\"ok\":true,\"sticks\":[");
    for (int i = 0; i < n; i++) {
        char        comm[32] = "";
        const pid_t pid = s[i].tty[0] ? stick_used_by(s[i].tty, comm, sizeof(comm)) : 0;
        printf("%s{\"serial\":\"%s\",\"tty\":\"%s\",\"port\":\"%s\",\"used_by\":",
               i ? "," : "", s[i].serial, s[i].tty, s[i].port);
        json_string(stdout, pid ? comm : "", pid ? strlen(comm) : 0);
        printf("}");
    }
    printf("]}\n");
    return 0;
}

static int cmd_wait(const char *serial, int seconds)
{
    const int64_t end = now_ms() + (int64_t)seconds * 1000;
    stick_t       s;
    while (true) {
        if (stick_find(serial, &s) && s.tty[0]) return 0;
        if (now_ms() >= end) return 1;
        sleep_ms(200);
    }
}

static int cmd_status(void)
{
    char      r[1024];
    const int fd = bridge_request(s_ctl, "status", r, sizeof(r));
    if (fd < 0) return fail("the service is not running");
    close(fd);
    puts(r);
    return 0;
}

// Wartet, bis der Dienst den Datenweg zum Stick offen hat.
static int cmd_ready(int seconds)
{
    const int64_t end = now_ms() + (int64_t)seconds * 1000;
    while (now_ms() < end) {
        char      r[1024];
        const int fd = bridge_request(s_ctl, "status", r, sizeof(r));
        if (fd >= 0) {
            close(fd);
            if (strstr(r, "\"state\":\"ready\"")) return 0;
            if (strstr(r, "\"state\":\"foreign\"")) return 1;
        }
        sleep_ms(200);
    }
    return 1;
}

static int cmd_info(const char *serial)
{
    const char   *err;
    improv_info_t info;
    int           fd = take_stick(serial, &err);
    if (fd < 0 || !start_firmware(&fd, serial, &info, &err)) return fail(err);
    printf("{\"ok\":true,");
    print_info(&info);
    printf("}\n");
    return 0;
}

static int cmd_scan(const char *serial)
{
    const char    *err;
    improv_info_t  info;
    improv_frame_t f;
    int            fd = take_stick(serial, &err);
    if (fd < 0 || !start_firmware(&fd, serial, &info, &err) || !is_hmxiao(&info, &err)) return fail(err);
    if (!send_cmd(fd, IMPROV_CMD_SCAN)) return fail("the stick does not take data");

    // Ein Ergebnis je Netz (Name, Pegel, "YES" bei Verschlüsselung), am
    // Ende ein leeres; ist kein Netz da, nur dieses.
    static improv_frame_t net[100];
    const int64_t  end = now_ms() + 20000;
    size_t         n = 0, ns, nr, na;
    const uint8_t *ssid, *rssi, *auth;
    bool           done = false;
    while (!done && next_frame(fd, end, &f)) {
        if (f.type != IMPROV_RESULT || f.len < 2 || f.data[0] != IMPROV_CMD_SCAN) continue;
        if (!improv_string(&f, IMPROV_CMD_SCAN, 0, &ssid, &ns)) done = true;
        else if (n < sizeof(net) / sizeof(net[0])) net[n++] = f;
    }
    // Ohne das leere Ergebnis fehlt womöglich etwas: Der Stick hat sich vom
    // USB abgemeldet oder antwortet nicht mehr.
    if (!done) return fail("the stick did not finish the search, try again");

    printf("{\"ok\":true,\"networks\":[");
    const char *sep = "";
    for (size_t i = 0; i < n; i++) {
        if (!improv_string(&net[i], IMPROV_CMD_SCAN, 0, &ssid, &ns) || ns == 0 ||
            !improv_string(&net[i], IMPROV_CMD_SCAN, 1, &rssi, &nr) ||
            !improv_string(&net[i], IMPROV_CMD_SCAN, 2, &auth, &na)) continue;
        printf("%s{\"ssid\":", sep);
        sep = ",";
        json_string(stdout, ssid, ns);
        printf(",\"rssi\":");
        json_string(stdout, rssi, nr);
        printf(",\"secure\":%s}", na == 3 && memcmp(auth, "YES", 3) == 0 ? "true" : "false");
    }
    printf("]}\n");
    return 0;
}

// Liest "SSID\0Passwort" von stdin; auf der Befehlszeile stünde das
// Passwort in der Prozessliste.
static bool read_credentials(uint8_t *ssid, size_t *ns, uint8_t *psk, size_t *np)
{
    uint8_t      in[128];
    const size_t n = fread(in, 1, sizeof(in), stdin);
    const uint8_t *z = memchr(in, 0, n);
    if (!z || n == sizeof(in)) return false;
    *ns = (size_t)(z - in);
    *np = n - *ns - 1;
    if (*np && in[n - 1] == 0) (*np)--;
    if (*ns < 1 || *ns > 32 || *np > 64 || (*np > 0 && *np < 8)) return false;
    memcpy(ssid, in, *ns);
    memcpy(psk, z + 1, *np);
    memset(in, 0, sizeof(in));
    return true;
}

static int cmd_wifi(const char *serial)
{
    uint8_t ssid[32], psk[64];
    size_t  ns, np;
    if (!read_credentials(ssid, &ns, psk, &np)) {
        return fail("the network name needs 1 to 32 characters, the password 8 to 64 or none");
    }
    const char    *err;
    improv_info_t  info;
    improv_frame_t f;
    int            fd = take_stick(serial, &err);
    if (fd < 0 || !start_firmware(&fd, serial, &info, &err) || !is_hmxiao(&info, &err)) return fail(err);

    uint8_t d[4 + sizeof(ssid) + sizeof(psk)], q[IMPROV_FRAME_MAX];
    size_t  n = 0;
    d[n++] = IMPROV_CMD_WIFI;
    d[n++] = (uint8_t)(2 + ns + np);
    d[n++] = (uint8_t)ns;
    memcpy(d + n, ssid, ns);
    n += ns;
    d[n++] = (uint8_t)np;
    memcpy(d + n, psk, np);
    n += np;
    const size_t k  = improv_build(q, IMPROV_RPC, d, (uint8_t)n);
    const bool   ok = write_full(fd, q, k, 2000);
    memset(d, 0, sizeof(d));
    memset(q, 0, sizeof(q));
    memset(psk, 0, sizeof(psk));
    if (!ok) return fail("the stick does not take data");

    // Die Firmware versucht es bis zu 12 s lang und meldet dann einen
    // Fehler oder eine URL, in der ihre IP-Adresse steht.
    const int64_t end = now_ms() + 30000;
    while (next_frame(fd, end, &f)) {
        if (f.type == IMPROV_ERROR && f.len == 1 && f.data[0] != 0) {
            return fail(f.data[0] == 3 ? "the stick cannot join this network, check name and password"
                                       : "the stick refused the Wi-Fi settings");
        }
        const uint8_t *url;
        size_t         nu;
        if (!improv_string(&f, IMPROV_CMD_WIFI, 0, &url, &nu)) continue;
        printf("{\"ok\":true,\"url\":");
        json_string(stdout, url, nu);
        printf("}\n");
        // Die Firmware sichert die Zugangsdaten erst, nachdem sie den
        // Erfolg gemeldet hat.  Danach darf der Stick neu starten.
        fflush(stdout);
        sleep_ms(1500);
        return 0;
    }
    return fail("no answer from the stick");
}

static int cmd_image(const char *path)
{
    const char *err;
    image_t     img;
    if (!image_load(path, &img, &err)) return fail(err);
    printf("{\"ok\":true,\"version\":");
    json_string(stdout, img.version, strlen(img.version));
    printf(",\"size\":%zu}\n", img.len);
    image_free(&img);
    return 0;
}

typedef struct { size_t base, total; int last; } progress_t;

static void on_progress(size_t done, void *ctx)
{
    progress_t *p = ctx;
    const int   v = (int)((p->base + done) * 100 / p->total);
    if (v == p->last) return;
    p->last = v;
    phase("write", v);
}

static int cmd_flash(const char *serial, const char *path, bool erase)
{
    const char *err;
    image_t     img;
    if (!image_load(path, &img, &err)) return fail(err);
    phase("connect", 0);
    int fd = take_stick(serial, &err);
    if (fd < 0) return fail(err);
    if (!loader_open(fd, &err)) {
        // Nicht im Boot-Lader stehen lassen, auch wenn der Port tot ist
        for (int i = 0; i < 20 && !stick_restart(fd); i++) {
            sleep_ms(100);
            reopen(&fd, serial);
        }
        return fail(err);
    }

    // Einstellungen (WLAN) nur behalten, wenn die Aufteilung des Flash
    // dieselbe ist; sonst läge dort etwas anderes.
    if (!erase) {
        char have[33], want[33];
        md5_hex(img.data + IMAGE_TABLE_ADDR, IMAGE_TABLE_LEN, want);
        erase = !loader_md5(fd, IMAGE_TABLE_ADDR, IMAGE_TABLE_LEN, have) ||
                strcmp(have, want) != 0;
    }
    const size_t nvs_end = (size_t)img.nvs_addr + img.nvs_len;
    progress_t   p       = { 0, erase ? img.len : img.len - img.nvs_len, -1 };
    bool         ok;
    if (erase) {
        ok = loader_write(fd, 0, img.data, img.len, on_progress, &p, &err);
    } else {
        ok = loader_write(fd, 0, img.data, img.nvs_addr, on_progress, &p, &err);
        p.base = img.nvs_addr;
        ok = ok && loader_write(fd, (uint32_t)nvs_end, img.data + nvs_end, img.len - nvs_end,
                                on_progress, &p, &err);
    }
    if (!ok) return fail(err);

    phase("start", 100);
    improv_info_t info;
    if (!start_firmware(&fd, serial, &info, &err)) return fail(err);
    if (!is_hmxiao(&info, &err) || strcmp(info.version, img.version) != 0) {
        return fail("the stick did not start the new firmware");
    }
    printf("{\"ok\":true,\"settings_kept\":%s,", erase ? "false" : "true");
    print_info(&info);
    printf("}\n");
    image_free(&img);
    return 0;
}

// ───── Aufruf ───────────────────────────────────────────────────────────

static const char USAGE[] =
    "hmxiao " HMXIAO_VERSION "\n"
    "usage:\n"
    "  hmxiao list                     sticks on the USB ports (none is opened)\n"
    "  hmxiao bridge -s SERIAL [-l]    service: HB-RF-ETH on 127.0.0.1:3008 (-l: log to syslog)\n"
    "  hmxiao status                   state of the service\n"
    "  hmxiao ready [-t SECONDS]       wait until the service has the stick\n"
    "  hmxiao wait -s SERIAL [-t SECONDS]   wait until the stick is plugged in\n"
    "  hmxiao info -s SERIAL           firmware of the stick (restarts it)\n"
    "  hmxiao scan -s SERIAL           Wi-Fi networks (restarts it)\n"
    "  hmxiao wifi -s SERIAL           set up Wi-Fi; stdin: name, NUL, password\n"
    "  hmxiao image FILE               version of a firmware image\n"
    "  hmxiao flash -s SERIAL [-e] FILE     install firmware (-e: erase the settings)\n"
    "options for the bridge: -b ADDRESS, -p PORT, -c CONTROL_SOCKET, -y TTY (instead of -s)\n";

int main(int argc, char **argv)
{
    if (argc < 2) {
        fputs(USAGE, stderr);
        return 2;
    }
    const char     *cmd = argv[1];
    bridge_config_t cfg = { .bind_ip = "127.0.0.1", .port = BRIDGE_PORT };
    bool            erase = false, use_syslog = false;
    int             seconds = 10, o;
    optind = 2;
    while ((o = getopt(argc, argv, "s:t:b:p:c:y:el")) != -1) {
        switch (o) {
        case 's': cfg.serial = optarg; break;
        case 't': seconds = atoi(optarg); break;
        case 'b': cfg.bind_ip = optarg; break;
        case 'p': cfg.port = (uint16_t)atoi(optarg); break;
        case 'c': s_ctl = optarg; break;
        case 'y': cfg.tty = optarg; break;
        case 'e': erase = true; break;
        case 'l': use_syslog = true; break;
        default:  fputs(USAGE, stderr); return 2;
        }
    }
    cfg.ctl_path = s_ctl;
    const char *file = optind < argc ? argv[optind] : NULL;
    signal(SIGPIPE, SIG_IGN);

    if (strcmp(cmd, "list") == 0)               return cmd_list();
    if (strcmp(cmd, "status") == 0)             return cmd_status();
    if (strcmp(cmd, "ready") == 0)              return cmd_ready(seconds);
    if (strcmp(cmd, "image") == 0 && file)      return cmd_image(file);

    const bool serial_ok = stick_serial_valid(cfg.serial);
    if (strcmp(cmd, "bridge") == 0 && (serial_ok || cfg.tty)) {
        if (use_syslog) log_to_syslog();
        return bridge_run(&cfg);
    }
    if (serial_ok) {
        if (strcmp(cmd, "wait") == 0)           return cmd_wait(cfg.serial, seconds);
        if (strcmp(cmd, "info") == 0)           return cmd_info(cfg.serial);
        if (strcmp(cmd, "scan") == 0)           return cmd_scan(cfg.serial);
        if (strcmp(cmd, "wifi") == 0)           return cmd_wifi(cfg.serial);
        if (strcmp(cmd, "flash") == 0 && file)  return cmd_flash(cfg.serial, file, erase);
    }
    fputs(USAGE, stderr);
    return 2;
}
