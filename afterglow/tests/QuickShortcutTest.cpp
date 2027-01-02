// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app/QuickShortcut.h"

#include <PhosphorShortcuts/IBackend.h>

#include <gtest/gtest.h>

#include <QKeySequence>

#include <memory>
#include <optional>

using namespace Afterglow;

namespace {

/// What the desktop knows of the shortcut. It outlives the backend, as the file of KGlobalAccel does.
struct Desktop
{
    std::optional<QKeySequence> stored; ///< the key that the desktop keeps for the next start
    QKeySequence key; ///< the key that works now; empty for none
    QKeySequence preferred; ///< the default, which is all that the portal gets
    int requests = 0; ///< the registrations and updates
};

/// Takes a registration and an update as KGlobalAccel does: a registration reads the stored key again, and only an
/// update replaces it.
class Backend : public PhosphorShortcuts::IBackend
{
public:
    explicit Backend(Desktop& desktop)
        : m_desktop(desktop)
    {
    }

    void registerShortcut(const QString&, const QKeySequence& defaultKeys, const QKeySequence& keys, const QString&,
                          bool) override
    {
        ++m_desktop.requests;
        m_desktop.preferred = defaultKeys;
        if (m_sent != keys)
            m_desktop.key = m_desktop.stored.value_or(keys);
        m_desktop.stored = m_desktop.key;
        m_sent = keys;
    }
    void updateShortcut(const QString&, const QKeySequence&, const QKeySequence& keys) override
    {
        ++m_desktop.requests;
        m_desktop.key = keys;
        m_desktop.stored = keys;
        m_sent = keys;
    }
    void unregisterShortcut(const QString&) override
    {
        m_desktop.key = {};
        m_desktop.stored.reset();
        m_sent.reset();
    }
    void forgetShortcut(const QString&) override
    {
        m_desktop.stored.reset();
    }
    void flush() override
    {
    }

private:
    Desktop& m_desktop;
    std::optional<QKeySequence> m_sent;
};

QKeySequence keys(const char* text)
{
    return QKeySequence::fromString(QLatin1String(text), QKeySequence::PortableText);
}

} // namespace

TEST(QuickShortcut, AChangeOfTheSettingChangesTheKeyAtOnce)
{
    Desktop desktop;
    int toggles = 0;
    auto owned = std::make_unique<Backend>(desktop);
    Backend* const backend = owned.get();
    QuickShortcut shortcut(std::move(owned), [&] {
        ++toggles;
    });
    shortcut.apply(QStringLiteral("Meta+Y"));
    EXPECT_EQ(desktop.key, keys("Meta+Y"));
    for (const char* const next : {"F12", "Meta+`", "Meta+Y"}) {
        SCOPED_TRACE(next);
        const int before = desktop.requests;
        shortcut.apply(QLatin1String(next));
        EXPECT_EQ(desktop.key, keys(next));
        EXPECT_EQ(desktop.preferred, keys(next));
        EXPECT_EQ(desktop.stored, keys(next));
        EXPECT_EQ(desktop.requests, before + 1);
    }
    Q_EMIT backend->activated(QStringLiteral("toggle-quick-terminal"));
    EXPECT_EQ(toggles, 1);

    // The same value again asks the desktop for nothing.
    const int before = desktop.requests;
    shortcut.apply(QStringLiteral("Meta+Y"));
    EXPECT_EQ(desktop.requests, before);
}

TEST(QuickShortcut, AnEmptySettingTakesTheKeyAwayUntilTheNextChange)
{
    Desktop desktop;
    QuickShortcut shortcut(std::make_unique<Backend>(desktop), [] { });
    shortcut.apply({});
    EXPECT_EQ(desktop.requests, 0);
    shortcut.apply(QStringLiteral("Meta+Y"));
    EXPECT_EQ(desktop.key, keys("Meta+Y"));
    shortcut.apply({});
    EXPECT_TRUE(desktop.key.isEmpty());
    shortcut.apply(QStringLiteral("F12"));
    EXPECT_EQ(desktop.key, keys("F12"));
}

TEST(QuickShortcut, AChangeFromAnEmptySettingTakesNoKeyOfAnEarlierRun)
{
    Desktop desktop;
    desktop.stored = keys("Meta+T");
    QuickShortcut shortcut(std::make_unique<Backend>(desktop), [] { });
    shortcut.apply({});
    EXPECT_TRUE(desktop.key.isEmpty());
    shortcut.apply(QStringLiteral("F12"));
    EXPECT_EQ(desktop.key, keys("F12"));
}

TEST(QuickShortcut, TheKeyOfTheDesktopSettingsStaysUntilTheSettingChanges)
{
    Desktop desktop;
    desktop.stored = keys("Meta+T");
    QuickShortcut shortcut(std::make_unique<Backend>(desktop), [] { });
    shortcut.apply(QStringLiteral("Meta+`"));
    EXPECT_EQ(desktop.key, keys("Meta+T"));
    shortcut.apply(QStringLiteral("F12"));
    EXPECT_EQ(desktop.key, keys("F12"));
}
