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

// 대기 전략별 처리량 측정. 설정마다 정해진 시간 동안 발행한다.
// 실행: bench_strategy [설정당 시간(ms)]

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#define getpid _getpid
#else
#include <sys/resource.h>
#include <unistd.h>
#endif
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "../../ring_buffer_on_shmem.hpp"

typedef std::chrono::steady_clock Clock;
static const int64_t STOP = -1; // 생산자가 끝났음을 알리는 데이터

static void Publish(SharedMemRingBuffer& ring, int producer_id, int64_t value)
{
    OneBufferData data;
    data.data = value;
    data.producer_id = producer_id;
    const int64_t index = ring.ClaimIndex(producer_id);
    ring.SetData(index, &data);
    ring.Commit(producer_id, index);
}

struct Usage
{
    double cpu_seconds;
    long   voluntary_switch, involuntary_switch; // Windows 는 제공하지 않으므로 0
};

static Usage GetUsage()
{
    Usage usage = { 0, 0, 0 };
#ifdef _WIN32
    FILETIME created, exited, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const unsigned long long ticks =
        ((static_cast<unsigned long long>(kernel.dwHighDateTime) << 32) | kernel.dwLowDateTime) +
        ((static_cast<unsigned long long>(user.dwHighDateTime) << 32) | user.dwLowDateTime);
    usage.cpu_seconds = ticks / 1e7; // 100ns 단위
#else
    struct rusage u;
    getrusage(RUSAGE_SELF, &u);
    usage.cpu_seconds = u.ru_utime.tv_sec + u.ru_stime.tv_sec + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
    usage.voluntary_switch   = u.ru_nvcsw;
    usage.involuntary_switch = u.ru_nivcsw;
#endif
    return usage;
}

static bool Run(const char* name, ENUM_WAIT_STRATEGY strategy, int producers, int consumers, int duration_ms)
{
    SharedMemRingBuffer ring(strategy);
    if(!ring.InitRingBuffer(4096, 0x45000000 | (getpid() & 0xffffff))) {
        std::fprintf(stderr, "InitRingBuffer failed : %s\n", ring.GetLastErrMsg());
        return false;
    }
    std::vector<int64_t> start_index(consumers);
    for(int id = 0; id < consumers; id++) {
        ring.RegisterConsumer(id, &start_index[id]);
    }
    std::atomic<int64_t> total(0);
    const Usage before = GetUsage();
    const Clock::time_point start = Clock::now();
    const Clock::time_point deadline = start + std::chrono::milliseconds(duration_ms);

    std::vector<std::thread> threads;
    for(int id = 0; id < consumers; id++) {
        threads.emplace_back([&, id] {
            int stopped = 0;
            for(int64_t i = start_index[id]; stopped < producers; ) {
                for(const int64_t end = ring.WaitFor(id, i); i <= end; i++) {
                    stopped += ring.GetData(i)->data == STOP;
                    ring.CommitRead(id, i);
                }
            }
        });
    }
    for(int id = 0; id < producers; id++) {
        threads.emplace_back([&, id] {
            int64_t count = 0;
            while(Clock::now() < deadline) {
                Publish(ring, id, count++);
            }
            Publish(ring, id, STOP);
            total += count;
        });
    }
    for(std::thread& t : threads) {
        t.join();
    }
    const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
    const Usage after = GetUsage();
    std::printf("%-8s %dP%dC : %10.0f msg/s, cpu %.1f cores, context switch %ld voluntary / %ld involuntary\n",
                name, producers, consumers, total.load() / seconds,
                (after.cpu_seconds - before.cpu_seconds) / seconds,
                after.voluntary_switch - before.voluntary_switch,
                after.involuntary_switch - before.involuntary_switch);
    std::fflush(stdout);
    return ring.TerminateRingBuffer();
}

int main(int argc, char* argv[])
{
    const int duration_ms = argc > 1 ? std::atoi(argv[1]) : 1000;
    std::printf("hardware threads : %u\n", std::thread::hardware_concurrency());
    const int configs[][2] = { {1, 1}, {1, 3}, {2, 4} }; // 생산자, 소비자 수
    bool ok = true;
    for(const auto& c : configs) {
        ok = Run("BLOCKING", BLOCKING_WAIT, c[0], c[1], duration_ms) && ok;
        ok = Run("YIELDING", YIELDING_WAIT, c[0], c[1], duration_ms) && ok;
        ok = Run("SLEEPING", SLEEPING_WAIT, c[0], c[1], duration_ms) && ok;
    }
    return ok ? 0 : 1;
}
