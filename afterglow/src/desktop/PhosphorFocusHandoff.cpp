// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/PhosphorFocusHandoff.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QPointer>

#include <utility>

namespace Afterglow {

namespace {

Q_LOGGING_CATEGORY(lcPhosphorFocus, "afterglow.desktop", QtInfoMsg)

} // namespace

PhosphorFocusHandoff::PhosphorFocusHandoff(QObject* parent)
    : QObject(parent)
{
    m_client.setConnectTimeout(DefaultConnectTimeoutMs);
}

PhosphorFocusHandoff::~PhosphorFocusHandoff()
{
    m_client.close();
}

void PhosphorFocusHandoff::setSocketPathOverride(std::optional<QString> path)
{
    if (m_socketOverride == path) {
        return;
    }
    m_client.close();
    m_socketOverride = std::move(path);
}

QString PhosphorFocusHandoff::effectiveSocketPath() const
{
    const QString raw = m_socketOverride.has_value() ? *m_socketOverride : qEnvironmentVariable("PHOSPHOR_SOCKET");
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || !QDir::isAbsolutePath(trimmed)) {
        return {};
    }
    return trimmed;
}

QString PhosphorFocusHandoff::directionName(SplitTree::Neighbor direction)
{
    switch (direction) {
    case SplitTree::Neighbor::Left:
        return QStringLiteral("left");
    case SplitTree::Neighbor::Right:
        return QStringLiteral("right");
    case SplitTree::Neighbor::Up:
        return QStringLiteral("up");
    case SplitTree::Neighbor::Down:
        return QStringLiteral("down");
    }
    return {};
}

bool PhosphorFocusHandoff::handoff(SplitTree::Neighbor direction)
{
    const QString path = effectiveSocketPath();
    const QString dirName = directionName(direction);
    if (path.isEmpty() || dirName.isEmpty()) {
        return false;
    }

    if (m_client.state() != PhosphorIpc::IpcClient::State::Unconnected && m_client.serverPath() != path) {
        m_client.close();
    }

    if (m_client.state() == PhosphorIpc::IpcClient::State::Unconnected) {
        if (!QFileInfo::exists(path) || !m_client.connectToServer(path)
            || m_client.state() == PhosphorIpc::IpcClient::State::Unconnected) {
            qCDebug(lcPhosphorFocus) << "Phosphor focus handoff could not connect to" << path;
            return false;
        }
    }

    const QPointer<PhosphorFocusHandoff> self(this);
    const qint64 reqId = m_client.call(QStringLiteral("windows"), QStringLiteral("focusDirection"), QJsonArray{dirName},
                                       [self, direction](const PhosphorIpc::IpcReply& reply) {
                                           if (!self) {
                                               return;
                                           }
                                           if (reply.isError()) {
                                               qCDebug(lcPhosphorFocus)
                                                   << "Phosphor windows.focusDirection failed:" << reply.errorCode
                                                   << reply.errorMessage;
                                               Q_EMIT self->handoffCompleted(direction, false);
                                               return;
                                           }
                                           // {"changed": bool}, or only the bool from an older Phosphor.
                                           const QJsonValue changed = reply.result.isObject()
                                               ? reply.result.toObject().value(QLatin1String("changed"))
                                               : reply.result;
                                           Q_EMIT self->handoffCompleted(direction, changed.toBool(false));
                                       });
    return reqId != 0;
}

void PhosphorFocusHandoff::close()
{
    m_client.close();
}

bool PhosphorFocusHandoff::isConnected() const noexcept
{
    return m_client.state() == PhosphorIpc::IpcClient::State::Connected;
}

} // namespace Afterglow
