// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ChromeEngine.h"

#include "ChromeLayer.h"

#include <QTimer>
#include <QVersionNumber>
#include <QtGlobal>

#if QT_VERSION < QT_VERSION_CHECK(6, 12, 2)
#include <private/qv4engine_p.h>
#include <private/qv4mm_p.h>
#endif

#include <utility>

namespace Afterglow {

namespace {

/// The longest piece of a chrome scene that one event-loop turn makes: a
/// quarter of a 60 Hz frame, so a scene made in the background never holds
/// a frame back noticeably.
constexpr int IncubationSliceMs = 4;

#if QT_VERSION < QT_VERSION_CHECK(6, 12, 2)
/// Whether the garbage collector of the QML engines needs the workaround of
/// QTBUG-152364: the Qt that runs has the defect, and the user did not set
/// QV4_GC_TIMELIMIT, which each engine reads for itself.
bool needsOnePiece()
{
    if (QVersionNumber::fromString(QString::fromLatin1(qVersion())) >= QVersionNumber(6, 12, 2))
        return false;
    bool userValue = false;
    qEnvironmentVariableIntValue("QV4_GC_TIMELIMIT", &userValue);
    return !userValue;
}
#endif

} // namespace

void collectInOnePiece([[maybe_unused]] QQmlEngine& engine)
{
#if QT_VERSION < QT_VERSION_CHECK(6, 12, 2)
    // What QV4_GC_TIMELIMIT=0 gives: the collector works in one piece, not
    // in steps. Set on the engine, not in the environment, so that no
    // program that afterglow starts gets it, and no other thread sees the
    // environment change.
    if (needsOnePiece())
        engine.handle()->memoryManager->gcStateMachine->timeLimit = {};
#endif
}

ChromeIncubation::ChromeIncubation(QQmlEngine& engine)
{
    m_timer.setInterval(0);
    QObject::connect(&m_timer, &QTimer::timeout, &m_timer, [this] {
        incubateFor(IncubationSliceMs);
    });
    engine.setIncubationController(this);
}

void ChromeIncubation::incubatingObjectCountChanged(int count)
{
    if (count > 0)
        m_timer.start();
    else
        m_timer.stop();
}

ChromeEngine::ChromeEngine()
    : m_incubation(m_engine)
    , m_component(&m_engine)
{
    collectInOnePiece(m_engine);
    m_component.loadUrl(ChromeLayer::sceneUrl(), QQmlComponent::Asynchronous);
}

ChromeEngines::ChromeEngines()
    : m_next(std::make_unique<ChromeEngine>())
{
}

std::unique_ptr<ChromeEngine> ChromeEngines::take()
{
    if (!m_next)
        return std::make_unique<ChromeEngine>();
    QTimer::singleShot(0, &m_context, [this] {
        if (!m_next)
            m_next = std::make_unique<ChromeEngine>();
    });
    return std::move(m_next);
}

} // namespace Afterglow
