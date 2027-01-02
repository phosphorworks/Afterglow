// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "QuickShortcut.h"

#include <PhosphorShortcuts/IBackend.h>
#include <PhosphorShortcuts/Registry.h>

#include <QKeySequence>

#include <utility>

namespace Afterglow {

namespace {
// The desktop stores the shortcut under this name.
const QString ShortcutId = QStringLiteral("toggle-quick-terminal");
} // namespace

QuickShortcut::QuickShortcut(std::unique_ptr<PhosphorShortcuts::IBackend> backend, std::function<void()> toggle)
    : m_backend(std::move(backend))
    , m_registry(std::make_unique<PhosphorShortcuts::Registry>(m_backend.get()))
    , m_toggle(std::move(toggle))
{
}

QuickShortcut::~QuickShortcut() = default;

void QuickShortcut::apply(const QString& shortcut)
{
    const bool change = std::exchange(m_started, true);
    if (shortcut == m_applied)
        return;
    m_applied = shortcut;
    const QKeySequence keys = QKeySequence::fromString(shortcut, QKeySequence::PortableText);
    if (keys.isEmpty()) {
        m_registry->unbind(ShortcutId);
        m_registry->flush();
        return;
    }
    // bind() keeps the key that the desktop has, also one of an earlier run. A change takes that key away first. One
    // flush sends both, so that a portal gets the new key only.
    if (change)
        m_registry->purge(ShortcutId);
    m_registry->bind(ShortcutId, keys, QStringLiteral("Toggle the quick terminal"), m_toggle);
    m_registry->flush();
}

} // namespace Afterglow
