# SPDX-License-Identifier: MIT
#
# Improv-Serial: Kern, Filter für den gemeinsam genutzten Port, Backend für
# ESP-IDF und der USB-Reset-Wächter.  Lizenz: LICENSE in diesem Ordner.
idf_component_register(
    SRCS
        "src/improv_wifi.cpp"
        "src/serial_filter.cpp"
        "src/backend_idf.cpp"
        "src/usb_reset_guard.cpp"
    INCLUDE_DIRS
        "include"
    REQUIRES
        app_update
        esp_wifi
        esp_event
        esp_netif
        esp_timer
        nvs_flash
        log
        freertos
)
