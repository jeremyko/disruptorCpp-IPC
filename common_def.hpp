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

#ifndef COMMON_DEF_HPP
#define COMMON_DEF_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iostream>

#define CACHE_LINE_SIZE 64
#define MAX_CONSUMER    200
#include "shared_notifier.hpp"

#define DEFAULT_RING_BUFFER_SIZE  1024
#define DEFAULT_SHM_KEY 123456

///////////////////////////////////////////////////////////////////////////////
//color printf
#define COLOR_RED  "\x1B[31m"
#define COLOR_GREEN "\x1B[32m"
#define COLOR_BLUE "\x1B[34m"
#define COLOR_RESET "\x1B[0m"
#define  LOG_WHERE "("<<__FILE__<<"-"<<__func__<<"-"<<__LINE__<<") "
#define  WHERE_DEF __FILE__,__func__,__LINE__

#ifdef DEBUG_PRINTF
#define  DEBUG_LOG(x)  std::cout<<LOG_WHERE << x << "\n"
#define  DEBUG_RED_LOG(x) std::cout<<LOG_WHERE << COLOR_RED<< x << COLOR_RESET << "\n"
#define  DEBUG_GREEN_LOG(x) std::cout<<LOG_WHERE << COLOR_GREEN<< x << COLOR_RESET << "\n"
#define  DEBUG_ELOG(x) std::cerr<<LOG_WHERE << COLOR_RED<< x << COLOR_RESET << "\n"
#else
#define  DEBUG_LOG(x)
#define  DEBUG_ELOG(x)
#define  DEBUG_RED_LOG(x)
#define  DEBUG_GREEN_LOG(x)
#endif
#define  PRINT_ELOG(x) std::cerr<<LOG_WHERE << COLOR_RED<< x << COLOR_RESET << "\n"

///////////////////////////////////////////////////////////////////////////////
struct OneBufferData
{
    int64_t data;
    size_t  producer_id;
};
const size_t LEN_ONE_BUFFER_DATA = sizeof(OneBufferData);

///////////////////////////////////////////////////////////////////////////////
// 공유메모리 레이아웃. 구조를 바꾸면 SHM_LAYOUT_READY 값도 바꿔야
// 이전 버전이 만든 공유메모리에 잘못 붙는 것을 막을 수 있다.
const uint64_t SHM_LAYOUT_READY      = 0x4449535255505432ULL; // "DISRUPT2"
const int64_t  CONSUMER_UNREGISTERED = INT64_MIN;
const int64_t  NOTHING_READ          = -1;

struct ConsumerSlot
{
    // 마지막으로 읽은 인덱스. 소비자끼리 false sharing 이 없도록 캐시라인을 분리한다.
    alignas(CACHE_LINE_SIZE) std::atomic<int64_t> last_read;
};

struct RingBufferStatusOnSharedMem
{
    std::atomic<uint64_t> layout_state; // 초기화가 끝나면 SHM_LAYOUT_READY
    uint64_t buffer_size;
    uint64_t total_mem_size;
    std::atomic<int32_t> consumer_slot_limit; // 등록된 가장 큰 consumer id + 1

    alignas(CACHE_LINE_SIZE) std::atomic<int64_t> cursor; // 마지막으로 commit 된 인덱스
    alignas(CACHE_LINE_SIZE) std::atomic<int64_t> next;   // 마지막으로 claim 된 인덱스
    std::atomic<int64_t> cached_min_index; // 생산자용. 최근에 확인한 소비자 최소 인덱스
    ConsumerSlot consumers[MAX_CONSUMER];
    alignas(CACHE_LINE_SIZE) SharedNotifierState notifier; // BLOCKING_WAIT 전용
};

#if ATOMIC_LLONG_LOCK_FREE != 2 || ATOMIC_INT_LOCK_FREE != 2
#error "lock-free atomics are required on shared memory"
#endif

#endif //COMMON_DEF_HPP
