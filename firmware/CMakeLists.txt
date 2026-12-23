# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Dirk Tostmann
cmake_minimum_required(VERSION 3.16)

# Komponenten in components/ findet ESP-IDF von selbst (dort: improv_wifi,
# MIT, siehe components/improv_wifi/LICENSE).

# Die einzige Stelle der Versionsnummer.  Sie steht im App-Deskriptor des
# Abbilds; die Firmware liest sie zur Laufzeit von dort (Improv meldet sie).
set(PROJECT_VER "0.1.9")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(hmxiao)
