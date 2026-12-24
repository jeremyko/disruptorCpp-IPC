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

#ifndef DISRUPTORCPP_SHMANAGER_HPP
#define DISRUPTORCPP_SHMANAGER_HPP
//20150721 kojh create

#include <cstddef>
#include <string>

typedef int shm_key_t;

////////////////////////////////////////////////////////////////////////////////
class SharedMemoryManager
{
    public:
        SharedMemoryManager();
        ~SharedMemoryManager();
        SharedMemoryManager(const SharedMemoryManager&) = delete;
        SharedMemoryManager& operator=(const SharedMemoryManager&) = delete;

        // 이미 있으면 기존 공유메모리를 연다 (*first_created = false)
        bool CreateShMem(shm_key_t key, size_t size, bool* first_created);
        bool AttachShMem();
        bool DetachShMem();
        bool RemoveShMem();
        void* GetShMemStartAddr() const { return sh_mem_start_addr_ ; }
        const char* GetLastErrMsg() const { return err_msg_.c_str(); }

    private:
        bool Fail(const char* what);

#ifdef _WIN32
        void*   mapping_ ; // HANDLE. 마지막 핸들이 닫히면 OS 가 공유메모리를 삭제한다
        size_t  size_ ;
#else
        int     sh_mem_id_   ;
#endif
        void*   sh_mem_start_addr_ ; // 연결되지 않은 상태면 NULL
        std::string err_msg_ ;
};

#endif
