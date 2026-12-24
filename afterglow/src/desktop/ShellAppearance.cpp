// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ShellAppearance.h"

#include "app/InstanceSocket.h"
#include "chrome/ChromeEngine.h"
#include "config/Settings.h"

#include <PhosphorIpc/IpcRouter.h>

#include <QColor>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMetaMethod>
#include <QMetaProperty>
#include <QQmlEngine>
#include <QThread>

#include <optional>

namespace Afterglow {

namespace {
Q_LOGGING_CATEGORY(lcShellAppearance, "afterglow.shellappearance")

/// The properties of Theme that read() takes.
constexpr const char* Sources[] = {"desktopActive", "dark", "surface", "text", "accent", "focus"};
} // namespace

ShellAppearance::ShellAppearance(SettingsStore& settings, std::chrono::milliseconds patience, QObject* parent)
    : QObject(parent)
    , m_settings(settings)
    , m_patience(patience)
{
    m_read.setSingleShot(true);
    m_read.setInterval(0);
    connect(&m_read, &QTimer::timeout, this, &ShellAppearance::read);
    connect(&m_settings, &SettingsStore::wantsShellColorsChanged, this, &ShellAppearance::follow);
    follow();
}

ShellAppearance::~ShellAppearance() = default;

void ShellAppearance::follow()
{
    if (!m_settings.wantsShellColors() || m_engine)
        return; // not needed, or it follows (or failed) already
    m_engine = std::make_unique<QQmlEngine>();
    collectInOnePiece(*m_engine);
    m_theme = m_engine->singletonInstance<QObject*>(QStringLiteral("Phosphor.Design"), QStringLiteral("Theme"));
    if (!m_theme) {
        qCWarning(lcShellAppearance) << "no Theme of Phosphor.Design: the colors of the shell are not used";
        return;
    }
    const QMetaObject* const meta = m_theme->metaObject();
    const QMetaMethod start = m_read.metaObject()->method(m_read.metaObject()->indexOfSlot("start()"));
    for (const char* source : Sources) {
        const QMetaProperty property = meta->property(meta->indexOfProperty(source));
        if (property.hasNotifySignal())
            connect(m_theme, property.notifySignal(), &m_read, start);
        else
            qCWarning(lcShellAppearance) << "Theme has no property" << source << "that tells its changes";
    }
    m_theme->setProperty("followDesktop", true);
    if (awaitColors()) {
        m_read.stop();
        read();
    } else {
        m_read.start();
    }
}

bool ShellAppearance::awaitColors()
{
    const QDeadlineTimer deadline(m_patience);
    // The reader tries again when a connection is refused and does not tell
    // it, so look here: a shell that crashed leaves its socket file.
    const QString socket = PhosphorIpc::IpcRouter::socketPathForApp(QStringLiteral("phosphor-appearance"));
    const bool served = QFileInfo::exists(socket) && !refusesConnections(socket);
    while (!m_theme->property("desktopAnswered").toBool()) {
        if (!served || deadline.hasExpired())
            return m_theme->property("desktopActive").toBool();
        QThread::msleep(1);
        // The reader of the Theme, its child, connects from a call that it
        // queues, in a thread of its own, and queues the answer. Nothing else
        // is delivered: a window can be under construction.
        const QObjectList readers = m_theme->children();
        for (QObject* reader : readers)
            QCoreApplication::sendPostedEvents(reader, QEvent::MetaCall);
    }
    return true;
}

void ShellAppearance::read()
{
    if (!m_theme || !m_theme->property("desktopActive").toBool()) {
        m_settings.setShellColors(std::nullopt);
        return;
    }
    const auto color = [this](const char* name) {
        const QColor c = m_theme->property(name).value<QColor>();
        return AfterglowVt::Rgb{std::uint8_t(c.red()), std::uint8_t(c.green()), std::uint8_t(c.blue())};
    };
    m_settings.setShellColors(ShellColors{.dark = m_theme->property("dark").toBool(),
                                          .background = color("surface"),
                                          .foreground = color("text"),
                                          .accent = color("accent"),
                                          .focus = color("focus")});
}

} // namespace Afterglow
