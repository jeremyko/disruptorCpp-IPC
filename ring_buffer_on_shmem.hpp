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

#ifndef DISRUPTORCPP_RING_BUFFER_ON_SHM_HPP
#define DISRUPTORCPP_RING_BUFFER_ON_SHM_HPP

#include <inttypes.h>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "common_def.hpp"
#include "ring_buffer.hpp"
#include "shared_mem_manager.hpp"
#include "wait_strategy.hpp"

///////////////////////////////////////////////////////////////////////////////
class SharedMemRingBuffer
{
    public:
        explicit SharedMemRingBuffer(ENUM_WAIT_STRATEGY wait_strategy);
        // 공유메모리에서 분리만 한다. 삭제는 TerminateRingBuffer.
        ~SharedMemRingBuffer();

        SharedMemRingBuffer(const SharedMemRingBuffer&) = delete;
        SharedMemRingBuffer& operator=(const SharedMemRingBuffer&) = delete;

        // size : 2 이상의 2의 거듭제곱. 같은 shm_key 를 쓰는 모든 프로세스가 같아야 한다.
        // 실패하면 false. 원인은 GetLastErrMsg() 로 확인한다.
        bool     InitRingBuffer(int size=DEFAULT_RING_BUFFER_SIZE, shm_key_t shm_key=DEFAULT_SHM_KEY);
        // 모든 상태를 초기화한다. 다른 생산자/소비자가 사용 중이 아닐 때만 호출해야 한다.
        void     ResetRingBufferState();
        // 공유메모리를 분리하고 삭제한다.
        bool     TerminateRingBuffer();
        const char* GetLastErrMsg() const { return err_msg_.c_str(); }

        bool     SetData( int64_t index, OneBufferData* data);
        OneBufferData*  GetData(int64_t index);

        // id : 0 ~ MAX_CONSUMER-1. 연속된 번호가 아니어도 된다.
        // index_for_customer : 이 소비자가 처음 읽어야 할 인덱스.
        //   이미 등록된 id 면 마지막으로 CommitRead 한 다음 위치부터 이어서 읽는다.
        bool     RegisterConsumer (int id, int64_t* index_for_customer);
        int64_t  GetTranslatedIndex( int64_t sequence);
        void     SignalAll();

        //producer
        int64_t  ClaimIndex(int caller_id);
        bool     Commit(int user_id, int64_t index);

        //consumer
        int64_t  WaitFor(int user_id, int64_t index);
        // 호출한 다음에는 index 이하의 GetData 포인터를 사용하면 안된다 (덮어써질 수 있음)
        bool     CommitRead(int user_id, int64_t index);

    private:
        int64_t  GetMinIndexOfConsumers() const;
        bool     WaitUntilInitialized();
        bool     Fail(const std::string& msg);
        void     Detach();

    private:
        RingBuffer<OneBufferData>               ring_buffer_;
        std::unique_ptr<WaitStrategyInterface>  wait_strategy_;
        SharedMemoryManager                     shared_mem_mgr_;
        ENUM_WAIT_STRATEGY                      wait_strategy_type_;
        RingBufferStatusOnSharedMem*            status_; // on shared memory
        std::string                             err_msg_;
};

#endif //DISRUPTORCPP_RING_BUFFER_ON_SHM_HPP
