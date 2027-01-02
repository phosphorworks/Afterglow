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

# The autogen folders do not exist yet when the resource libraries of the QML
# module compile.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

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
        qml/AfterglowPage.qml
        qml/BehaviorPage.qml
        qml/BlockedNotifications.qml
        qml/ChoiceRow.qml
        qml/ColorRow.qml
        qml/ColorsPage.qml
        qml/CurveEditing.qml
        qml/CurveRow.qml
        qml/DialogList.qml
        qml/DurationRow.qml
        qml/EditRow.qml
        qml/EffectParametersDialog.qml
        qml/EffectRow.qml
        qml/EffectsPage.qml
        qml/EntriesDialog.qml
        qml/EntryField.qml
        qml/EntryLine.qml
        qml/FallbackFonts.qml
        qml/FieldRow.qml
        qml/FolderRow.qml
        qml/FontFeaturesRow.qml
        qml/FontPage.qml
        qml/FontRow.qml
        qml/HintPatternsDialog.qml
        qml/InstalledFonts.qml
        qml/LigaturesRow.qml
        qml/ListMenu.qml
        qml/ModifierRow.qml
        qml/MoreRows.qml
        qml/MousePage.qml
        qml/NumberBox.qml
        qml/NumberRow.qml
        qml/NumberSlider.qml
        qml/OwnValueRow.qml
        qml/PackageQuestion.qml
        qml/PackageRows.qml
        qml/PackageSourcesDialog.qml
        qml/PageDialog.qml
        qml/PageRow.qml
        qml/PageSection.qml
        qml/PaletteRow.qml
        qml/PathPicker.qml
        qml/PathRow.qml
        qml/PermissionsPage.qml
        qml/PrivacyPage.qml
        qml/ProfileRow.qml
        qml/QuickTerminalPage.qml
        qml/SessionsPage.qml
        qml/SliderRow.qml
        qml/SortGrip.qml
        qml/SwitchRow.qml
        qml/SwitchSection.qml
        qml/SymbolFonts.qml
        qml/ThemeNote.qml
        qml/ValueField.qml
        qml/ValueList.qml
        qml/ValueListRow.qml
        qml/WindowPage.qml
        qml/WindowSizeRow.qml
        qml/Fonts.js
        qml/Steps.js
)
# The modules that the pages import. The settings app loads them, so the plugin
# must not link them.
foreach(_module PhosphorControlQml PhosphorDesignQml PhosphorSettingsQml PhosphorStyleQml)
    if(TARGET ${_module})
        add_dependencies(afterglow_control_module_qml ${_module})
    endif()
endforeach()
target_include_directories(afterglow_control_module_qml PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

find_package(PkgConfig REQUIRED)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)

add_library(afterglow_control_module_core STATIC
    afterglowcomposition.cpp
    afterglowcomposition.h
    afterglowmodulelogging.h
    afterglowpages.cpp
    afterglowpages.h
    afterglowsettings.cpp
    afterglowsettings.h
    configschema.cpp
    configschema.h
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
        PhosphorFsLoader::PhosphorFsLoader
        PhosphorPaths::PhosphorPaths
        Qt6::Core
    PRIVATE
        afterglow_pack_files
        afterglow_packages
        afterglow_setting_rules
        afterglow_settings_file
        afterglow_theme_files
        PkgConfig::FONTCONFIG
        Qt6::Gui
)
# The types, the ranges and the defaults of config.json, as this build of
# Afterglow writes them. The module holds them, so they cannot be missing or
# belong to another version.
get_target_property(_afterglow_config_schema afterglow_config_schema SCHEMA_FILE)
set_source_files_properties("${_afterglow_config_schema}" PROPERTIES
    GENERATED TRUE
    QT_RESOURCE_ALIAS config-schema.json
)
qt_add_resources(afterglow_control_module_core afterglow_control_module_schema
    PREFIX /org/phosphor/afterglow/controlmodule
    FILES "${_afterglow_config_schema}"
)
add_dependencies(afterglow_control_module_core afterglow_config_schema)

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
    VERSION ${PROJECT_VERSION}
)

phosphor_install_seam_plugin(afterglow_control_module SEAM control)
if(PROJECT_IS_TOP_LEVEL)
    # Facet loads the module only when both have the same ABI of the Phosphor
    # libraries. The package recipes read the required ABI from this file.
    phosphor_install_abi_manifest(
        DESTINATION "${CMAKE_INSTALL_DATADIR}/${AFTERGLOW_DATA_SUBDIR}"
        FOR afterglow_control_module
        FILENAME facet-abi.txt
    )
endif()

if(COMMAND phosphor_link_firewall)
    phosphor_link_firewall(afterglow_control_module_app
        TARGETS afterglow_control_module afterglow_control_module_core afterglow_control_module_qml
        FORBID "^(afterglow_app|afterglow_config|afterglow_scripting|afterglow_shaders|afterglow_shell|afterglow_audio|afterglow_overlayspec|afterglow_paths|afterglow_mux_.*|AfterglowRender|AfterglowVt|AfterglowPty|AfterglowProto|AfterglowImage)$"
        REASON "the afterglow Facet module must not link the terminal application, renderer, vt, mux or scripting libraries"
    )
endif()
