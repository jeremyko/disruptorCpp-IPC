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

#ifndef DISRUPTORCPP_RING_BUFFER_HPP
#define DISRUPTORCPP_RING_BUFFER_HPP

#include <cstddef>
#include <cstdint>

////////////////////////////////////////////////////////////////////////////////
// 이미 할당된 메모리(공유메모리)를 링버퍼로 접근하기 위한 뷰. 메모리를 소유하지 않는다.
template<typename T>
class RingBuffer
{
    public:
        RingBuffer() : start_(NULL), capacity_(0) {}

        // 2의 거듭제곱만 가능 (인덱스를 & 연산으로 변환하기 위해)
        static bool IsValidCapacity(size_t capacity) {
            return capacity != 0 && (capacity & (capacity - 1)) == 0;
        }

        bool Attach(T* start, size_t capacity) {
            if(start == NULL || !IsValidCapacity(capacity)) {
                return false;
            }
            start_    = start;
            capacity_ = capacity;
            return true;
        }

        void Detach() {
            start_    = NULL;
            capacity_ = 0;
        }

        size_t GetCapacity() const { return capacity_; }

        int64_t GetTranslatedIndex(int64_t sequence) const {
            return sequence & (static_cast<int64_t>(capacity_) - 1);
        }

        T& operator[](int64_t sequence) const {
            return start_[GetTranslatedIndex(sequence)];
        }

    private:
        T*      start_;
        size_t  capacity_;
};

#endif //DISRUPTORCPP_RING_BUFFER_HPP
