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

#include "ring_buffer_on_shmem.hpp"
#include "atomic_print.hpp"

#include <algorithm>
#include <chrono>
#include <thread>

std::mutex AtomicPrint::lock_mutex_ ;

namespace
{
// 생산자 대기용. spins --> yield --> sleep
// 코어보다 스레드가 많으면 yield 만으로는 기다리는 상대가 실행되지 못해
// 매우 느려질 수 있으므로, 오래 기다리면 잠들어서 CPU 를 넘겨준다.
// Windows 는 짧은 sleep 도 1~16ms 걸려 오히려 훨씬 느리므로 yield 만 사용한다.
class ProducerBackoff
{
    public:
        ProducerBackoff() : count_(0) {}

        void Pause() {
            if(count_ < SPIN_COUNT) {
                count_++;
            } else if(count_ < SPIN_COUNT + YIELD_COUNT) {
                count_++;
                std::this_thread::yield();
            } else {
#ifdef _WIN32
                std::this_thread::yield();
#else
                std::this_thread::sleep_for(std::chrono::microseconds(1));
#endif
            }
        }

    private:
        enum { SPIN_COUNT = 100, YIELD_COUNT = 100 };
        int count_;
};
}

///////////////////////////////////////////////////////////////////////////////
SharedMemRingBuffer::SharedMemRingBuffer(ENUM_WAIT_STRATEGY wait_strategy)
    : wait_strategy_type_(wait_strategy), status_(NULL)
{
}

///////////////////////////////////////////////////////////////////////////////
SharedMemRingBuffer::~SharedMemRingBuffer()
{
    Detach();
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemRingBuffer::Fail(const std::string& msg)
{
    err_msg_ = msg;
    DEBUG_ELOG(err_msg_);
    return false;
}

///////////////////////////////////////////////////////////////////////////////
void SharedMemRingBuffer::Detach()
{
    wait_strategy_.reset();
    ring_buffer_.Detach();
    status_ = NULL;
    if(shared_mem_mgr_.GetShMemStartAddr() != NULL) {
        shared_mem_mgr_.DetachShMem();
    }
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemRingBuffer::TerminateRingBuffer()
{
    if(status_ == NULL) {
        return Fail("not initialized");
    }
    Detach();
    if(! shared_mem_mgr_.RemoveShMem()) {
        return Fail(shared_mem_mgr_.GetLastErrMsg());
    }
    return true;
}

///////////////////////////////////////////////////////////////////////////////
void SharedMemRingBuffer::ResetRingBufferState()
{
    if(status_ == NULL ) {
        DEBUG_LOG("call InitRingBuffer first !");
        return;
    }
    status_->layout_state.store(0);
    status_->cursor.store(-1);
    status_->next.store(-1);
    status_->cached_min_index.store(INT64_MIN);
    status_->consumer_slot_limit.store(0);
    for(int i = 0; i < MAX_CONSUMER; i++) {
        status_->consumers[i].last_read.store(CONSUMER_UNREGISTERED);
    }
    SharedNotifier::InitState(&status_->notifier);
    status_->layout_state.store(SHM_LAYOUT_READY); // 반드시 마지막
}

///////////////////////////////////////////////////////////////////////////////
// 공유메모리를 만든 프로세스가 초기화를 끝낼 때까지 기다린다.
bool SharedMemRingBuffer::WaitUntilInitialized()
{
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while(status_->layout_state.load() != SHM_LAYOUT_READY) {
        if(std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemRingBuffer::InitRingBuffer(int size, shm_key_t shm_key)
{
    if(size < 2 || !RingBuffer<OneBufferData>::IsValidCapacity(size)) {
        return Fail("invalid buffer size " + std::to_string(size) + " : power of 2 (>= 2) required");
    }
    Detach(); // 다시 호출된 경우 이전 연결 정리

    //shared memory consists of : RingBufferStatusOnSharedMem + actual data
    const size_t total_mem_size = sizeof(RingBufferStatusOnSharedMem) + sizeof(OneBufferData) * size;
    bool first_created = false;
    if(! shared_mem_mgr_.CreateShMem(shm_key, total_mem_size, &first_created) ||
       ! shared_mem_mgr_.AttachShMem()) {
        return Fail(shared_mem_mgr_.GetLastErrMsg());
    }
    status_ = static_cast<RingBufferStatusOnSharedMem*>(shared_mem_mgr_.GetShMemStartAddr());

    if(first_created) {
        status_->buffer_size    = size;
        status_->total_mem_size = total_mem_size;
        ResetRingBufferState();
    } else if(!WaitUntilInitialized()) {
        Detach();
        return Fail("shared memory is not initialized or has an incompatible layout. "
                    "remove it and retry : key " + std::to_string(shm_key));
    } else if(status_->buffer_size != static_cast<uint64_t>(size)) {
        const std::string existing = std::to_string(status_->buffer_size);
        Detach();
        return Fail("buffer size mismatch : existing " + existing +
                    ", requested " + std::to_string(size));
    }

    ring_buffer_.Attach(reinterpret_cast<OneBufferData*>(status_ + 1), size);

    switch(wait_strategy_type_) {
        case BLOCKING_WAIT: wait_strategy_.reset(new BlockingWaitStrategy(status_, shm_key)); break;
        case YIELDING_WAIT: wait_strategy_.reset(new YieldingWaitStrategy(status_)); break;
        case SLEEPING_WAIT: wait_strategy_.reset(new SleepingWaitStrategy(status_)); break;
        default:
            Detach();
            return Fail("invalid wait strategy");
    }
    return true;
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemRingBuffer::RegisterConsumer (int id, int64_t* index_for_customer)
{
    if(status_ == NULL) {
        return Fail("not initialized");
    }
    if(id < 0 || id >= MAX_CONSUMER) {
        return Fail("invalid consumer id " + std::to_string(id));
    }
    std::atomic<int64_t>& last_read = status_->consumers[id].last_read;

    // 생산자가 새 슬롯을 검사하도록 범위를 먼저 넓힌다.
    int32_t limit = status_->consumer_slot_limit.load();
    while(limit <= id && !status_->consumer_slot_limit.compare_exchange_weak(limit, id + 1)) {
    }

    int64_t registered = CONSUMER_UNREGISTERED;
    const int64_t before = std::max(status_->cursor.load() - 1, NOTHING_READ);
    if(!last_read.compare_exchange_strong(registered, before)) {
        //기존 최종 업데이트 했던 인덱스 + 1 돌려준다. consumer가 호출할 인덱스 이므로 ..
        *index_for_customer = registered + 1;
        return true;
    }

    // 처음 등록. 데이터 전달 중이면 마지막으로 commit 된 데이터부터 읽는다.
    // 슬롯이 보이기 전에 생산자가 진행했을 수 있으므로 cursor 를 다시 읽어야 한다.
    const int64_t cursor = status_->cursor.load();
    int64_t start = std::max<int64_t>(cursor, 0);
    if(cursor >= 0 && status_->next.load() >= cursor + static_cast<int64_t>(ring_buffer_.GetCapacity())) {
        start = cursor + 1; // cursor 위치는 이미 다음 바퀴의 생산자가 덮어쓰는 중일 수 있다
    }
    last_read.store(start - 1);
    *index_for_customer = start;
    DEBUG_LOG("USAGE_CONSUMER ID : " << id<< " / index : "<< *index_for_customer);
    return true;
}

///////////////////////////////////////////////////////////////////////////////
OneBufferData*  SharedMemRingBuffer::GetData(int64_t index)
{
    return &ring_buffer_[index];
}

///////////////////////////////////////////////////////////////////////////////
int64_t SharedMemRingBuffer::GetTranslatedIndex( int64_t sequence)
{
    return ring_buffer_.GetTranslatedIndex(sequence);
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemRingBuffer::SetData( int64_t index, OneBufferData* data)
{
    ring_buffer_[index] = *data;
    return true;
}

///////////////////////////////////////////////////////////////////////////////
// 소비자가 없으면 NOTHING_READ : 버퍼가 차면 첫 소비자가 등록될 때까지 생산자가 대기한다.
int64_t SharedMemRingBuffer::GetMinIndexOfConsumers() const
{
    int64_t min_index = INT64_MAX;
    const int32_t limit = status_->consumer_slot_limit.load();
    for(int32_t i = 0; i < limit; i++) {
        const int64_t index = status_->consumers[i].last_read.load();
        if(index != CONSUMER_UNREGISTERED) {
            min_index = std::min(min_index, index);
        }
    }
    return min_index == INT64_MAX ? NOTHING_READ : min_index;
}

///////////////////////////////////////////////////////////////////////////////
int64_t SharedMemRingBuffer::ClaimIndex(int /*caller_id*/)
{
    const int64_t claimed = status_->next.fetch_add(1) + 1;
    //다음 쓰기 위치 - 링버퍼 크기 = 링버퍼 한번 순회 이전위치.
    //모든 소비자가 이 위치를 읽은 다음에만 덮어쓸 수 있다.
    const int64_t wrap_point = claimed - static_cast<int64_t>(ring_buffer_.GetCapacity());

    //소비자 인덱스는 증가만 하므로, 이전에 확인한 최소값으로 충분하면 다시 검사하지 않는다.
    //'<=' 가 아닌 '<' : 캐시 이후 등록된 소비자는 캐시된 값과 같은 위치부터 읽을 수 있다.
    if(wrap_point < status_->cached_min_index.load()) {
        return claimed;
    }
    ProducerBackoff backoff;
    while(true) {
        const int64_t min_index = GetMinIndexOfConsumers();
        if(wrap_point <= min_index) {
            status_->cached_min_index.store(min_index);
            return claimed;
        }
        backoff.Pause();
    }
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemRingBuffer::Commit(int /*user_id*/, int64_t index)
{
    //cursor 가 index 바로 앞인 경우만 성공한다.
    ProducerBackoff backoff;
    while(status_->cursor.load() != index - 1) {
        backoff.Pause();
    }
    status_->cursor.store(index);
    wait_strategy_->SignalAllWhenBlocking(); //blocking wait strategy only.
    return true;
}

///////////////////////////////////////////////////////////////////////////////
void SharedMemRingBuffer::SignalAll()
{
    wait_strategy_->SignalAllWhenBlocking(); //blocking wait strategy only.
}

///////////////////////////////////////////////////////////////////////////////
int64_t SharedMemRingBuffer::WaitFor(int user_id, int64_t index)
{
    return wait_strategy_->Wait(user_id, index);
}

///////////////////////////////////////////////////////////////////////////////
bool  SharedMemRingBuffer::CommitRead(int user_id, int64_t index)
{
    if(user_id < 0 || user_id >= MAX_CONSUMER) {
        return Fail("invalid consumer id " + std::to_string(user_id));
    }
    status_->consumers[user_id].last_read.store(index);
    return true;
}
