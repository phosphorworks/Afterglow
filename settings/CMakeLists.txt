# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later

# The module holds the schema of the settings, which afterglow writes.
if(CMAKE_CROSSCOMPILING)
    message(STATUS "Afterglow: a cross build cannot run afterglow, so it has no Facet control module")
    return()
endif()

find_package(Qt6 ${AFTERGLOW_QT_MIN} REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2)

add_subdirectory(modules/afterglow)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
