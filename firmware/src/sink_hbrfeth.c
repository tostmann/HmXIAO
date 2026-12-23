// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// sink_hbrfeth.c — HB-RF-ETH-Emulation über UDP.  Protokoll und Quellen
// in sink_hbrfeth.h.

#include "sink_hbrfeth.h"
#include "bridge.h"
#include "net.h"
#include "source_uart.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include <string.h>
#include <errno.h>

static const char *TAG = "sink-hb";

#define T_CONNECT     0
#define T_DISCONNECT  1
#define T_KEEPALIVE   2
#define T_LED         3
#define T_RESET       4
#define T_STARTCONN   5
#define T_STOPCONN    6
#define T_FRAME       7

#define KA_TIMEOUT_US      5000000ULL
#define KA_OUT_PERIOD_US   1000000ULL

// Ein Slot gehört einem Host (IP).  Reißt dessen Verbindung ab
// (Keepalive-Timeout) oder kommt sein Reconnect von einem neuen Port,
// bleibt die Session im Slot stehen (connected=false, ip/endpoint_id/
// started bleiben): hb_rf_eth nimmt sie per V2-CONNECT mit seiner
// gespeicherten Endpoint-ID wieder auf (hb_rf_eth_try_connect mit
// currentEndpointIdentifier) und schickt danach KEIN neues StartConn —
// das sendet nur generic_raw_uart_open() beim ersten open() von
// /dev/raw-uart.  Erst DISCONNECT (Typ 1) vergisst die Session.
typedef struct {
    bool      connected;
    bool      started;
    bool      has_session; // endpoint_id gehört zu einer Session dieses Hosts
    uint32_t  ip;          // network-byte-order; 0 = Slot frei
    uint16_t  port;        // host-byte-order
    uint8_t   endpoint_id; // V2 reconnect tracking
    uint8_t   tx_counter;  // our outgoing counter
    int64_t   last_rx_us;
} hb_client_t;

static struct {
    sink_t                self;
    uint16_t              port;
    int                   sock;
    SemaphoreHandle_t     mtx;
    hb_client_t           clients[SINK_HBRFETH_MAX_CLIENTS];
    sink_hbrfeth_stats_t  stats;
    esp_timer_handle_t    ka_timer;
    bool                  started_flag;
} S;

// ───── Helpers ──────────────────────────────────────────────────────────

// CRC des Protokolls, wie hb_rf_eth_calc_crc: Startwert 0xd77f, Polynom
// 0x8005, MSB zuerst.
static uint16_t crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xd77f;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x8005) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static hb_client_t *find(uint32_t ip, uint16_t port)
{
    for (int i = 0; i < SINK_HBRFETH_MAX_CLIENTS; i++) {
        if (S.clients[i].connected && S.clients[i].ip == ip && S.clients[i].port == port) {
            return &S.clients[i];
        }
    }
    return NULL;
}

// Verbindung weg, Session bleibt für einen Resume stehen.
static void client_drop(hb_client_t *c)
{
    if (!c->connected) return;
    c->connected = false;
    S.stats.active_clients--;
    S.stats.total_disconnects++;
}

// Verbindung und Session weg (DISCONNECT vom Host).
static void client_forget(hb_client_t *c)
{
    client_drop(c);
    memset(c, 0, sizeof(*c));
}

// 0 heißt im V2-CONNECT „neue Session" und darf nie vergeben werden.
static uint8_t next_endpoint_id(uint8_t ep)
{
    ep += 2;
    return ep ? ep : 1;
}

static hb_client_t *find_or_create(uint32_t ip, uint16_t port)
{
    hb_client_t *c = find(ip, port);
    if (c) return c;

    // Gleicher Host, neuer Port: hb_rf_eth legt bei jedem try_connect einen
    // frischen Socket an (sock_create_kern), jeder Versuch kommt also von
    // einem neuen Quellport, alle 500 ms.  Der Host übernimmt seinen
    // bisherigen Slot samt Session.  Ohne diese Zuordnung wären nach vier
    // Versuchen alle Slots voll, jeder weitere CONNECT würde abgelehnt, und
    // der Kernel bliebe in "Timeout occured while connecting" hängen.
    for (int i = 0; i < SINK_HBRFETH_MAX_CLIENTS; i++) {
        c = &S.clients[i];
        if (c->ip == ip) {
            client_drop(c);
            c->port       = port;
            c->last_rx_us = esp_timer_get_time();
            return c;
        }
    }

    // Neuer Host: freier Slot, sonst der mit der ältesten gemerkten Session.
    hb_client_t *slot = NULL;
    for (int i = 0; i < SINK_HBRFETH_MAX_CLIENTS; i++) {
        c = &S.clients[i];
        if (c->connected) continue;
        if (c->ip == 0) { slot = c; break; }
        if (!slot || c->last_rx_us < slot->last_rx_us) slot = c;
    }
    if (!slot) return NULL;   // all slots taken
    memset(slot, 0, sizeof(*slot));
    slot->ip          = ip;
    slot->port        = port;
    slot->endpoint_id = 1;
    slot->last_rx_us  = esp_timer_get_time();
    return slot;
}

// Build [type, cnt, payload, crc-be] and sendto().  Reiner I/O-Helper —
// kein Mutex-Take, kein State-Mutate; Caller liefert cnt explizit.
// MSG_DONTWAIT: UDP-sendto kann bei voller TX-Queue blockieren; wir wollen
// das in keinem Pfad (on_rx-Fanout, keepalive im esp_timer-Task, in-mutex
// CONNECT-Reply).
//
// Der Puffer liegt auf dem Stack des Aufrufers, auch des esp_timer-Tasks
// (Keepalive, 3584 Byte Stack).  Deshalb klein: Längere Nutzdaten teilt
// on_rx() auf, alle anderen Aufrufer senden höchstens ein paar Byte.
#define EMIT_MAX_PAYLOAD  256

static void emit_typed(uint32_t ip, uint16_t port, uint8_t type, uint8_t cnt,
                       const uint8_t *payload, size_t plen)
{
    uint8_t buf[EMIT_MAX_PAYLOAD + 4];
    if (plen > EMIT_MAX_PAYLOAD) return;   // kein Aufrufer tut das (siehe oben)
    buf[0] = type;
    buf[1] = cnt;
    if (plen) memcpy(buf + 2, payload, plen);
    uint16_t crc = crc16(buf, 2 + plen);
    buf[2 + plen]     = (uint8_t)((crc >> 8) & 0xff);
    buf[2 + plen + 1] = (uint8_t)( crc       & 0xff);

    struct sockaddr_in dst = {
        .sin_family      = AF_INET,
        .sin_addr.s_addr = ip,
        .sin_port        = htons(port),
    };
    ssize_t w = sendto(S.sock, buf, plen + 4, MSG_DONTWAIT,
                       (struct sockaddr *)&dst, sizeof(dst));
    if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        S.stats.tx_dropped_eagain++;
    }
}

// In-mutex Variant: nimmt den counter aus clients[].  Caller MUSS mtx
// halten.  Wird nur noch aus handle_packet (CONNECT-Reply) gerufen, wo
// der Mutex ohnehin gehalten ist.
static void send_typed_locked(uint32_t ip, uint16_t port, uint8_t type,
                              const uint8_t *payload, size_t plen,
                              const uint8_t *cnt_override)
{
    uint8_t cnt;
    if (cnt_override) {
        cnt = *cnt_override;
    } else {
        hb_client_t *c = find(ip, port);
        cnt = c ? c->tx_counter++ : 0;
    }
    emit_typed(ip, port, type, cnt, payload, plen);
}

// ───── Packet handling ──────────────────────────────────────────────────

static void handle_packet(const uint8_t *data, size_t len, uint32_t ip, uint16_t port)
{
    if (len < 4) return;
    uint16_t crc_calc = crc16(data, len - 2);
    uint16_t crc_recv = ((uint16_t)data[len - 2] << 8) | data[len - 1];
    if (crc_calc != crc_recv) {
        S.stats.bad_crc++;
        ESP_LOGW(TAG, "bad CRC from %d.%d.%d.%d:%u (calc %04x recv %04x)",
                 (int)((ip      ) & 0xff), (int)((ip >>  8) & 0xff),
                 (int)((ip >> 16) & 0xff), (int)((ip >> 24) & 0xff),
                 port, crc_calc, crc_recv);
        return;
    }

    uint8_t       type    = data[0];
    uint8_t       cnt     = data[1];   // mutable for counter_override
    const uint8_t *payload = data + 2;
    size_t        plen    = len - 4;

    xSemaphoreTake(S.mtx, portMAX_DELAY);

    hb_client_t *c = (type == T_CONNECT) ? find_or_create(ip, port)
                                         : find(ip, port);
    if (!c) {
        // Alles außer CONNECT von einem unbekannten Host: verwerfen.
        if (type == T_CONNECT) {
            // find_or_create gab NULL: alle Slots belegt
            ESP_LOGW(TAG, "all client slots taken — reject CONNECT");
        }
        xSemaphoreGive(S.mtx);
        return;
    }
    c->last_rx_us = esp_timer_get_time();

    switch (type) {
    case T_CONNECT:
        if (!c->connected) {
            c->connected = true;
            S.stats.active_clients++;
            S.stats.total_connects++;
        }
        if (plen == 1 && payload[0] == 1) {
            // V1: reply [status=1, mirror_cnt].  V1 kennt kein Resume,
            // jeder CONNECT ist eine neue Session.
            c->endpoint_id = next_endpoint_id(c->endpoint_id);
            c->started     = false;
            c->has_session = true;
            uint8_t resp[2] = { 1, cnt };
            send_typed_locked(ip, port, T_CONNECT, resp, 2, NULL);
            ESP_LOGI(TAG, "V1 CONNECT from %d.%d.%d.%d:%u (ep_id=%u)",
                     (int)((ip      )&0xff), (int)((ip >>  8)&0xff),
                     (int)((ip >> 16)&0xff), (int)((ip >> 24)&0xff),
                     port, c->endpoint_id);
        } else if (plen == 2 && payload[0] == 2) {
            // V2: reply [status=2, mirror_cnt, server_ep_id]
            //
            // Semantik des V2-CONNECT (hb_rf_eth.c):
            //   client_ep == 0  → erste Verbindung (hb_rf_eth_connect), wir
            //                     wählen die ep_id; StartConn folgt mit dem
            //                     ersten open() der CCU.
            //   client_ep != 0  → Wiederaufnahme: Der Kernel hat 5 s kein
            //                     Paket gesehen (WLAN-Aussetzer, Neustart
            //                     dieser Firmware), baut mit frischem
            //                     Socket neu auf und meldet sich mit der
            //                     zuletzt vergebenen ep_id.  Hält die CCU
            //                     /dev/raw-uart offen, folgt bei hb_rf_eth
            //                     ab 1.26 wieder StartConn, bei 1.24 nicht.
            //
            // Kennen wir die Session (gleiche ep_id im Slot dieses Hosts),
            // bleibt `started`, wie es war.
            //
            // Kennen wir sie nicht (diese Firmware ist neu gestartet und
            // hat das Modul zurückgesetzt), bekommt der Kernel eine neue
            // ep_id.  Er übernimmt sie, und hb_rf_eth ab 1.26 (OpenCCU
            // 3.89.14 hat 1.29) meldet die Sitzung als verloren
            // (session_lost); die CCU startet dann multimacd neu.  Mit
            // seiner alten ep_id hielte er das Modul für unverändert.  Auf
            // StartConn warten wir nicht: Von 1.24 käme keines, und die
            // Richtung Modul → CCU bliebe stumm, bis die CCU /dev/raw-uart
            // neu öffnet.  Hat gerade niemand das Gerät offen, puffert der
            // Kernel die Bytes — harmlos.
            uint8_t client_ep = payload[1];
            const char *how;
            if (client_ep == 0) {
                c->endpoint_id = next_endpoint_id(c->endpoint_id);
                c->started     = false;
                how = "new session";
            } else if (c->has_session && client_ep == c->endpoint_id) {
                how = "resume";
            } else {
                do {
                    c->endpoint_id = next_endpoint_id(c->endpoint_id);
                } while (c->endpoint_id == client_ep);
                c->started     = true;
                how = "unknown session replaced, StartConn assumed";
            }
            c->has_session = true;
            uint8_t resp[3] = { 2, cnt, c->endpoint_id };
            send_typed_locked(ip, port, T_CONNECT, resp, 3, NULL);
            ESP_LOGI(TAG, "V2 CONNECT from %d.%d.%d.%d:%u (ep_id=%u, %s, started=%d)",
                     (int)((ip      )&0xff), (int)((ip >>  8)&0xff),
                     (int)((ip >> 16)&0xff), (int)((ip >> 24)&0xff),
                     port, c->endpoint_id, how, (int)c->started);
        }
        break;
    case T_DISCONNECT:
        ESP_LOGI(TAG, "DISCONNECT from client");
        client_forget(c);
        break;
    case T_KEEPALIVE:
        // last_rx_us already updated above
        break;
    case T_LED:
        // Keine LED, die dem Funkmodul gehört: ohne Wirkung.
        break;
    case T_RESET: {
        // Nur der Puls, keine weitere Bedeutung: Der Host verwaltet das
        // Modul selbst (Bootloader, Applikation).  Der Puls dauert rund
        // 150 ms; den Mutex vorher freigeben, sonst stünde so lange auch
        // on_rx und damit die RX-Pumpe des UART, die auch USB versorgt.
        // Wirkt auch auf einen Client am USB: Es gibt nur ein Modul.
        xSemaphoreGive(S.mtx);
        esp_err_t r = source_uart_reset_module();
        ESP_LOGI(TAG, "T_RESET: module reset %s", r == ESP_OK ? "done" : esp_err_to_name(r));
        return;   // Mutex schon frei
    }
    case T_STARTCONN: {
        // Öffnet das erste Programm /dev/raw-uart, kommt ein Reset: Es soll
        // den Boot-Lader vorfinden.  OpenCCU 3.89.14 für x86_64 erkennt beim
        // Update der Modul-Firmware die laufende Anwendung nicht und ließe
        // das Modul sonst ohne Firmware zurück.  Schon offen: kein Reset.
        const bool first = !c->started;
        c->started = true;
        ESP_LOGI(TAG, "StartConn — frames will now flow%s", first ? ", module reset" : "");
        if (first) {
            xSemaphoreGive(S.mtx);
            source_uart_reset_module();
            return;   // Mutex schon frei
        }
        break;
    }
    case T_STOPCONN:
        c->started = false;
        ESP_LOGI(TAG, "StopConn — frames suspended");
        break;
    case T_FRAME: {
        // Bytes ans Modul.  Mutex vorher freigeben: bridge_tx_to_source
        // kann in uart_write_bytes() warten.
        S.stats.rx_frames_from_clients++;
        xSemaphoreGive(S.mtx);
        bridge_tx_to_source(&S.self, payload, plen);
        return;  // mtx already released
    }
    default:
        S.stats.unknown_type++;
        ESP_LOGW(TAG, "unknown type=%u", type);
        break;
    }

    xSemaphoreGive(S.mtx);
}

// ───── Tasks ────────────────────────────────────────────────────────────

static void rx_task(void *arg)
{
    (void)arg;

    while (!net_is_connected()) vTaskDelay(pdMS_TO_TICKS(500));

    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) {
        ESP_LOGE(TAG, "socket failed errno=%d", errno);
        vTaskDelete(NULL);
        return;
    }
    struct sockaddr_in addr = {
        .sin_family      = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port        = htons(S.port),
    };
    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind(:%u) errno=%d", S.port, errno);
        close(s);
        vTaskDelete(NULL);
        return;
    }
    S.sock = s;
    S.started_flag = true;
    ESP_LOGI(TAG, "HB-RF-ETH UDP-listener bound on :%u", S.port);

    uint8_t buf[1500];
    struct sockaddr_in src;
    socklen_t srclen;
    while (1) {
        srclen = sizeof(src);
        int n = recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr *)&src, &srclen);
        if (n < 0) {
            if (errno == EINTR) continue;
            ESP_LOGW(TAG, "recvfrom errno=%d", errno);
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        handle_packet(buf, (size_t)n, src.sin_addr.s_addr, ntohs(src.sin_port));
    }
}

static void keepalive_tick(void *arg)
{
    (void)arg;
    if (!S.started_flag) return;
    int64_t now = esp_timer_get_time();

    // Läuft im shared esp_timer-Task — sendto() darf den NICHT lange
    // blockieren (würde alle anderen periodischen Timer mitziehen).
    // Snapshot der KA-fälligen Clients unter Mutex, dann sendto ohne
    // Mutex über emit_typed (MSG_DONTWAIT).
    struct { uint32_t ip; uint16_t port; uint8_t cnt; } snap[SINK_HBRFETH_MAX_CLIENTS];
    int nsnap = 0;

    xSemaphoreTake(S.mtx, portMAX_DELAY);
    for (int i = 0; i < SINK_HBRFETH_MAX_CLIENTS; i++) {
        hb_client_t *c = &S.clients[i];
        if (!c->connected) continue;
        if ((uint64_t)(now - c->last_rx_us) > KA_TIMEOUT_US) {
            ESP_LOGW(TAG, "keepalive timeout for %d.%d.%d.%d:%u "
                          "(session ep_id=%u started=%d kept for resume)",
                     (int)((c->ip      )&0xff), (int)((c->ip >>  8)&0xff),
                     (int)((c->ip >> 16)&0xff), (int)((c->ip >> 24)&0xff),
                     c->port, c->endpoint_id, (int)c->started);
            S.stats.keepalive_timeouts++;
            client_drop(c);
            continue;
        }
        snap[nsnap].ip   = c->ip;
        snap[nsnap].port = c->port;
        snap[nsnap].cnt  = c->tx_counter++;
        nsnap++;
    }
    xSemaphoreGive(S.mtx);

    for (int i = 0; i < nsnap; i++) {
        emit_typed(snap[i].ip, snap[i].port, T_KEEPALIVE, snap[i].cnt, NULL, 0);
    }
}

// ───── sink_t-Hooks ─────────────────────────────────────────────────────

// Das Modul hat Bytes geliefert → an jeden Host mit StartConn als Typ 7.
// hb_rf_eth reicht sie Byte für Byte an generic_raw_uart weiter; eine
// Rahmengrenze erwartet es nicht.  Mehr als EMIT_MAX_PAYLOAD Byte gehen
// deshalb als mehrere Pakete hinaus, jedes mit eigenem Zähler; den Zähler
// eines Typ-7-Pakets wertet hb_rf_eth_recv_threadproc nicht aus.
static void on_rx(sink_t *self, const uint8_t *data, size_t len)
{
    (void)self;
    if (!data || !len) return;
    const size_t pieces = (len + EMIT_MAX_PAYLOAD - 1) / EMIT_MAX_PAYLOAD;

    // Empfänger unter dem Mutex festhalten (samt tx_counter), dann ohne
    // Mutex senden — sonst hielte ein langsames sendto() (lwIP-Sende-
    // warteschlange) die RX-Pumpe des UART auf.
    struct { uint32_t ip; uint16_t port; uint8_t cnt; } snap[SINK_HBRFETH_MAX_CLIENTS];
    int nsnap = 0;

    xSemaphoreTake(S.mtx, portMAX_DELAY);
    for (int i = 0; i < SINK_HBRFETH_MAX_CLIENTS; i++) {
        hb_client_t *c = &S.clients[i];
        if (!c->connected) continue;
        if (!c->started) {
            S.stats.tx_dropped_not_started++;
            continue;
        }
        snap[nsnap].ip   = c->ip;
        snap[nsnap].port = c->port;
        snap[nsnap].cnt  = c->tx_counter;
        c->tx_counter    = (uint8_t)(c->tx_counter + pieces);
        nsnap++;
        S.stats.tx_frames_to_clients += (uint32_t)pieces;
    }
    xSemaphoreGive(S.mtx);

    for (int i = 0; i < nsnap; i++) {
        for (size_t k = 0; k < pieces; k++) {
            const size_t off = k * EMIT_MAX_PAYLOAD;
            const size_t n   = (len - off < EMIT_MAX_PAYLOAD) ? len - off : EMIT_MAX_PAYLOAD;
            emit_typed(snap[i].ip, snap[i].port, T_FRAME,
                       (uint8_t)(snap[i].cnt + k), data + off, n);
        }
    }
}

static const char *describe(sink_t *s)
{
    (void)s;
    static char buf[48];
    snprintf(buf, sizeof(buf), "HB-RF-ETH UDP :%u (%d/%d clients)",
             S.port, S.stats.active_clients, SINK_HBRFETH_MAX_CLIENTS);
    return buf;
}

static esp_err_t op_start(sink_t *s)
{
    (void)s;
    // Stack 6 KB: rx_task hat 1500 Byte Puffer auf dem Stack, dazu den
    // lwIP-Pfad durch recvfrom().  Mit 4 KB lief der Stack beim ersten
    // CONNECT über.
    xTaskCreate(rx_task, "hb_rx", 6144, NULL, 4, NULL);

    esp_timer_create_args_t a = {
        .callback        = keepalive_tick,
        .arg             = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name            = "hb-ka",
    };
    if (esp_timer_create(&a, &S.ka_timer) == ESP_OK) {
        esp_timer_start_periodic(S.ka_timer, KA_OUT_PERIOD_US);
    }
    return ESP_OK;
}

static const struct sink_ops s_ops = {
    .on_source_rx = on_rx,
    .start        = op_start,
    .stop         = NULL,
    .describe     = describe,
};

sink_t *sink_hbrfeth_init(uint16_t port)
{
    memset(&S, 0, sizeof(S));
    S.port = port ? port : SINK_HBRFETH_DEFAULT_PORT;
    S.sock = -1;
    S.mtx  = xSemaphoreCreateMutex();
    S.self.ops = &s_ops;
    return &S.self;
}

void sink_hbrfeth_get_stats(sink_hbrfeth_stats_t *out)
{
    if (!out) return;
    xSemaphoreTake(S.mtx, portMAX_DELAY);
    *out = S.stats;
    out->port = S.port;
    xSemaphoreGive(S.mtx);
}
