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

#ifndef DISRUPTORCPP_SHARED_NOTIFIER_HPP
#define DISRUPTORCPP_SHARED_NOTIFIER_HPP

// 프로세스 간 대기/깨우기 (BLOCKING_WAIT 전용)
//
// Linux : futex. 잠금이 없으므로 대기 중인 프로세스가 강제 종료되어도 다른
//         프로세스에 영향이 없다. (glibc 의 process-shared condvar 는 대기자가
//         죽으면 이후 broadcast 가 영원히 멈출 수 있다)
// Windows : 소비자별 named auto-reset event. 프로세스가 죽어도 잠긴 채로 남는 것이 없다.
// 그 외 : process-shared mutex + condition variable

#include <atomic>
#include <cstdint>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>

struct SharedNotifierState
{
    std::atomic<uint32_t> has_waiter;            // 하나라도 대기 중이면 1
    std::atomic<uint32_t> waiting[MAX_CONSUMER]; // 소비자별 대기 여부
};

///////////////////////////////////////////////////////////////////////////////
class SharedNotifier
{
    public:
        SharedNotifier(SharedNotifierState* state, int shm_key) : state_(state), shm_key_(shm_key) {
            for(std::atomic<HANDLE>& event : events_) {
                event.store(NULL);
            }
        }
        ~SharedNotifier() {
            for(std::atomic<HANDLE>& event : events_) {
                if(event.load() != NULL) {
                    CloseHandle(event.load());
                }
            }
        }
        SharedNotifier(const SharedNotifier&) = delete;
        SharedNotifier& operator=(const SharedNotifier&) = delete;

        static void InitState(SharedNotifierState* state) {
            state->has_waiter.store(0);
            for(std::atomic<uint32_t>& waiting : state->waiting) {
                waiting.store(0);
            }
        }

        // auto-reset event 는 대기 직전에 신호가 와도 남아 있으므로 놓치지 않는다.
        template<typename Predicate>
        void WaitOnce(int consumer_id, Predicate is_ready) {
            const HANDLE event = GetEvent(consumer_id);
            state_->waiting[consumer_id].store(1);
            state_->has_waiter.store(1);
            if(!is_ready()) {
                if(event != NULL) {
                    WaitForSingleObject(event, 1000);
                } else {
                    Sleep(1);
                }
            }
        }

        void NotifyAll() {
            if(state_->has_waiter.load() == 0 || state_->has_waiter.exchange(0) == 0) {
                return;
            }
            for(int id = 0; id < MAX_CONSUMER; id++) {
                if(state_->waiting[id].load() != 0 && state_->waiting[id].exchange(0) != 0) {
                    SetEvent(GetEvent(id));
                }
            }
        }

    private:
        // 이름이 같으면 어느 프로세스가 먼저 만들어도 같은 event 를 연다
        HANDLE GetEvent(int consumer_id) {
            HANDLE event = events_[consumer_id].load();
            if(event == NULL) {
                const std::string name = "Local\\disruptorCpp-IPC-" + std::to_string(shm_key_) +
                                         "-event-" + std::to_string(consumer_id);
                const HANDLE created = CreateEventA(NULL, FALSE, FALSE, name.c_str());
                if(events_[consumer_id].compare_exchange_strong(event, created)) {
                    return created;
                }
                CloseHandle(created); // 다른 스레드가 먼저 열었다
            }
            return event;
        }

        SharedNotifierState* state_;
        const int            shm_key_;
        std::atomic<HANDLE>  events_[MAX_CONSUMER];
};

#else // POSIX
#include <time.h>

#if defined(__linux__) && !defined(DISRUPTOR_USE_PTHREAD_NOTIFIER)
#define DISRUPTOR_USE_FUTEX
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <limits.h>
#else
#include <pthread.h>
#include <sys/time.h>
#endif

struct SharedNotifierState
{
    std::atomic<uint32_t> has_waiter; // 마지막 알림 이후 대기를 시작한 쪽이 있으면 1
    std::atomic<uint32_t> sequence;
#ifndef DISRUPTOR_USE_FUTEX
    pthread_cond_t  cond_var;
    pthread_mutex_t mtx_lock;
#endif
};

///////////////////////////////////////////////////////////////////////////////
class SharedNotifier
{
    public:
        SharedNotifier(SharedNotifierState* state, int /*shm_key*/) : state_(state) {}

        // 공유메모리를 만든 쪽에서 한번만 호출
        static void InitState(SharedNotifierState* state) {
            state->has_waiter.store(0);
            state->sequence.store(0);
#ifndef DISRUPTOR_USE_FUTEX
            pthread_mutexattr_t mutex_attr;
            pthread_mutexattr_init(&mutex_attr);
            pthread_mutexattr_setpshared(&mutex_attr, PTHREAD_PROCESS_SHARED);
            pthread_mutex_init(&state->mtx_lock, &mutex_attr);
            pthread_mutexattr_destroy(&mutex_attr);

            pthread_condattr_t cond_attr;
            pthread_condattr_init(&cond_attr);
            pthread_condattr_setpshared(&cond_attr, PTHREAD_PROCESS_SHARED);
            pthread_cond_init(&state->cond_var, &cond_attr);
            pthread_condattr_destroy(&cond_attr);
#endif
        }

        // is_ready() 가 참이면 바로, 아니면 깨워지거나 최대 1초 후 반환한다.
        // 이유 없이 반환할 수 있으므로 호출한 쪽에서 조건을 다시 확인해야 한다.
        //
        // 대기자   : has_waiter = 1 -> 조건 확인
        // 알리는 쪽: 조건 변경      -> has_waiter 확인
        // 순서이므로 (모두 seq_cst) 둘 중 하나는 반드시 상대를 보게 된다.
        template<typename Predicate>
        void WaitOnce(int /*consumer_id*/, Predicate is_ready) {
#ifdef DISRUPTOR_USE_FUTEX
            // sequence 를 has_waiter 보다 먼저 읽어야 한다. 반대로 하면 has_waiter 를 지운
            // 알림이 sequence 를 올린 다음의 값으로 잠들어 다음 알림을 놓칠 수 있다.
            const uint32_t sequence = state_->sequence.load();
            state_->has_waiter.store(1);
            if(!is_ready()) {
                struct timespec timeout = {1, 0};
                syscall(SYS_futex, reinterpret_cast<uint32_t*>(&state_->sequence),
                        FUTEX_WAIT, sequence, &timeout, NULL, 0);
            }
#else
            struct timeval now;
            gettimeofday(&now, NULL);
            struct timespec deadline;
            deadline.tv_sec  = now.tv_sec + 1;
            deadline.tv_nsec = now.tv_usec * 1000;
            pthread_mutex_lock(&state_->mtx_lock);
            state_->has_waiter.store(1);
            if(!is_ready()) { // 잠근 상태에서 확인해야 신호를 놓치지 않는다
                pthread_cond_timedwait(&state_->cond_var, &state_->mtx_lock, &deadline);
            }
            pthread_mutex_unlock(&state_->mtx_lock);
#endif
        }

        // 조건을 변경한 다음 호출한다. 대기자가 없거나 이미 깨운 경우 시스템 콜을 하지 않는다.
        void NotifyAll() {
            if(state_->has_waiter.load() == 0 || state_->has_waiter.exchange(0) == 0) {
                return;
            }
#ifdef DISRUPTOR_USE_FUTEX
            state_->sequence.fetch_add(1);
            syscall(SYS_futex, reinterpret_cast<uint32_t*>(&state_->sequence),
                    FUTEX_WAKE, INT_MAX, NULL, NULL, 0);
#else
            pthread_mutex_lock(&state_->mtx_lock);
            pthread_cond_broadcast(&state_->cond_var);
            pthread_mutex_unlock(&state_->mtx_lock);
#endif
        }

    private:
        SharedNotifierState* state_;
};

#endif // _WIN32

#endif //DISRUPTORCPP_SHARED_NOTIFIER_HPP
