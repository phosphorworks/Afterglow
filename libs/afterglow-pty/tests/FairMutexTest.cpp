// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <AfterglowPty/FairMutex.h>

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace AfterglowPty {
struct FairMutexTestPeer
{
    /// The threads in lock() and the one that has the mutex.
    static std::uint32_t queued(const FairMutex& mutex)
    {
        return mutex.m_next.load() - mutex.m_now.load();
    }
    /// The next turns are @p turn and those after it. No thread may use it.
    static void setTurn(FairMutex& mutex, std::uint32_t turn)
    {
        mutex.m_next.store(turn);
        mutex.m_now.store(turn);
    }
};
} // namespace AfterglowPty

using AfterglowPty::FairMutex;
using AfterglowPty::FairMutexTestPeer;
using namespace std::chrono_literals;

namespace {

/// Uses the CPU for @p time, as the parse of output does.
void work(std::chrono::microseconds time)
{
    const auto end = std::chrono::steady_clock::now() + time;
    while (std::chrono::steady_clock::now() < end) { }
}

/// Threads that come one after the other get @p mutex in that order.
void expectOrder(FairMutex& mutex)
{
    std::vector<int> order; // guarded by mutex
    std::vector<std::thread> threads;
    mutex.lock();
    for (int i = 0; i < 6; ++i) {
        threads.emplace_back([&, i] {
            std::lock_guard lock(mutex);
            order.push_back(i);
        });
        while (FairMutexTestPeer::queued(mutex) != std::uint32_t(i) + 2)
            std::this_thread::yield();
    }
    mutex.unlock();
    for (std::thread& thread : threads)
        thread.join();
    EXPECT_EQ(order, (std::vector<int>{0, 1, 2, 3, 4, 5}));
}

} // namespace

TEST(FairMutex, TheThreadsGetItInTheOrderInWhichTheyAsked)
{
    FairMutex mutex;
    expectOrder(mutex);
}

TEST(FairMutex, TheOrderHoldsWhenTheCountOfTheTurnsWraps)
{
    FairMutex mutex;
    FairMutexTestPeer::setTurn(mutex, UINT32_MAX - 2);
    expectOrder(mutex);
    EXPECT_TRUE(mutex.try_lock());
    mutex.unlock();
}

// More threads than a pane has: a reader that feeds without a pause, a reader
// that lets the lock go while an image decodes, and three threads that ask
// again at once, such as the main loop and the window. The system can stop a
// thread while it does not wait for the lock, so the share of each thread says
// nothing. But when all of them are in lock(), each one gets one of the next
// turns. A fixed number of turns in all: the test ends also when one starves.
TEST(FairMutex, NoThreadStarvesWhenAllLockAgainAtOnce)
{
    constexpr std::size_t Threads = 5;
    constexpr std::size_t All = 5000;
    struct Turn
    {
        std::size_t thread;
        bool allWait; ///< each other thread waited when this turn began
    };
    FairMutex mutex;
    std::vector<Turn> turns; // guarded by mutex
    turns.reserve(All);
    const auto run = [&](std::size_t self, std::chrono::microseconds time, bool decodes) {
        std::unique_lock lock(mutex);
        while (turns.size() < All) {
            turns.push_back({self, FairMutexTestPeer::queued(mutex) == Threads});
            work(time);
            lock.unlock();
            if (decodes)
                work(50us);
            lock.lock();
        }
    };
    mutex.lock();
    std::vector<std::thread> threads;
    threads.emplace_back(run, 0, 100us, false);
    threads.emplace_back(run, 1, 50us, true);
    threads.emplace_back(run, 2, 20us, false);
    threads.emplace_back(run, 3, 5us, false);
    threads.emplace_back(run, 4, 0us, false);
    // The first turn begins when all of them wait.
    while (FairMutexTestPeer::queued(mutex) != Threads + 1)
        std::this_thread::yield();
    mutex.unlock();
    for (std::thread& thread : threads)
        thread.join();
    ASSERT_EQ(turns.size(), All);
    EXPECT_TRUE(turns.front().allWait);
    for (std::size_t first = 0; first + Threads <= All; ++first) {
        if (!turns[first].allWait)
            continue;
        std::array<int, Threads> got{};
        for (std::size_t i = first; i < first + Threads; ++i)
            ++got[turns[i].thread];
        ASSERT_EQ(got, (std::array<int, Threads>{1, 1, 1, 1, 1})) << "from turn " << first;
    }
}

TEST(FairMutex, AConditionVariableWaitsWithIt)
{
    FairMutex mutex;
    std::condition_variable_any changed;
    int value = 0; // guarded by mutex
    // One thread makes each odd value, and the other one each even value.
    const auto count = [&](int first) {
        for (int next = first; next <= 400; next += 2) {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] {
                return value == next - 1;
            });
            value = next;
            changed.notify_all();
        }
    };
    std::thread other(count, 1);
    count(2);
    other.join();
    EXPECT_EQ(value, 400);
}

TEST(FairMutex, TryLockTakesItOnlyWhenItIsFree)
{
    FairMutex mutex;
    ASSERT_TRUE(mutex.try_lock());
    std::thread([&] {
        EXPECT_FALSE(mutex.try_lock());
    }).join();
    // Not before a thread that waits.
    std::atomic<bool> looked{false};
    std::thread waits([&] {
        std::lock_guard lock(mutex);
        while (!looked.load())
            std::this_thread::yield();
    });
    while (FairMutexTestPeer::queued(mutex) != 2)
        std::this_thread::yield();
    mutex.unlock();
    const bool taken = mutex.try_lock();
    EXPECT_FALSE(taken);
    if (taken)
        mutex.unlock();
    looked.store(true);
    waits.join();
    EXPECT_TRUE(mutex.try_lock());
    mutex.unlock();
}
