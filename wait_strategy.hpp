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

#ifndef WAIT_STRATEGY_INTERFACE_HPP
#define WAIT_STRATEGY_INTERFACE_HPP
//20150721 kojh create

#include <chrono>
#include <thread>
#include "common_def.hpp"
#include "shared_notifier.hpp"

enum ENUM_WAIT_STRATEGY
{
    BLOCKING_WAIT,
    YIELDING_WAIT,
    SLEEPING_WAIT
};

///////////////////////////////////////////////////////////////////////////////
class WaitStrategyInterface
{
    public:
        explicit WaitStrategyInterface(RingBufferStatusOnSharedMem* status) : status_(status) {}
        virtual ~WaitStrategyInterface() {}
        // index 가 commit 될 때까지 대기하고, 현재 cursor 를 반환한다.
        virtual int64_t Wait(int consumer_id, int64_t index) = 0;
        virtual void SignalAllWhenBlocking() {} //blocking strategy only
    protected:
        RingBufferStatusOnSharedMem* status_;
};

///////////////////////////////////////////////////////////////////////////////
class YieldingWaitStrategy : public WaitStrategyInterface
{
    public:
        using WaitStrategyInterface::WaitStrategyInterface;

        int64_t Wait(int /*consumer_id*/, int64_t index) override {
            //spins --> yield
            int spin_count = 100;
            int64_t cursor;
            while((cursor = status_->cursor.load()) < index) {
                if(spin_count > 0) {
                    spin_count--;
                } else {
                    std::this_thread::yield();
                }
            }
            return cursor;
        }
};

///////////////////////////////////////////////////////////////////////////////
class SleepingWaitStrategy : public WaitStrategyInterface
{
    public:
        using WaitStrategyInterface::WaitStrategyInterface;

        int64_t Wait(int /*consumer_id*/, int64_t index) override {
            //spins --> yield --> sleep
            int counter = 200;
            int64_t cursor;
            while((cursor = status_->cursor.load()) < index) {
                if(counter > 100) {
                    counter--;
                } else if(counter > 0) {
                    counter--;
                    std::this_thread::yield();
                } else {
                    std::this_thread::sleep_for(std::chrono::nanoseconds(1));
                }
            }
            return cursor;
        }
};

class BlockingWaitStrategy : public WaitStrategyInterface
{
    public:
        BlockingWaitStrategy(RingBufferStatusOnSharedMem* status, int shm_key)
            : WaitStrategyInterface(status), notifier_(&status->notifier, shm_key) {}

        int64_t Wait(int consumer_id, int64_t index) override {
            //spins --> yield --> block
            //데이터가 계속 들어오는 동안 메시지마다 잠들고 깨우는 비용을 피한다.
            int counter = 200;
            int64_t cursor;
            while((cursor = status_->cursor.load()) < index) {
                if(counter > 100) {
                    counter--;
                } else if(counter > 0) {
                    counter--;
                    std::this_thread::yield();
                } else {
                    notifier_.WaitOnce(consumer_id, [&] { return status_->cursor.load() >= index; });
                }
            }
            return cursor;
        }

        void SignalAllWhenBlocking() override { //생산자가 Commit 시 호출됨.
            notifier_.NotifyAll();
        }

    private:
        SharedNotifier notifier_;
};

#endif //WAIT_STRATEGY_INTERFACE_HPP
