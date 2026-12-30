// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <PhosphorControl/ModuleTestHost.h>

#include <QCoreApplication>
#include <QDir>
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

} // namespace
