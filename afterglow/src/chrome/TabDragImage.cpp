// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TabDragImage.h"

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace Afterglow {

QPixmap tabDragImage(const QVariantMap& look, qreal devicePixelRatio)
{
    const auto number = [&](const char* name) {
        return look.value(QLatin1String(name)).toReal();
    };
    const auto color = [&](const char* name) {
        return look.value(QLatin1String(name)).value<QColor>();
    };
    const QRectF bounds(0, 0, std::max(1.0, number("width")), std::max(1.0, number("height")));
    QPixmap image((bounds.size() * devicePixelRatio).toSize());
    image.setDevicePixelRatio(devicePixelRatio);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(number("opacity"));
    // The line is inside the bounds, as the border of a Rectangle in QML.
    const qreal line = number("lineWidth");
    const auto rounded = [&](qreal inset) {
        const QRectF rect = bounds.adjusted(inset, inset, -inset, -inset);
        const qreal radius = std::clamp(number("radius") - inset, 0.0, std::min(rect.width(), rect.height()) / 2);
        QPainterPath path;
        path.addRoundedRect(rect, radius, radius);
        return path;
    };
    const QPainterPath inner = rounded(line);
    painter.fillPath(rounded(0).subtracted(inner), color("line"));
    painter.fillPath(inner, color("fill"));

    const QFont font = look.value(QStringLiteral("font")).value<QFont>();
    const qreal margin = number("margin");
    const QRectF room = bounds.adjusted(margin, 0, -margin, 0);
    painter.setFont(font);
    painter.setPen(color("text"));
    painter.drawText(
        room, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
        QFontMetricsF(font).elidedText(look.value(QStringLiteral("title")).toString(), Qt::ElideRight, room.width()));
    return image;
}

} // namespace Afterglow
