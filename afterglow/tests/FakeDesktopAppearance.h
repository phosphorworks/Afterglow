// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QJsonObject>
#include <QObject>

namespace Afterglow {

/// The target `appearance` of a desktop shell, for a router on a socket of the test.
class FakeDesktopAppearance : public QObject
{
    Q_OBJECT
public:
    QJsonObject current;
    Q_INVOKABLE QJsonObject get()
    {
        return current;
    }
Q_SIGNALS:
    void changed(const QJsonObject& appearance);
};

} // namespace Afterglow
