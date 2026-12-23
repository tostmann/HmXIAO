// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Dirk Tostmann; additional permission: see LICENSE-EXCEPTION.txt
//
// HmXIAO — HM-MOD-RPI-PCB an einem Seeed XIAO ESP32-C6.
//
// Die Firmware reicht die UART-Verbindung zum Funkmodul weiter, mehr
// nicht.  Zwei Wege führen zur Zentrale, beide laufen gleichzeitig:
//
//   USB   — der USB-Serial-JTAG des C6 trägt die Bytes des Moduls roh.
//           Auf der OpenCCU verbindet ein AddOn das Gerät mit der
//           Raw-UART-Schnittstelle.  Den Modul-Reset löst der Host über
//           die Baudrate aus (sink_usb.h) oder über einen Reset des C6
//           (RTS, ESP32-C6 TRM Tab. 32.4-2); die Firmware setzt das Modul
//           bei jedem Start zurück (source_uart).
//   Netz  — die Firmware verhält sich wie eine HB-RF-ETH-Platine, UDP
//           Port 3008 (Protokoll aus alexreinert/piVCCU, kernel/hb_rf_eth.c).
//
// Welcher Weg senden darf, entscheidet der TX-Lock der Bridge: Ein Modul
// verträgt nur einen Sender; nach 5 s Stille darf der andere (bridge.h).
// Die Firmware verwaltet das Modul nicht selbst — das tut der Client
// (source_uart.h).
//
// Start-Reihenfolge und warum:
//   1. USB-Reset-Wächter — als allererstes, vor dem WLAN.  Nach einem Reset
//                    über den USB-Port fand die Station des C6 laut der
//                    Improv-Lib in etwa 8 % der Fälle keinen AP mehr, bis
//                    zum nächsten Neustart; der Wächter startet dann
//                    einmal per Software neu (components/improv_wifi,
//                    usb_reset_guard.h).
//   2. bridge      — Source und Sinks brauchen sie.
//   3. source_uart — UART1 auf GPIO16/17, ein Reset-Puls ans Modul: Das ROM
//                    des C6 schreibt seine Bootmeldungen auf GPIO16 = D6,
//                    also ins Modul.
//   4. sink_usb    — installiert den USB-Serial-JTAG-Treiber.  MUSS vor
//                    improv_init() laufen, das denselben Treiber mitnutzt.
//   5. net         — Antennenschalter, Station; verbindet nur mit
//                    gespeicherten Zugangsdaten.
//   6. improv      — Window über USB: ohne Zugangsdaten 120 s, mit 30 s,
//                    verlängert durch jeden Improv-Rahmen.
//   7. sink_hbrfeth — bindet UDP 3008, sobald die Station eine Adresse hat.
//
// Eine Konsole gibt es nicht: Die Konsolenpins GPIO16/17 führen zum
// Modul, und USB trägt Nutzdaten.  Nach einer Panic liegt ein Coredump in der Partition
// "coredump" (sdkconfig.defaults).

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_app_desc.h"

#include "usb_reset_guard.h"

#include "version.h"
#include "bridge.h"
#include "source_uart.h"
#include "sink_usb.h"
#include "sink_hbrfeth.h"
#include "net.h"
#include "improv_glue.h"

static const char *TAG = "hmxiao";

void app_main(void)
{
    usb_reset_guard();

    const esp_app_desc_t *app = esp_app_get_description();
    ESP_LOGI(TAG, "%s v%s (%s %s), reset reason %d", FW_NAME, app->version,
             app->date, app->time, (int)esp_reset_reason());

    bridge_init();

    // Durchreichend ist die Quelle sofort bereit: gleich anhängen.
    source_t *uart = source_uart_init();
    if (uart) {
        bridge_attach_source(uart);
    } else {
        ESP_LOGE(TAG, "UART to the module not available");
    }

    sink_t *usb = sink_usb_init();
    bridge_attach_sink(usb, "usb");
    sink_start(usb);

    net_init();
    improv_init();

    sink_t *hb = sink_hbrfeth_init(0);
    bridge_attach_sink(hb, "hbrfeth");
    sink_start(hb);

    ESP_LOGI(TAG, "ready — USB and HB-RF-ETH (UDP 3008) run in parallel");
}
