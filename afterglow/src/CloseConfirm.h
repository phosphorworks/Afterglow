// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>

#include <algorithm>

namespace Afterglow {

struct CloseConfirmPrompt
{
    QString heading;
    QString body;
    QString accept;
};

struct CloseConfirmScope
{
    enum class Kind {
        PaneInMultiPaneTab,
        MultiPaneTab,
        Generic,
    };

    Kind kind = Kind::Generic;
    /// Target phrase for Generic prompts ("this tab", "this window", "2 tabs", ...).
    QString what = {};
    /// Non-current tab title for MultiPaneTab prompts, empty when current or untitled.
    QString tabTitle = {};
    /// Total panes in the tab for PaneInMultiPaneTab and MultiPaneTab (> 1).
    int paneCount = 1;
};

inline CloseConfirmPrompt formatCloseConfirm(const QStringList& jobs, const CloseConfirmScope& scope)
{
    QString names = jobs.isEmpty() ? QString() : jobs.constLast();
    if (jobs.size() > 1) {
        names = jobs.mid(0, jobs.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + names;
    }
    const QString verb = jobs.size() == 1 ? QStringLiteral("is") : QStringLiteral("are");
    const QString pronoun = jobs.size() == 1 ? QStringLiteral("it") : QStringLiteral("them");

    if (scope.kind == CloseConfirmScope::Kind::PaneInMultiPaneTab && scope.paneCount > 1) {
        const int others = scope.paneCount - 1;
        const QString stayOpen = others == 1 ? QStringLiteral("The other pane in this tab stays open.")
                                             : QStringLiteral("The other %1 panes in this tab stay open.").arg(others);
        return {QStringLiteral("Close this pane?"),
                QStringLiteral("%1 %2 still running in this pane. %3").arg(names, verb, stayOpen),
                QStringLiteral("Close pane")};
    }

    if (scope.kind == CloseConfirmScope::Kind::MultiPaneTab && scope.paneCount > 1) {
        const QString heading = scope.tabTitle.isEmpty()
            ? QStringLiteral("Close tab (%1 panes)?").arg(scope.paneCount)
            : QStringLiteral("Close tab “%1” (%2 panes)?").arg(scope.tabTitle).arg(scope.paneCount);
        return {heading,
                QStringLiteral("%1 %2 still running in this tab. Closing the tab stops all %3 panes.")
                    .arg(names, verb)
                    .arg(scope.paneCount),
                QStringLiteral("Close tab")};
    }

    return {QStringLiteral("Close %1?").arg(scope.what),
            QStringLiteral("%1 %2 still running, and closing ends %3.").arg(names, verb, pronoun),
            QStringLiteral("Close")};
}

inline constexpr int MaxCloseConfirmProcesses = 6;

/// Combines active and idle close-confirm process rows, keeping active rows
/// ahead of idle rows up to @p maxRows.
inline QVariantList prioritizeCloseConfirmProcesses(const QVariantList& active, const QVariantList& idle,
                                                    int maxRows = MaxCloseConfirmProcesses)
{
    QVariantList result;
    const int limit = std::max(0, maxRows);
    result.reserve(std::min(limit, int(active.size() + idle.size())));
    for (const QVariant& row : active) {
        if (result.size() >= limit)
            return result;
        result.append(row);
    }
    for (const QVariant& row : idle) {
        if (result.size() >= limit)
            return result;
        result.append(row);
    }
    return result;
}

} // namespace Afterglow
