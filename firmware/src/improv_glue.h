// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// improv_glue.h — WLAN einrichten per Improv über USB.
//
// Nach dem Start lauscht die Firmware am USB auf Improv-Rahmen ("IMPROV"
// am Anfang): 120 s, wenn noch keine Zugangsdaten gespeichert sind, sonst
// 30 s.  Jeder Improv-Rahmen verlängert das Fenster, höchstens bis 1 h.
// Gelingt die Verbindung, speichert net_persist_creds() die Daten; die
// Station bleibt ohne Neustart verbunden.  Danach ist der USB-Port allein
// Datenweg zum Funkmodul.
//
// Voraussetzung: sink_usb_init() (Treiber) und net_init() (Netif, Event-
// Loop, WLAN-Treiber) sind gelaufen.  Das IDF-Backend der Lib nimmt die
// laufende Infrastruktur mit.

#ifndef HMXIAO_IMPROV_GLUE_H
#define HMXIAO_IMPROV_GLUE_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Öffnet das Fenster: hängt den Filter an sink_usb und startet den
// Improv-Task.  Mehrfacher Aufruf ohne Wirkung.
esp_err_t improv_init(void);

#ifdef __cplusplus
}
#endif

#endif // HMXIAO_IMPROV_GLUE_H
