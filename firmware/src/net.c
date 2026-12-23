// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// net.c — WLAN-Station für HmXIAO.  Schnittstelle und Begründung in net.h.

#include "net.h"

#include <string.h>

#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "net";

#define NET_NVS_NS    "hmxiao"
#define NET_NVS_SSID  "wifi_ssid"
#define NET_NVS_PASS  "wifi_pass"

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASS
#define WIFI_PASS ""
#endif

// Antennenschalter des XIAO ESP32-C6 (Belegung aus arduino-esp32,
// variants/XIAO_ESP32C6: WIFI_ENABLE = 3, WIFI_ANT_CONFIG = 14).  Unter
// Arduino setzt initVariant() beide Pins beim Start; mit ESP-IDF tut das
// niemand, also hier.  GPIO3 Low schaltet den HF-Schalter ein, GPIO14
// wählt die Antenne: Low = eingebaute Keramikantenne, High = externe am
// U.FL.  Vorgabe ist die eingebaute — die funktioniert ohne Zubehör.  Wer
// eine externe Antenne angeschlossen hat (etwa im Gehäusedeckel), setzt
// CONFIG_HMXIAO_WIFI_EXT_ANTENNA (Kconfig.projbuild, Menü „HmXIAO“).
#define PIN_WIFI_ENABLE      3
#define PIN_WIFI_ANT_CONFIG  14
#ifdef CONFIG_HMXIAO_WIFI_EXT_ANTENNA
#define WIFI_EXT_ANTENNA 1
#else
#define WIFI_EXT_ANTENNA 0
#endif

#define MAX_RETRY              8           // schnelle Wiederholungen nach einem Abriss
#define SUPERVISOR_PERIOD_MS   (60 * 1000) // danach: ein Versuch je Minute, ohne Ende

static esp_netif_t   *s_sta_netif;
static char           s_ssid_buf[33];   // max 32 + NUL
static char           s_pass_buf[65];   // WPA2-PSK max 64 + NUL
static char           s_host_buf[24];   // "hmxiao-XXXX"
static volatile bool  s_connected;      // hat eine IPv4-Adresse
static volatile bool  s_associated;     // STA_CONNECTED .. STA_DISCONNECTED
static volatile bool  s_external_control;
static int            s_retry_count;
static int64_t        s_noip_since_us;  // seit wann assoziiert ohne Adresse

// ─── Helfer ────────────────────────────────────────────────────────────

static void antenna_select(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_WIFI_ENABLE) | (1ULL << PIN_WIFI_ANT_CONFIG),
        .mode         = GPIO_MODE_OUTPUT,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    gpio_set_level(PIN_WIFI_ENABLE, 0);
    gpio_set_level(PIN_WIFI_ANT_CONFIG, WIFI_EXT_ANTENNA);
    ESP_LOGI(TAG, "antenna: %s", WIFI_EXT_ANTENNA ? "external (U.FL)" : "built-in");
}

static void compute_hostname(void)
{
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_host_buf, sizeof(s_host_buf), "hmxiao-%02X%02X", mac[4], mac[5]);
}

static bool have_creds(void)
{
    return s_ssid_buf[0] != '\0';
}

// Schreibt die eigenen Zugangsdaten in den Treiber.  Nötig beim Start und
// wenn Improv das Steuer zurückgibt: Improv setzt für seinen Versuch eine
// eigene Konfiguration, und scheitert der, stünde sie sonst weiter im
// Treiber — jeder spätere Connect versuchte es mit den falschen Daten.
static void apply_sta_config(void)
{
    wifi_config_t wc = { 0 };
    // ssid (32) und password (64) brauchen keine NUL, wenn sie voll
    // sind: memcpy, nicht strlcpy — sonst fiele bei einer SSID mit 32
    // oder einem Hex-PSK mit 64 Zeichen das letzte weg.
    size_t sl = strlen(s_ssid_buf);
    if (sl > sizeof(wc.sta.ssid)) sl = sizeof(wc.sta.ssid);
    memcpy(wc.sta.ssid, s_ssid_buf, sl);
    size_t pl = strlen(s_pass_buf);
    if (pl > sizeof(wc.sta.password)) pl = sizeof(wc.sta.password);
    memcpy(wc.sta.password, s_pass_buf, pl);
    wc.sta.threshold.authmode = WIFI_AUTH_OPEN;   // offen oder WPA2 — nicht ausschließen
    wc.sta.pmf_cfg.capable    = true;
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wc);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_config: %s", esp_err_to_name(err));
    }
}

// ─── Events ────────────────────────────────────────────────────────────

static void event_cb(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;

    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        // Kein Power-Save vor jedem Connect: Mit aktivem Power-Save scheitern
        // ESP32-C6 an manchen WPA2-Mixed-APs mit 4WAY_HANDSHAKE_TIMEOUT.
        // net_init setzt es schon; hier erneut, falls die Station neu
        // gestartet wurde.
        esp_wifi_set_ps(WIFI_PS_NONE);
        // Improv startet die Station womöglich selbst und hat dann noch
        // keine Konfiguration gesetzt: Nur mit eigenen Zugangsdaten und
        // nicht unter Improv-Kontrolle verbinden.
        if (!s_external_control && have_creds()) {
            esp_wifi_connect();
        }

    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        s_associated    = true;
        s_noip_since_us = esp_timer_get_time();

    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *ev = data;
        s_associated = false;
        s_connected  = false;
        if (s_external_control) return;   // Improv hat das Sagen
        if (!have_creds()) return;
        if (s_retry_count < MAX_RETRY) {
            s_retry_count++;
            ESP_LOGW(TAG, "disconnected (reason %d) — retry %d/%d",
                     ev ? (int)ev->reason : -1, s_retry_count, MAX_RETRY);
            esp_wifi_connect();
        } else {
            ESP_LOGW(TAG, "disconnected (reason %d) — fast retries used up, "
                          "supervisor retries every %d s",
                     ev ? (int)ev->reason : -1, SUPERVISOR_PERIOD_MS / 1000);
        }

    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = data;
        s_retry_count = 0;
        s_connected   = true;
        ESP_LOGI(TAG, "got IP " IPSTR, IP2STR(&ev->ip_info.ip));

    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        // Lease verloren, Assoziation steht womöglich weiter.  Nicht mehr
        // als verbunden melden; bekommt DHCP keine neue Adresse, trennt der
        // Wächter nach einer Periode und verbindet neu.
        s_connected     = false;
        s_noip_since_us = esp_timer_get_time();
        ESP_LOGW(TAG, "lost IP");
    }
}

// ─── Wächter ───────────────────────────────────────────────────────────

// Läuft immer, auch wenn beim Start keine Zugangsdaten da waren: Improv
// kann sie später liefern, und ein späterer Abriss braucht dann jemanden,
// der es weiter versucht.  Die schnellen Wiederholungen im Event-Handler
// enden nach MAX_RETRY, und eine Assoziation ohne Adresse (DHCP-Lease
// verloren) meldet kein DISCONNECTED; beides fängt erst der Wächter.
static void supervisor_task(void *arg)
{
    (void)arg;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(SUPERVISOR_PERIOD_MS));
        if (s_external_control || !have_creds() || s_connected) continue;

        if (s_associated) {
            const int64_t noip_ms = (esp_timer_get_time() - s_noip_since_us) / 1000;
            if (noip_ms < SUPERVISOR_PERIOD_MS) continue;   // DHCP noch Zeit lassen
            // Assoziiert, aber seit einer Periode ohne Adresse: trennen.  Das
            // DISCONNECTED-Event verbindet mit frischem Budget neu.
            ESP_LOGW(TAG, "supervisor: associated without IP for %d s — reconnecting",
                     (int)(noip_ms / 1000));
            s_retry_count = 0;
            esp_wifi_disconnect();
        } else {
            ESP_LOGW(TAG, "supervisor: not connected — connecting to '%s'", s_ssid_buf);
            s_retry_count = 0;
            // Die eigenen Daten neu setzen: Scheiterte das beim Ende von
            // Improv (etwa weil der Treiber noch verband), stünde sonst
            // dessen Konfiguration bis zum Neustart im Treiber.
            apply_sta_config();
            esp_wifi_connect();
        }
    }
}

// ─── Zugangsdaten ──────────────────────────────────────────────────────

static void load_creds(void)
{
    s_ssid_buf[0] = '\0';
    s_pass_buf[0] = '\0';

    if (sizeof(WIFI_SSID) > 1) {   // Build-Makro gesetzt: nur für die Entwicklung
        strlcpy(s_ssid_buf, WIFI_SSID, sizeof(s_ssid_buf));
        strlcpy(s_pass_buf, WIFI_PASS, sizeof(s_pass_buf));
        ESP_LOGW(TAG, "credentials from build macro (development only)");
        return;
    }

    nvs_handle_t h;
    if (nvs_open(NET_NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    size_t sz_s = sizeof(s_ssid_buf);
    size_t sz_p = sizeof(s_pass_buf);
    esp_err_t err = nvs_get_str(h, NET_NVS_SSID, s_ssid_buf, &sz_s);
    if (err == ESP_OK) err = nvs_get_str(h, NET_NVS_PASS, s_pass_buf, &sz_p);
    nvs_close(h);
    if (err != ESP_OK) {
        s_ssid_buf[0] = '\0';
        s_pass_buf[0] = '\0';
    }
}

esp_err_t net_persist_creds(const char *ssid, const char *psk)
{
    if (!ssid) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NET_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_str(h, NET_NVS_SSID, ssid);
    if (err == ESP_OK) err = nvs_set_str(h, NET_NVS_PASS, psk ? psk : "");
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) {
        // Auch ohne Neustart gelten die neuen Daten: Der Wächter verbindet
        // nach einem späteren Abriss damit neu.
        strlcpy(s_ssid_buf, ssid, sizeof(s_ssid_buf));
        strlcpy(s_pass_buf, psk ? psk : "", sizeof(s_pass_buf));
        ESP_LOGI(TAG, "credentials stored for '%s'", s_ssid_buf);
    } else {
        ESP_LOGE(TAG, "storing credentials failed: %s", esp_err_to_name(err));
    }
    return err;
}

bool net_has_creds(void)
{
    return have_creds();
}

// ─── Start ─────────────────────────────────────────────────────────────

esp_err_t net_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    } else {
        ESP_ERROR_CHECK(err);
    }
    load_creds();

    antenna_select();   // vor dem ersten Funkkontakt

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_sta_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &event_cb, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &event_cb, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, &event_cb, NULL));

    compute_hostname();
    esp_netif_set_hostname(s_sta_netif, s_host_buf);

    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    if (have_creds()) {
        apply_sta_config();
        ESP_LOGI(TAG, "station starting, SSID '%s', host '%s'", s_ssid_buf, s_host_buf);
    } else {
        ESP_LOGW(TAG, "no credentials — station idle until Improv provides some");
    }
    ESP_ERROR_CHECK(esp_wifi_start());   // STA_START verbindet, falls Daten da sind

    xTaskCreate(supervisor_task, "net-sup", 3072, NULL, 4, NULL);
    return ESP_OK;
}

// ─── Abfragen ──────────────────────────────────────────────────────────

bool net_is_connected(void) { return s_connected; }

void net_set_external_control(bool on)
{
    s_external_control = on;
    ESP_LOGI(TAG, "external control %s", on ? "ON (Improv)" : "OFF");
    // Gibt Improv das Steuer zurück, während die Station nicht verbunden
    // ist, wurde ihr DISCONNECTED in dieser Zeit verschluckt.  Gleich neu
    // anstoßen, nicht erst beim nächsten Durchlauf des Wächters.
    if (!on && !s_connected && have_creds()) {
        s_retry_count = 0;
        ESP_LOGW(TAG, "Improv released control while disconnected — connecting to '%s'",
                 s_ssid_buf);
        apply_sta_config();   // ein gescheiterter Improv-Versuch steht sonst im Treiber
        esp_wifi_connect();
    }
}
