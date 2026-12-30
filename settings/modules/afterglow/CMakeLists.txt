# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The `afterglow` control module: a plugin of the `control` seam that a
# phosphor-control ModuleHost (Facet) loads. It exposes Afterglow's persistent
# settings pages backed by Afterglow's JSON config file without linking the
# terminal application, renderer, vt, mux or scripting libraries.

include("${AFTERGLOW_PHOSPHOR_SUITE_MODULE}")
if(AFTERGLOW_PHOSPHOR_LIBS_SOURCE_DIR AND EXISTS "${AFTERGLOW_PHOSPHOR_LIBS_SOURCE_DIR}/cmake/PhosphorLinkFirewall.cmake")
    include("${AFTERGLOW_PHOSPHOR_LIBS_SOURCE_DIR}/cmake/PhosphorLinkFirewall.cmake")
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(_afterglow_control_qml_import_paths "${CMAKE_BINARY_DIR}/qml")
if(DEFINED PhosphorControl_STATIC_QML_IMPORT_PATH)
    list(APPEND _afterglow_control_qml_import_paths "${PhosphorControl_STATIC_QML_IMPORT_PATH}")
endif()

add_library(afterglow_control_module_qml STATIC)
target_link_libraries(afterglow_control_module_qml PUBLIC Qt6::Core Qt6::Qml)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)
qt_add_qml_module(afterglow_control_module_qml
    URI org.phosphor.afterglow.controlmodule
    VERSION 1.0
    IMPORT_PATH ${_afterglow_control_qml_import_paths}
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/org/phosphor/afterglow/controlmodule
    QML_FILES
        qml/PrivacyPage.qml
)
if(TARGET PhosphorDesignQmlplugin)
    add_dependencies(afterglow_control_module_qml PhosphorDesignQmlplugin)
endif()
target_include_directories(afterglow_control_module_qml PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_library(afterglow_control_module_core STATIC
    afterglowcomposition.cpp
    afterglowcomposition.h
    afterglowconfigstore.cpp
    afterglowconfigstore.h
    afterglowmodulelogging.h
    privacypagecontroller.cpp
    privacypagecontroller.h
)
target_include_directories(afterglow_control_module_core
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${PROJECT_SOURCE_DIR}/libs/afterglow-render/include
)
target_compile_definitions(afterglow_control_module_core PRIVATE
    AFTERGLOW_APP_DIRECTORY_NAME="${AFTERGLOW_APP_DIRECTORY_NAME}"
)
target_link_libraries(afterglow_control_module_core
    PUBLIC
        PhosphorConfig::PhosphorConfig
        PhosphorControl::PhosphorControl
        PhosphorPaths::PhosphorPaths
        Qt6::Core
    PRIVATE
        afterglow_settings_file
)

# The other settings: config.json for each key of the schema, the pages as data
# and the message about a mistake in the file. These pages have no QML yet, so
# the plugin does not link this library, and only the tests build it. When the
# pages are here, link it into afterglow_control_module_core. In
# AfterglowComposition, give AfterglowSettings the shared JsonBackend and the
# installed config-schema.json, and register its pages and its notice.
add_library(afterglow_control_module_settings STATIC EXCLUDE_FROM_ALL
    afterglowpages.cpp
    afterglowpages.h
    afterglowsettings.cpp
    afterglowsettings.h
    configschema.cpp
    configschema.h
)
target_link_libraries(afterglow_control_module_settings
    PUBLIC
        afterglow_control_module_core
        PhosphorFsLoader::PhosphorFsLoader
    PRIVATE
        afterglow_setting_rules
        afterglow_settings_file
)

add_library(afterglow_control_module MODULE
    afterglowmodule.cpp
    afterglowmodule.h
)
target_link_libraries(afterglow_control_module
    PRIVATE
        afterglow_control_module_core
        afterglow_control_module_qml
        afterglow_control_module_qmlplugin
        PhosphorControl::PhosphorControl
        Qt6::Core
)
set_target_properties(afterglow_control_module PROPERTIES
    PREFIX ""
    OUTPUT_NAME afterglow
    AUTOMOC ON
)

phosphor_add_control_module_metadata(afterglow_control_module
    METADATA ${CMAKE_CURRENT_SOURCE_DIR}/afterglow-module.json
)

phosphor_install_seam_plugin(afterglow_control_module SEAM control)

if(COMMAND phosphor_link_firewall)
    phosphor_link_firewall(afterglow_control_module_app
        TARGETS afterglow_control_module afterglow_control_module_core afterglow_control_module_qml
                afterglow_control_module_settings
        FORBID "^(afterglow_app|afterglow_config|afterglow_scripting|afterglow_shaders|afterglow_shell|afterglow_audio|afterglow_overlayspec|afterglow_paths|afterglow_mux_.*|AfterglowRender|AfterglowVt|AfterglowPty|AfterglowProto|AfterglowImage)$"
        REASON "the afterglow Facet module must not link the terminal application, renderer, vt, mux or scripting libraries"
    )
endif()
