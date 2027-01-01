// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <PhosphorControl/ModuleMetadata.h>
#include <PhosphorControl/ModuleTestHost.h>

#include <QCoreApplication>
#include <QDir>
#include <QJsonObject>
#include <QLocale>
#include <QPluginLoader>
#include <QTemporaryDir>
#include <gtest/gtest.h>

namespace {

TEST(AfterglowControlModuleTestHost, PassesModuleContract)
{
    int argc = 1;
    char arg0[] = "afterglow_settings_module_testhost";
    char* argv[] = {arg0, nullptr};
    QCoreApplication app(argc, argv);

    QTemporaryDir staging;
    ASSERT_TRUE(staging.isValid());

    PhosphorControl::ModuleTestHost host(QStringLiteral(AFTERGLOW_CONTROL_MODULE_PATH));
    host.setStagingDirectory(staging.path());
    const QStringList problems = host.run();
    EXPECT_TRUE(problems.isEmpty()) << qPrintable(problems.join(QLatin1Char('\n')));
}

// Terminal is below Apps, and its place there is 10.
TEST(AfterglowControlModuleTestHost, HasItsPlaceBelowApps)
{
    const QJsonObject plugin = QPluginLoader(QStringLiteral(AFTERGLOW_CONTROL_MODULE_PATH)).metaData();
    QStringList errors;
    const auto metadata = PhosphorControl::ModuleMetadata::parse(plugin.value(QLatin1String("MetaData")).toObject(),
                                                                 QLocale::c(), &errors);
    EXPECT_TRUE(errors.isEmpty()) << qPrintable(errors.join(QLatin1Char('\n')));
    EXPECT_EQ(metadata.id, QStringLiteral("afterglow"));
    // A module without a category goes below Apps.
    EXPECT_TRUE(metadata.category.isEmpty());
    EXPECT_TRUE(metadata.parent.isEmpty());
    EXPECT_EQ(metadata.order, 10);
}

} // namespace
