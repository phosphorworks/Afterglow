// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <atomic>
#include <cstdint>

namespace AfterglowPty {

/// A mutex for the state that a PTY reader thread feeds and that other threads
/// read. std::mutex keeps no order. A reader locks it again at once for the
/// next bytes of a program that floods its pane. Another thread can then wait
/// for as long as the flood lasts.
///
/// Here the threads get the mutex in the order in which they called lock().
/// A thread that waits thus lets each other thread go first at most once,
/// also when they all lock again at once. try_lock() never goes before a
/// thread that waits. As with std::mutex, a thread that has it must not lock
/// it again.
class FairMutex
{
public:
    FairMutex() = default;
    FairMutex(const FairMutex&) = delete;
    FairMutex& operator=(const FairMutex&) = delete;

    void lock()
    {
        const std::uint32_t turn = m_next.fetch_add(1);
        for (std::uint32_t now = m_now.load(); now != turn; now = m_now.load())
            m_now.wait(now);
    }
    bool try_lock()
    {
        // Free when the next turn to give is the one that runs.
        std::uint32_t turn = m_now.load();
        return m_next.compare_exchange_strong(turn, turn + 1);
    }
    void unlock()
    {
        m_now.fetch_add(1);
        m_now.notify_all();
    }

private:
    friend struct FairMutexTestPeer;
    std::atomic<std::uint32_t> m_next{0}; ///< the turn of the next thread that calls lock()
    std::atomic<std::uint32_t> m_now{0}; ///< the turn that has the mutex, or gets it next
};

} // namespace AfterglowPty
