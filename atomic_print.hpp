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

#ifndef DISRUPTORCPP_ATOMIC_PRINT_HPP
#define DISRUPTORCPP_ATOMIC_PRINT_HPP

#include <iostream>
#include <mutex>
#include <string>

///////////////////////////////////////////////////////////////////////////////
class AtomicPrint
{
    public:
        AtomicPrint() {
            lock_mutex_.lock();
        }

        explicit AtomicPrint(const std::string& msg) {
            lock_mutex_.lock();
            std::cout << msg <<"\n";
        }

        ~AtomicPrint() {
            lock_mutex_.unlock();
        }

    private:
        static std::mutex lock_mutex_ ;
};

#endif //DISRUPTORCPP_ATOMIC_PRINT_HPP
