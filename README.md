# disruptorCpp-IPC

[![test](https://github.com/jeremyko/disruptorCpp-IPC/actions/workflows/test.yml/badge.svg?branch=master)](https://github.com/jeremyko/disruptorCpp-IPC/actions/workflows/test.yml)

## basic disruptor c++ implementation for IPC (Linux, Mac OS, Windows)
[https://jeremyko.github.io/2015/09/06/disruptor.html](https://jeremyko.github.io/2015/09/06/disruptor.html)

Requires a C++11 compiler. There are no other dependencies.

### usage
Add `ring_buffer_on_shmem.cpp` and `shared_mem_manager.cpp` to your build, and include `ring_buffer_on_shmem.hpp`.

consumer :
```cpp
#include "ring_buffer_on_shmem.hpp"

int main()
{
    SharedMemRingBuffer ring(BLOCKING_WAIT);
    int64_t index = 0;
    // buffer size, shared memory key
    if(!ring.InitRingBuffer(4096, 123458) || !ring.RegisterConsumer(0, &index)) {
        std::cerr << ring.GetLastErrMsg() << std::endl;
        return 1;
    }
    while(true) {
        const int64_t last = ring.WaitFor(0, index); // may return more than one item
        for(; index <= last; index++) {
            std::cout << ring.GetData(index)->data << std::endl;
            ring.CommitRead(0, index); // do not use the GetData pointer after this
        }
    }
}
```

producer :
```cpp
#include "ring_buffer_on_shmem.hpp"

int main()
{
    SharedMemRingBuffer ring(BLOCKING_WAIT);
    if(!ring.InitRingBuffer(4096, 123458)) {
        std::cerr << ring.GetLastErrMsg() << std::endl;
        return 1;
    }
    for(int i = 1; i <= 10; i++) {
        OneBufferData data;
        data.producer_id = 0;
        data.data = i;
        const int64_t index = ring.ClaimIndex(0);
        ring.SetData(index, &data);
        ring.Commit(0, index);
    }
}
```

If a consumer must receive all data, start it before the producer. Otherwise, you can start it at any time : a consumer id that registers for the first time starts from the most recently committed data, and does not receive anything older.
If a consumer restarts with the same id, it continues after the last data it committed with `CommitRead`.
If no consumer has registered yet, the producer stops when the buffer is full, and waits until the first consumer registers.

To send your own data, change `OneBufferData` in `common_def.hpp`.
Use only plain fixed-size members. Pointers and types like `std::string` do not work across processes.
After changing it, rebuild every program and remove the old shared memory.

### rules
- The buffer size must be a power of 2 (>= 2), and the same in every process that uses the same key.
- Use the same wait strategy in every process. A BLOCKING_WAIT consumer is woken up only by a BLOCKING_WAIT producer.
- Every consumer needs its own id, from 0 to 199 (`MAX_CONSUMER` - 1). Each consumer receives all data.
- Always call `Commit` after `ClaimIndex`. If a producer dies between the two, the others wait until the shared memory is reset.

### wait strategy
How a consumer waits for new data :

| strategy | when there is no data | choose it when |
|---|---|---|
| BLOCKING_WAIT | sleeps until a producer wakes it up | default choice, low CPU usage while idle |
| YIELDING_WAIT | keeps checking, uses a full core | low latency matters and there are spare cores |
| SLEEPING_WAIT | checks again after very short sleeps | the producer should never spend time on wake-ups |

### inter thread test 

    cd tests/inter_thread 
    make
    ./inter_thread_test 

 

### inter process test 
    cd tests/inter_process 
    make -f make-producer.mk 
    make -f make-consumer.mk
    # run 2 consumer, then 1 producer
    ./consumer 0
    ./consumer 1
    ./producer

On Linux and Mac OS, the shared memory remains after the programs exit, so a restarted consumer resumes from its last read index.
To start over, or if you have changed the buffer size, stop all the programs and remove the shared memory :

    ipcrm -M <shared memory key>

The key is the second argument you pass to `InitRingBuffer`. For example, if you call `InitRingBuffer(4096, 123458)`, run `ipcrm -M 123458`.
If you do not pass a key, `DEFAULT_SHM_KEY` (123456) in `common_def.hpp` is used. This test does not pass one, so run `ipcrm -M 123456`.

A producer waits when the buffer is full until every registered consumer reads the data.
A consumer that is gone for good still holds the producer, until the shared memory is reset.

### regression test
    cd tests/regression
    make test

### benchmark
Compares the wait strategies. The argument is the time per case in milliseconds.

    cd tests/benchmark
    make
    ./bench_strategy 1000

### build with CMake (Windows, Linux, Mac OS)
    cmake -S . -B build
    cmake --build build --config Release
    ctest --test-dir build -C Release --output-on-failure

To run the inter process test on Windows, use three terminals :

    build\Release\consumer 0
    build\Release\consumer 1
    build\Release\producer

On Windows :
- The shared memory disappears when the last process using it exits.
- It is shared only within the same login session.
- SLEEPING_WAIT can be slow because of the timer resolution. BLOCKING_WAIT is recommended.
- If you do not use CMake, compile with /utf-8.

### arbitrary length of data
There is one downside here. this is a method of pre-allocating data of a fixed length, putting it in the ring buffer, and using it. 
There is a slightly modified version in case the length of the saved data is variable. Please note the following.
[https://github.com/jeremyko/disruptorCpp-IPC-Arbitrary-Length-Data](https://github.com/jeremyko/disruptorCpp-IPC-Arbitrary-Length-Data)
