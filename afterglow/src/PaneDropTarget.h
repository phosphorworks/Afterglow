// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "SplitTree.h"

#include <QPointF>
#include <QRectF>
#include <QString>

#include <algorithm>
#include <optional>

namespace Afterglow {

/// Directional drop target computed for a pointer inside a pane rectangle.
enum class PaneDropZone {
    None,
    Left,
    Right,
    Up,
    Down,
    Swap,
};

/// Normalized half-width of the centered swap box for pane-on-pane drags.
/// The middle 50% horizontally and vertically (0.25..0.75) triggers a swap.
inline constexpr qreal PaneDropSwapMargin = 0.25;

/// Classifies @p point within @p rect into a directional split zone (or center
/// swap when @p allowSwap is true). Returns PaneDropZone::None for empty
/// rectangles or points outside @p rect.
inline PaneDropZone classifyPaneDrop(const QRectF& rect, const QPointF& point, bool allowSwap)
{
    if (rect.width() <= 0.0 || rect.height() <= 0.0)
        return PaneDropZone::None;
    if (point.x() < rect.left() || point.x() > rect.right() || point.y() < rect.top() || point.y() > rect.bottom())
        return PaneDropZone::None;

    const qreal nx = (point.x() - rect.left()) / rect.width();
    const qreal ny = (point.y() - rect.top()) / rect.height();

    if (allowSwap && nx >= PaneDropSwapMargin && nx <= 1.0 - PaneDropSwapMargin && ny >= PaneDropSwapMargin
        && ny <= 1.0 - PaneDropSwapMargin) {
        return PaneDropZone::Swap;
    }

    const qreal dLeft = nx;
    const qreal dRight = 1.0 - nx;
    const qreal dUp = ny;
    const qreal dDown = 1.0 - ny;
    const qreal best = std::min({dLeft, dRight, dUp, dDown});

    if (best == dLeft)
        return PaneDropZone::Left;
    if (best == dRight)
        return PaneDropZone::Right;
    if (best == dUp)
        return PaneDropZone::Up;
    return PaneDropZone::Down;
}

/// Preview rectangle inside @p rect for @p zone: half of the pane along the
/// split edge, or the whole pane for Swap.
inline QRectF paneDropPreviewRect(const QRectF& rect, PaneDropZone zone)
{
    if (rect.width() <= 0.0 || rect.height() <= 0.0)
        return {};
    switch (zone) {
    case PaneDropZone::Left:
        return QRectF(rect.left(), rect.top(), rect.width() * 0.5, rect.height());
    case PaneDropZone::Right:
        return QRectF(rect.left() + rect.width() * 0.5, rect.top(), rect.width() * 0.5, rect.height());
    case PaneDropZone::Up:
        return QRectF(rect.left(), rect.top(), rect.width(), rect.height() * 0.5);
    case PaneDropZone::Down:
        return QRectF(rect.left(), rect.top() + rect.height() * 0.5, rect.width(), rect.height() * 0.5);
    case PaneDropZone::Swap:
        return rect;
    case PaneDropZone::None:
        return {};
    }
    return {};
}

/// Split direction for a directional drop zone, or nullopt for None/Swap.
inline std::optional<SplitTree::Direction> paneDropDirection(PaneDropZone zone)
{
    switch (zone) {
    case PaneDropZone::Left:
        return SplitTree::Direction::Left;
    case PaneDropZone::Right:
        return SplitTree::Direction::Right;
    case PaneDropZone::Up:
        return SplitTree::Direction::Up;
    case PaneDropZone::Down:
        return SplitTree::Direction::Down;
    case PaneDropZone::Swap:
    case PaneDropZone::None:
        return std::nullopt;
    }
    return std::nullopt;
}

/// Wire/QML zone token ("left", "right", "up", "down", "swap", or empty).
inline QString paneDropZoneName(PaneDropZone zone)
{
    switch (zone) {
    case PaneDropZone::Left:
        return QStringLiteral("left");
    case PaneDropZone::Right:
        return QStringLiteral("right");
    case PaneDropZone::Up:
        return QStringLiteral("up");
    case PaneDropZone::Down:
        return QStringLiteral("down");
    case PaneDropZone::Swap:
        return QStringLiteral("swap");
    case PaneDropZone::None:
        return {};
    }
    return {};
}

/// Phosphor.Design Icons name for @p zone.
inline QString paneDropIconName(PaneDropZone zone)
{
    switch (zone) {
    case PaneDropZone::Left:
        return QStringLiteral("paneLeft");
    case PaneDropZone::Right:
        return QStringLiteral("paneRight");
    case PaneDropZone::Up:
        return QStringLiteral("paneUp");
    case PaneDropZone::Down:
        return QStringLiteral("paneDown");
    case PaneDropZone::Swap:
        return QStringLiteral("swap");
    case PaneDropZone::None:
        return {};
    }
    return {};
}

/// Short label shown inside the drop preview pill for @p zone.
inline QString paneDropLabel(PaneDropZone zone, bool dockingTab)
{
    switch (zone) {
    case PaneDropZone::Left:
        return dockingTab ? QStringLiteral("Dock left") : QStringLiteral("Split left");
    case PaneDropZone::Right:
        return dockingTab ? QStringLiteral("Dock right") : QStringLiteral("Split right");
    case PaneDropZone::Up:
        return dockingTab ? QStringLiteral("Dock up") : QStringLiteral("Split up");
    case PaneDropZone::Down:
        return dockingTab ? QStringLiteral("Dock down") : QStringLiteral("Split down");
    case PaneDropZone::Swap:
        return QStringLiteral("Swap panes");
    case PaneDropZone::None:
        return {};
    }
    return {};
}

} // namespace Afterglow
