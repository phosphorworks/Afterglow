// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QQmlComponent>
#include <QQmlEngine>
#include <QObject>
#include <QQmlIncubationController>
#include <QTimer>

#include <memory>

namespace Afterglow {

/// Has the garbage collector of @p engine work in one piece where Qt needs
/// it (QTBUG-152364), as for each QML engine of Afterglow.
void collectInOnePiece(QQmlEngine& engine);

/// Drives the asynchronous incubators of one engine from the event loop, one
/// slice for each turn while any are pending. Without a controller the
/// engine makes every incubated scene synchronously.
class ChromeIncubation : public QQmlIncubationController
{
public:
    explicit ChromeIncubation(QQmlEngine& engine);

protected:
    void incubatingObjectCountChanged(int count) override;

private:
    QTimer m_timer;
};

/// The QML engine of one window's chrome, and the chrome type, which loads
/// into it on the QML loader thread from the moment the engine is made.
///
/// Each window has an engine of its own because the tokens of Phosphor.Design
/// (Theme, Metrics) are singletons, one for each engine: a window whose chrome
/// takes the colors of its own terminal theme needs a Theme of its own.
class ChromeEngine
{
public:
    ChromeEngine();
    ChromeEngine(const ChromeEngine&) = delete;
    ChromeEngine& operator=(const ChromeEngine&) = delete;

    QQmlComponent& component()
    {
        return m_component;
    }

private:
    QQmlEngine m_engine;
    // After the engine, so that they go before it: the controller detaches
    // itself from it, and the component loads into it.
    ChromeIncubation m_incubation;
    QQmlComponent m_component;
};

/// The engine that the next window takes, already loading, so that a new
/// window does not wait for the load of its chrome type.
class ChromeEngines
{
public:
    /// Starts the first engine. Make it after the Qt Quick Controls style is
    /// chosen: the engine loads the style with the chrome type.
    ChromeEngines();

    /// The engine that loads in the background, for a new window. The next
    /// one is made when the event loop turns, not on the way to the frame of
    /// this window. A second window in the same turn gets a new engine.
    std::unique_ptr<ChromeEngine> take();

private:
    std::unique_ptr<ChromeEngine> m_next;
    QObject m_context; ///< ends a refill that is still queued when these go
};

} // namespace Afterglow
