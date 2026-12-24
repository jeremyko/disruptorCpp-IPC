/****************************************************************************
 Copyright (c) 2015, ko jung hyun
 
 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:
 
 The above copyright notice and this permission notice shall be included in
 all copies or substantial portions of the Software.
 
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 THE SOFTWARE.
 ****************************************************************************/

// 수정된 버그가 다시 생기지 않는지 확인하는 테스트.
// 실행: regression_test [테스트 이름]   (실패가 있으면 1 반환)

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <thread>
#include <vector>

#include "../../ring_buffer_on_shmem.hpp"

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#define getpid _getpid
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#define CHECK(cond) do { if(!(cond)) { \
    std::cerr << "  " << __FILE__ << ":" << __LINE__ << " failed: " #cond "\n"; return false; } } while(0)

typedef std::chrono::steady_clock Clock;
static const ENUM_WAIT_STRATEGY ALL_STRATEGIES[] = { BLOCKING_WAIT, YIELDING_WAIT, SLEEPING_WAIT };

// 동시에 실행되는 다른 테스트와 겹치지 않도록 프로세스마다 다른 key 를 사용
static shm_key_t g_key = 0;

static void RemoveShm()
{
    SharedMemoryManager mgr;
    bool created = false;
    if(mgr.CreateShMem(g_key, 1, &created)) {
        mgr.RemoveShMem();
    }
}

static void Publish(SharedMemRingBuffer& ring, int64_t value, size_t producer_id = 0)
{
    OneBufferData data;
    data.data = value;
    data.producer_id = producer_id;
    const int64_t index = ring.ClaimIndex(static_cast<int>(producer_id));
    ring.SetData(index, &data);
    ring.Commit(static_cast<int>(producer_id), index);
}

// first ~ last 까지 읽으면서 data == index 인지 확인
static bool ConsumeSequence(SharedMemRingBuffer& ring, int id, int64_t first, int64_t last)
{
    bool ok = true;
    for(int64_t i = first; i <= last; ) {
        for(const int64_t end = std::min(ring.WaitFor(id, i), last); i <= end; i++) {
            ok = ok && ring.GetData(i)->data == i;
            ring.CommitRead(id, i);
        }
    }
    return ok;
}

static void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

///////////////////////////////////////////////////////////////////////////////
// 자식 프로세스에서 실행되는 역할. 성공하면 0
static int RunChild(const std::string& role, int id, int64_t arg)
{
    SharedMemRingBuffer ring(BLOCKING_WAIT);
    if(role == "start") { // arg : 동시에 시작할 시각
        while(Clock::now().time_since_epoch().count() < arg) {}
        int64_t index = -1;
        return ring.InitRingBuffer(64, g_key) && ring.RegisterConsumer(id, &index) && index == 0 ? 0 : 1;
    }
    if(!ring.InitRingBuffer(1024, g_key)) {
        return 1;
    }
    if(role == "consume") { // arg : 읽을 개수
        return ConsumeSequence(ring, id, 0, arg - 1) ? 0 : 1;
    }
    for(int64_t i = 0; i < arg; i++) { // "produce"
        Publish(ring, i);
        SleepMs(2);
    }
    return 0;
}

#ifdef _WIN32
typedef HANDLE Child;

static Child StartChild(const char* role, int id, int64_t arg)
{
    char path[MAX_PATH];
    GetModuleFileNameA(NULL, path, MAX_PATH);
    std::string command = "\"" + std::string(path) + "\" --child " + role + " " + std::to_string(id) +
                          " " + std::to_string(arg) + " " + std::to_string(g_key);
    STARTUPINFOA startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info = {};
    if(!CreateProcessA(NULL, &command[0], NULL, NULL, FALSE, 0, NULL, NULL, &startup, &info)) {
        return NULL;
    }
    CloseHandle(info.hThread);
    return info.hProcess;
}

static void KillChild(Child child)
{
    TerminateProcess(child, 9);
    WaitForSingleObject(child, INFINITE);
    CloseHandle(child);
}

static bool WaitChild(Child child, int timeout_ms)
{
    if(WaitForSingleObject(child, timeout_ms) != WAIT_OBJECT_0) {
        KillChild(child);
        return false;
    }
    DWORD code = 1;
    GetExitCodeProcess(child, &code);
    CloseHandle(child);
    return code == 0;
}
#else
typedef pid_t Child;

static Child StartChild(const char* role, int id, int64_t arg)
{
    const pid_t pid = fork();
    if(pid == 0) {
        _exit(RunChild(role, id, arg));
    }
    return pid;
}

static void KillChild(Child child)
{
    kill(child, SIGKILL);
    waitpid(child, NULL, 0);
}

static bool WaitChild(Child child, int timeout_ms)
{
    for(int i = 0; i < timeout_ms / 5; i++) {
        int status = 0;
        if(waitpid(child, &status, WNOHANG) == child) {
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        }
        SleepMs(5);
    }
    KillChild(child);
    return false;
}
#endif

///////////////////////////////////////////////////////////////////////////////
static bool TestInvalidArguments()
{
    SharedMemRingBuffer ring(YIELDING_WAIT);
    int64_t index = -1;
    CHECK(!ring.RegisterConsumer(0, &index)); // 초기화 전
    CHECK(!ring.InitRingBuffer(0, g_key));
    CHECK(!ring.InitRingBuffer(1, g_key));
    CHECK(!ring.InitRingBuffer(100, g_key));
    CHECK(ring.InitRingBuffer(8, g_key));
    CHECK(!ring.RegisterConsumer(-1, &index));
    CHECK(!ring.RegisterConsumer(MAX_CONSUMER, &index));
    CHECK(!ring.CommitRead(MAX_CONSUMER, 0));
    for(int i = 0; i < MAX_CONSUMER; i++) {
        CHECK(ring.RegisterConsumer(i, &index) && index == 0);
    }
    return true;
}

static bool TestSizeMismatch()
{
    SharedMemRingBuffer ring(YIELDING_WAIT), smaller(YIELDING_WAIT), bigger(YIELDING_WAIT), same(YIELDING_WAIT);
    CHECK(ring.InitRingBuffer(1024, g_key));
    CHECK(!smaller.InitRingBuffer(256, g_key));
    CHECK(std::strlen(smaller.GetLastErrMsg()) > 0);
    CHECK(!bigger.InitRingBuffer(1 << 20, g_key));
    CHECK(same.InitRingBuffer(1024, g_key));
    return true;
}

static bool TestReinit()
{
    SharedMemRingBuffer ring(BLOCKING_WAIT);
    int64_t index = -1;
    CHECK(ring.InitRingBuffer(8, g_key));
    CHECK(ring.InitRingBuffer(8, g_key));
    CHECK(ring.TerminateRingBuffer());
    CHECK(!ring.TerminateRingBuffer());
    CHECK(ring.InitRingBuffer(16, g_key));
    CHECK(ring.RegisterConsumer(0, &index) && index == 0);
    return true;
}

// 등록만 하고 재시작, 읽고 재시작, 전달 중 새로 추가된 경우의 시작 위치
static bool TestStartIndex()
{
    SharedMemRingBuffer ring(YIELDING_WAIT);
    int64_t index = -1;
    CHECK(ring.InitRingBuffer(8, g_key));
    CHECK(ring.RegisterConsumer(0, &index) && index == 0);
    CHECK(ring.RegisterConsumer(0, &index) && index == 0);
    for(int i = 0; i < 5; i++) {
        Publish(ring, i);
    }
    CHECK(ConsumeSequence(ring, 0, 0, 2));
    CHECK(ring.RegisterConsumer(0, &index) && index == 3);
    CHECK(ring.RegisterConsumer(1, &index) && index == 4); // 마지막 commit 위치부터
    CHECK(ring.RegisterConsumer(1, &index) && index == 4);
    return true;
}

// 소비자 id 가 0 부터 연속이 아니어도 동작해야 한다. 버퍼 최소 크기도 함께 확인.
static bool TestSparseConsumerIds()
{
    for(int size = 2; size <= 8; size *= 2) {
        RemoveShm();
        SharedMemRingBuffer ring(YIELDING_WAIT);
        CHECK(ring.InitRingBuffer(size, g_key));
        const int ids[] = { 3, MAX_CONSUMER - 1 };
        std::atomic<int> ok_count(0);
        std::vector<std::thread> threads;
        for(int id : ids) {
            int64_t index = -1;
            CHECK(ring.RegisterConsumer(id, &index) && index == 0);
            threads.emplace_back([&ring, &ok_count, id] { ok_count += ConsumeSequence(ring, id, 0, 999); });
        }
        for(int i = 0; i < 1000; i++) {
            Publish(ring, i);
        }
        for(std::thread& t : threads) {
            t.join();
        }
        CHECK(ok_count == 2);
    }
    return true;
}

// 읽지 않은 데이터를 덮어쓰지 않고, 버퍼 크기만큼은 소비자 없이도 쓸 수 있어야 한다.
static bool TestProducerWaitsWhenFull()
{
    SharedMemRingBuffer ring(BLOCKING_WAIT);
    int64_t index = -1;
    CHECK(ring.InitRingBuffer(4, g_key));
    CHECK(ring.RegisterConsumer(0, &index));
    std::atomic<int> published(0);
    std::thread producer([&] { for(int i = 0; i < 6; i++) { Publish(ring, i); published++; } });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const int when_full = published;
    ring.CommitRead(0, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const int after_one_read = published;
    ring.CommitRead(0, 5);
    producer.join();
    CHECK(when_full == 4);
    CHECK(after_one_read == 5);
    return true;
}

// 여러 생산자/소비자. 생산자별 순서와 누락/중복을 확인한다.
static bool TestMultiProducerConsumer()
{
    const int PRODUCERS = 3, CONSUMERS = 3;
    const int64_t COUNT = 30000;
    for(ENUM_WAIT_STRATEGY strategy : ALL_STRATEGIES) {
        RemoveShm();
        SharedMemRingBuffer ring(strategy);
        CHECK(ring.InitRingBuffer(64, g_key));
        std::atomic<int> ok_count(0);
        std::vector<std::thread> threads;
        for(int id = 0; id < CONSUMERS; id++) {
            int64_t index = -1;
            CHECK(ring.RegisterConsumer(id, &index));
            threads.emplace_back([&, id] {
                std::vector<int64_t> expected(PRODUCERS, 0);
                bool ok = true;
                for(int64_t i = 0; i < PRODUCERS * COUNT; ) {
                    for(const int64_t end = ring.WaitFor(id, i); i <= end; i++) {
                        const OneBufferData data = *ring.GetData(i);
                        ok = ok && data.producer_id < size_t(PRODUCERS) && data.data == expected[data.producer_id]++;
                        ring.CommitRead(id, i);
                    }
                }
                ok_count += ok;
            });
        }
        for(int id = 0; id < PRODUCERS; id++) {
            threads.emplace_back([&, id] { for(int64_t i = 0; i < COUNT; i++) Publish(ring, i, id); });
        }
        for(std::thread& t : threads) {
            t.join();
        }
        CHECK(ok_count == CONSUMERS);
    }
    return true;
}

// 전달 중에 소비자가 계속 추가되어도 덮어써진 데이터를 읽으면 안된다.
static bool TestLateJoin()
{
    const int64_t COUNT = 200000;
    SharedMemRingBuffer ring(YIELDING_WAIT);
    CHECK(ring.InitRingBuffer(2, g_key));
    int64_t index = -1;
    CHECK(ring.RegisterConsumer(0, &index));
    std::atomic<int> errors(0);
    std::thread producer([&] { for(int64_t i = 0; i < COUNT; i++) Publish(ring, i); });
    std::vector<std::thread> consumers;
    consumers.emplace_back([&] { errors += !ConsumeSequence(ring, 0, 0, COUNT - 1); });
    for(int id = 1; id < MAX_CONSUMER; id++) {
        int64_t start = -1;
        ring.RegisterConsumer(id, &start);
        // 몇 개 읽은 다음 끝까지 읽은 것으로 처리해서 생산자를 막지 않는다
        const int64_t last = std::min<int64_t>(start + 3, COUNT - 1);
        errors += !ConsumeSequence(ring, id, start, last);
        ring.CommitRead(id, COUNT);
    }
    producer.join();
    consumers[0].join();
    CHECK(errors == 0);
    return true;
}

// 신호를 놓치면 timeout(1초) 까지 멈춘다.
static bool TestBlockingLatency()
{
    const int COUNT = 200000;
    SharedMemRingBuffer ring(BLOCKING_WAIT);
    CHECK(ring.InitRingBuffer(64, g_key));
    int64_t index = -1;
    CHECK(ring.RegisterConsumer(0, &index));
    std::atomic<int64_t> seen(-1);
    std::thread consumer([&] {
        for(int64_t i = 0; i < COUNT; i++) {
            ring.WaitFor(0, i);
            ring.CommitRead(0, i);
            seen = i;
        }
    });
    double max_ms = 0;
    for(int i = 0; i < COUNT; i++) {
        const Clock::time_point start = Clock::now();
        Publish(ring, i);
        while(seen < i) {}
        max_ms = std::max(max_ms, std::chrono::duration<double, std::milli>(Clock::now() - start).count());
    }
    consumer.join();
    std::cout << "  max latency " << max_ms << " ms\n";
    CHECK(max_ms < 900);
    return true;
}

// 여러 프로세스가 동시에 시작해도 초기화 전 상태를 보면 안된다.
static bool TestSimultaneousStart()
{
#ifdef _WIN32
    const int ROUNDS = 100, LEAD_MS = 60; // 프로세스 생성이 느리다
#else
    const int ROUNDS = 200, LEAD_MS = 2;
#endif
    int failed = 0;
    for(int round = 0; round < ROUNDS; round++) {
        RemoveShm();
        const int64_t start = (Clock::now() + std::chrono::milliseconds(LEAD_MS)).time_since_epoch().count();
        std::vector<Child> children;
        for(int id = 0; id < 4; id++) {
            children.push_back(StartChild("start", id, start));
        }
        for(Child child : children) {
            failed += !WaitChild(child, 5000);
        }
    }
    CHECK(failed == 0);
    return true;
}

// 대기 중인 소비자 프로세스가 강제 종료되어도 생산자와 다른 소비자는 계속 동작해야 한다.
static bool TestKilledWaiter()
{
    const int COUNT = 50;
    for(int round = 0; round < 3; round++) {
        RemoveShm();
        SharedMemRingBuffer ring(BLOCKING_WAIT);
        CHECK(ring.InitRingBuffer(1024, g_key));
        Child consumers[2];
        for(int id = 0; id < 2; id++) {
            int64_t index = -1;
            CHECK(ring.RegisterConsumer(id, &index));
            consumers[id] = StartChild("consume", id, COUNT);
        }
        SleepMs(200);
        KillChild(consumers[1]);
        const Child producer = StartChild("produce", 0, COUNT);
        const bool producer_ok = WaitChild(producer, 5000);
        const bool consumer_ok = WaitChild(consumers[0], 5000);
        CHECK(producer_ok);
        CHECK(consumer_ok);
    }
    return true;
}

///////////////////////////////////////////////////////////////////////////////
int main(int argc, char* argv[])
{
    const struct { const char* name; bool (*run)(); } tests[] = {
        { "InvalidArguments",      TestInvalidArguments },
        { "SizeMismatch",          TestSizeMismatch },
        { "Reinit",                TestReinit },
        { "StartIndex",            TestStartIndex },
        { "SparseConsumerIds",     TestSparseConsumerIds },
        { "ProducerWaitsWhenFull", TestProducerWaitsWhenFull },
        { "MultiProducerConsumer", TestMultiProducerConsumer },
        { "LateJoin",              TestLateJoin },
        { "BlockingLatency",       TestBlockingLatency },
        { "SimultaneousStart",     TestSimultaneousStart },
        { "KilledWaiter",          TestKilledWaiter },
    };
    if(argc == 6 && std::strcmp(argv[1], "--child") == 0) {
        g_key = std::atoi(argv[5]);
        return RunChild(argv[2], std::atoi(argv[3]), std::atoll(argv[4]));
    }
    g_key = 0x44000000 | (getpid() & 0xffffff);
    int run = 0, failed = 0;
    for(const auto& test : tests) {
        if(argc > 1 && std::strcmp(argv[1], test.name) != 0) {
            continue;
        }
        RemoveShm();
        std::cout << "[RUN ] " << test.name << std::endl;
#ifndef _WIN32
        alarm(60); // 멈추면 SIGALRM 으로 종료
#endif
        const bool ok = test.run();
        std::cout << (ok ? "[ OK ] " : "[FAIL] ") << test.name << std::endl;
        run++;
        failed += !ok;
    }
    RemoveShm();
    std::cout << run - failed << "/" << run << " passed\n";
    return run > 0 && failed == 0 ? 0 : 1;
}
