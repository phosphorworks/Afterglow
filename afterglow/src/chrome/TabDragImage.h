// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPixmap>
#include <QVariantMap>

namespace Afterglow {

/// The picture of a dragged tab for the system drag. @p look is what the tab
/// bar shows under the pointer inside the window (ghostLook() of TabBar.qml):
/// title, width, height, margin, radius, lineWidth, fill, line, text, font and
/// opacity. The two look the same, so the tab does not change at the edge.
QPixmap tabDragImage(const QVariantMap& look, qreal devicePixelRatio);

} // namespace Afterglow
