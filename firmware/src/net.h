// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// net.h — WLAN-Station für HmXIAO.
//
// Nur Station, kein eigener Access Point: HmXIAO hat keine Weboberfläche.
// Eingerichtet wird das WLAN nur über Improv am USB (improv_glue); die Zugangsdaten liegen im NVS-Namespace "hmxiao"
// (Keys "wifi_ssid", "wifi_pass").  Die Build-Makros WIFI_SSID/WIFI_PASS
// sind nur ein Behelf für die Entwicklung und gehen vor NVS; leer heißt
// NVS.
//
// Ohne Zugangsdaten bleibt die Station still, bis Improv welche liefert.
// Mit Zugangsdaten verbindet sie sich und hält die Verbindung: einige
// schnelle Wiederholungen nach einem Abriss, danach ein Wächter, der es
// jede Minute erneut versucht — ohne Ende, denn ohne Weboberfläche gibt es
// keinen anderen Weg zurück.

#ifndef HMXIAO_NET_H
#define HMXIAO_NET_H

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Initialisiert NVS, TCP/IP, Event-Loop und WLAN-Treiber und startet die
// Station.  Mit Zugangsdaten verbindet sie sich, ohne wartet sie auf
// Improv.  Schaltet vorher den Antennenschalter des XIAO ESP32-C6.
esp_err_t net_init(void);

// True, solange die Station eine IPv4-Adresse hat.  Assoziiert ohne
// Adresse zählt nicht als verbunden.
bool net_is_connected(void);

// Schreibt die Zugangsdaten in den NVS-Namespace "hmxiao".  Ruft
// improv_glue nach erfolgreicher Provisionierung auf; der nächste Start
// verbindet dann ohne Improv.
esp_err_t net_persist_creds(const char *ssid, const char *psk);

// true: Improv steuert das WLAN, net.c verbindet nicht selbst neu.
// false: net.c übernimmt wieder und stößt einen Connect an, falls die
// Station gerade nicht verbunden ist.
void net_set_external_control(bool on);

// True, wenn Zugangsdaten vorhanden sind (Build-Makro oder NVS).
// improv_glue wählt danach die Länge des Windows (30 s oder 120 s).
bool net_has_creds(void);

#ifdef __cplusplus
}
#endif

#endif // HMXIAO_NET_H
