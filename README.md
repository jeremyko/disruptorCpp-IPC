# disruptorCpp-IPC

## basic disruptor c++ implementation for IPC (Linux, Mac OS, Windows)
[https://jeremyko.github.io/2015/09/06/disruptor.html](https://jeremyko.github.io/2015/09/06/disruptor.html)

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
    # shared memory remains after the test, so a restarted consumer resumes from its last read index.
    # to start over, or if you have changed the buffer size : ipcrm -M 123456

A producer waits when the buffer is full until every registered consumer reads the data.
A consumer that is gone for good still holds the producer, until the shared memory is reset.

### regression test
    cd tests/regression
    make test

### build with CMake (Windows, Linux, Mac OS)
    cmake -S . -B build
    cmake --build build --config Release
    ctest --test-dir build -C Release --output-on-failure

On Windows :
- The shared memory disappears when the last process using it exits.
- It is shared only within the same login session.
- SLEEPING_WAIT can be slow because of the timer resolution. BLOCKING_WAIT is recommended.
- If you do not use CMake, compile with /utf-8.

### arbitrary length of data
There is one downside here. this is a method of pre-allocating data of a fixed length, putting it in the ring buffer, and using it. 
There is a slightly modified version in case the length of the saved data is variable. Please note the following.
[https://github.com/jeremyko/disruptorCpp-IPC-Arbitrary-Length-Data](https://github.com/jeremyko/disruptorCpp-IPC-Arbitrary-Length-Data)
