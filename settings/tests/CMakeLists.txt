# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(GTest REQUIRED)

qt_add_executable(afterglow_settings_tests
    test_afterglow_privacy_page.cpp
)
target_link_libraries(afterglow_settings_tests
    PRIVATE
        afterglow_control_module_core
        afterglow_control_module_qml
        afterglow_control_module_qmlplugin
        PhosphorControl::PhosphorControl
        PhosphorDesign::PhosphorDesignQml
        PhosphorDesignQmlplugin
        PhosphorStyle::PhosphorStyleQml
        PhosphorStyleQmlplugin
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        GTest::gtest
)
phosphor_gtest_discover_tests(afterglow_settings_tests
    PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
)
add_test(NAME PrivacyPageQmlTest.FusionStyle
    COMMAND $<TARGET_FILE:afterglow_settings_tests> --gtest_filter=PrivacyPageQmlTest.*
)
set_tests_properties(PrivacyPageQmlTest.FusionStyle PROPERTIES TIMEOUT 60)
phosphor_apply_command_test_isolation(PrivacyPageQmlTest.FusionStyle)
set_property(TEST PrivacyPageQmlTest.FusionStyle APPEND PROPERTY ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen"
    "QT_QUICK_CONTROLS_STYLE=Fusion"
)

# The other pages, with the QML modules that the settings app gives them.
find_package(Qt6 ${AFTERGLOW_QT_MIN} REQUIRED COMPONENTS Test)
qt_add_executable(afterglow_settings_pages_tests
    test_afterglow_pages.cpp
)
target_link_libraries(afterglow_settings_pages_tests
    PRIVATE
        afterglow_control_module_core
        afterglow_control_module_qml
        afterglow_control_module_qmlplugin
        afterglow_setting_rules
        PhosphorControl::PhosphorControlQml
        PhosphorControlQmlplugin
        PhosphorDesign::PhosphorDesignQml
        PhosphorDesignQmlplugin
        PhosphorSettings::PhosphorSettingsQml
        PhosphorSettingsQmlplugin
        PhosphorStyle::PhosphorStyleQml
        PhosphorStyleQmlplugin
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Test
        GTest::gtest
)
target_compile_definitions(afterglow_settings_pages_tests PRIVATE
    AFTERGLOW_TEST_FONTS="${PROJECT_SOURCE_DIR}/afterglow/tests/data"
    AFTERGLOW_MODULE_METADATA="${PROJECT_SOURCE_DIR}/settings/modules/afterglow/afterglow-module.json"
    AFTERGLOW_APP_DIRECTORY_NAME="${AFTERGLOW_APP_DIRECTORY_NAME}"
)
target_include_directories(afterglow_settings_pages_tests PRIVATE "${PROJECT_SOURCE_DIR}/afterglow/tests")
phosphor_gtest_discover_tests(afterglow_settings_pages_tests
    PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
)

qt_add_executable(afterglow_settings_module_testhost
    test_afterglow_module_testhost.cpp
)
target_link_libraries(afterglow_settings_module_testhost
    PRIVATE
        PhosphorControl::PhosphorControl
        PhosphorControl::PhosphorControlTest
        Qt6::Core
        GTest::gtest_main
)
target_compile_definitions(afterglow_settings_module_testhost PRIVATE
    AFTERGLOW_CONTROL_MODULE_PATH="$<TARGET_FILE:afterglow_control_module>"
    AFTERGLOW_CONTROL_MODULE_DIR="$<TARGET_FILE_DIR:afterglow_control_module>"
)
add_dependencies(afterglow_settings_module_testhost afterglow_control_module)
phosphor_gtest_discover_tests(afterglow_settings_module_testhost
    PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
)

# The settings of all pages. afterglow_config is the reader of Afterglow, which the module itself must not link.
qt_add_executable(afterglow_settings_values_tests
    test_afterglow_settings.cpp
)
target_link_libraries(afterglow_settings_values_tests
    PRIVATE
        afterglow_config
        afterglow_control_module_core
        afterglow_setting_rules
        Qt6::Test
        GTest::gtest
)
phosphor_gtest_discover_tests(afterglow_settings_values_tests
    PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
)

phosphor_apply_directory_test_isolation()
