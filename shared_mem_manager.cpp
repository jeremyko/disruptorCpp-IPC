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

//20150721 kojh create

#include "shared_mem_manager.hpp"
#include "common_def.hpp"

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

///////////////////////////////////////////////////////////////////////////////
SharedMemoryManager::SharedMemoryManager() : mapping_(NULL), size_(0), sh_mem_start_addr_(NULL)
{
}

///////////////////////////////////////////////////////////////////////////////
SharedMemoryManager::~SharedMemoryManager()
{
    if(mapping_ != NULL) {
        CloseHandle(mapping_);
    }
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemoryManager::Fail(const char* what)
{
    err_msg_ = std::string(what) + " error: " + std::to_string(GetLastError());
    DEBUG_ELOG(err_msg_);
    return false;
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemoryManager::CreateShMem(shm_key_t key, size_t size, bool* first_created)
{
    *first_created = false;
    if(mapping_ != NULL) {
        CloseHandle(mapping_);
    }
    size_ = size;
    const unsigned long long size64 = size;
    const std::string name = "Local\\disruptorCpp-IPC-" + std::to_string(key);
    mapping_ = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                                  static_cast<DWORD>(size64 >> 32), static_cast<DWORD>(size64), name.c_str());
    if(mapping_ == NULL) {
        return Fail("CreateFileMapping");
    }
    *first_created = (GetLastError() != ERROR_ALREADY_EXISTS);
    return true;
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemoryManager::AttachShMem()
{
    // 기존 공유메모리가 요청한 크기보다 작으면 여기서 실패한다
    sh_mem_start_addr_ = MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, size_);
    return sh_mem_start_addr_ != NULL || Fail("MapViewOfFile");
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemoryManager::DetachShMem()
{
    if(sh_mem_start_addr_ == NULL) {
        err_msg_ = "shared memory is not attached";
        return false;
    }
    if(!UnmapViewOfFile(sh_mem_start_addr_)) {
        return Fail("UnmapViewOfFile");
    }
    sh_mem_start_addr_ = NULL;
    return true;
}

///////////////////////////////////////////////////////////////////////////////
// Windows 는 강제 삭제가 없다. 다른 프로세스가 열고 있으면 계속 남아 있다.
bool SharedMemoryManager::RemoveShMem()
{
    if(sh_mem_start_addr_ != NULL) {
        err_msg_ = "shared memory is still attached";
        return false;
    }
    if(mapping_ == NULL || !CloseHandle(mapping_)) {
        return Fail("CloseHandle");
    }
    mapping_ = NULL;
    return true;
}

#else // POSIX

#include <errno.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>

///////////////////////////////////////////////////////////////////////////////
SharedMemoryManager::SharedMemoryManager() : sh_mem_id_(-1), sh_mem_start_addr_(NULL)
{
}

///////////////////////////////////////////////////////////////////////////////
SharedMemoryManager::~SharedMemoryManager()
{
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemoryManager::Fail(const char* what)
{
    err_msg_ = std::string(what) + " error: " + strerror(errno);
    DEBUG_ELOG(err_msg_);
    return false;
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemoryManager::CreateShMem(shm_key_t key, size_t size, bool* first_created)
{
    *first_created = false;
    sh_mem_id_ = shmget(key, size, IPC_CREAT | IPC_EXCL | 0666);
    if(sh_mem_id_ >= 0) {
        *first_created = true;
        return true;
    }
    if(errno == EEXIST) {
        sh_mem_id_ = shmget(key, size, 0666);
        if(sh_mem_id_ >= 0) {
            return true;
        }
        if(errno == EINVAL) {
            return Fail("shmget (existing shared memory is smaller than requested)");
        }
    }
    return Fail("shmget");
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemoryManager::AttachShMem()
{
    void* addr = shmat(sh_mem_id_, NULL, 0);
    if(addr == reinterpret_cast<void*>(-1)) {
        return Fail("shmat");
    }
    sh_mem_start_addr_ = addr;
    return true;
}

///////////////////////////////////////////////////////////////////////////////
bool SharedMemoryManager::DetachShMem()
{
    if(sh_mem_start_addr_ == NULL) {
        err_msg_ = "shared memory is not attached";
        return false;
    }
    if(shmdt(sh_mem_start_addr_) == -1) {
        return Fail("shmdt");
    }
    sh_mem_start_addr_ = NULL;
    return true;
}

///////////////////////////////////////////////////////////////////////////////
// 다른 프로세스가 연결되어 있으면 OS 가 마지막 연결이 끊어질 때 실제로 삭제한다.
bool SharedMemoryManager::RemoveShMem()
{
    if(sh_mem_start_addr_ != NULL) {
        err_msg_ = "shared memory is still attached";
        return false;
    }
    if(shmctl(sh_mem_id_, IPC_RMID, NULL) == -1) {
        return Fail("shmctl(IPC_RMID)");
    }
    sh_mem_id_ = -1;
    return true;
}

#endif // _WIN32
