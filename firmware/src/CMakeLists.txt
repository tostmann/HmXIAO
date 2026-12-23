# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Dirk Tostmann
idf_component_register(
    SRCS        "main.c"
                "bridge.c"
                "source_uart.c"
                "sink_usb.c"
                "sink_hbrfeth.c"
                "net.c"
                "improv_glue.cpp"
    INCLUDE_DIRS "."
    REQUIRES     driver esp_driver_usb_serial_jtag esp_driver_gpio
                 nvs_flash esp_wifi esp_event esp_netif lwip
                 esp_timer esp_app_format
                 improv_wifi
)
