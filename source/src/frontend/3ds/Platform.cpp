/*
    Copyright 2026 Melon3DS Team

    This file is part of Melon3DS.
*/

#include <3ds.h>
#include "../../Platform.h"
#include "../../NDS.h"
#include "../../SPI_Firmware.h"
#include <cstdio>
#include <cstdarg>
#include <string>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <vector>
#include <memory>

namespace melonDS
{

namespace Platform
{

// Global paths for backup saves
std::string CurrentSavePath = "sdmc:/Melon3DS/save/test.sav";
std::string CurrentGBASavePath = "sdmc:/Melon3DS/save/test_gba.sav";

struct FileHandle
{
    FILE* f;
};

struct Thread
{
    ::Thread ct_thread;
    std::function<void()> func;
};

struct Semaphore
{
    std::mutex mtx;
    std::condition_variable cv;
    int count = 0;
};

struct Mutex
{
    std::mutex mtx;
};

struct DynamicLibrary
{
    void* handle;
};

struct AACDecoder
{
    void* dummy;
};

void SignalStop(StopReason reason, void* userdata)
{
    printf("Emulator request stop. Reason: %d\n", static_cast<int>(reason));
}

std::string GetLocalFilePath(const std::string& filename)
{
    if (filename.rfind("sdmc:/", 0) == 0)
    {
        return filename;
    }
    return "sdmc:/Melon3DS/" + filename;
}

FileHandle* OpenFile(const std::string& path, FileMode mode)
{
    std::string modeString;
    if (mode & FileMode::Write)
    {
        modeString = (mode & FileMode::Read) ? "w+b" : "wb";
    }
    else
    {
        modeString = "rb";
    }

    FILE* f = fopen(path.c_str(), modeString.c_str());
    if (f)
    {
        return new FileHandle{f};
    }
    return nullptr;
}

FileHandle* OpenLocalFile(const std::string& path, FileMode mode)
{
    return OpenFile(GetLocalFilePath(path), mode);
}

bool FileExists(const std::string& name)
{
    FILE* f = fopen(name.c_str(), "rb");
    if (f)
    {
        fclose(f);
        return true;
    }
    return false;
}

bool LocalFileExists(const std::string& name)
{
    return FileExists(GetLocalFilePath(name));
}

bool CheckFileWritable(const std::string& filepath)
{
    FILE* f = fopen(filepath.c_str(), "ab");
    if (f)
    {
        fclose(f);
        return true;
    }
    return false;
}

bool CheckLocalFileWritable(const std::string& filepath)
{
    return CheckFileWritable(GetLocalFilePath(filepath));
}

bool CloseFile(FileHandle* file)
{
    if (!file) return false;
    int res = fclose(file->f);
    delete file;
    return res == 0;
}

bool IsEndOfFile(FileHandle* file)
{
    if (!file) return true;
    return feof(file->f) != 0;
}

bool FileReadLine(char* str, int count, FileHandle* file)
{
    if (!file) return false;
    return fgets(str, count, file->f) != nullptr;
}

u64 FilePosition(FileHandle* file)
{
    if (!file) return 0;
    return ftell(file->f);
}

bool FileSeek(FileHandle* file, s64 offset, FileSeekOrigin origin)
{
    if (!file) return false;
    int originVal = SEEK_SET;
    if (origin == FileSeekOrigin::Current) originVal = SEEK_CUR;
    else if (origin == FileSeekOrigin::End) originVal = SEEK_END;

    return fseek(file->f, offset, originVal) == 0;
}

void FileRewind(FileHandle* file)
{
    if (!file) return;
    rewind(file->f);
}

u64 FileRead(void* data, u64 size, u64 count, FileHandle* file)
{
    if (!file) return 0;
    return fread(data, size, count, file->f);
}

bool FileFlush(FileHandle* file)
{
    if (!file) return false;
    return fflush(file->f) == 0;
}

u64 FileWrite(const void* data, u64 size, u64 count, FileHandle* file)
{
    if (!file) return 0;
    return fwrite(data, size, count, file->f);
}

u64 FileWriteFormatted(FileHandle* file, const char* fmt, ...)
{
    if (!file) return 0;
    va_list args;
    va_start(args, fmt);
    int res = vfprintf(file->f, fmt, args);
    va_end(args);
    return res >= 0 ? res : 0;
}

u64 FileLength(FileHandle* file)
{
    if (!file) return 0;
    long current = ftell(file->f);
    fseek(file->f, 0, SEEK_END);
    long length = ftell(file->f);
    fseek(file->f, current, SEEK_SET);
    return length >= 0 ? length : 0;
}

void Log(LogLevel level, const char* fmt, ...)
{
    if (!fmt) return;

#ifndef MELON3DS_ENABLE_DEBUG_LOG
    if (level == LogLevel::Debug) return;
#endif
    
    const char* prefix = "[INFO] ";
    if (level == LogLevel::Debug) prefix = "[DEBUG] ";
    else if (level == LogLevel::Warn) prefix = "[WARN] ";
    else if (level == LogLevel::Error) prefix = "[ERROR] ";

    va_list args;
    va_start(args, fmt);
    
    // Print to console (will be redirected to file on 3DS)
    printf("%s", prefix);
    vprintf(fmt, args);
    printf("\n");
    va_end(args);
}

static void ThreadEntry(void* arg)
{
    Thread* thread = static_cast<Thread*>(arg);
    thread->func();
}

Thread* Thread_Create(std::function<void()> func)
{
    Thread* thread = new Thread;
    thread->func = func;
    
    bool isNew3DS = false;
    APT_CheckNew3DS(&isNew3DS);
    int core_id = isNew3DS ? 2 : 0;
    
    thread->ct_thread = threadCreate(ThreadEntry, thread, 128 * 1024, 0x31, core_id, false);
    return thread;
}

void Thread_Free(Thread* thread)
{
    if (!thread) return;
    threadJoin(thread->ct_thread, U64_MAX);
    threadFree(thread->ct_thread);
    delete thread;
}

void Thread_Wait(Thread* thread)
{
    if (!thread) return;
    threadJoin(thread->ct_thread, U64_MAX);
}

Semaphore* Semaphore_Create()
{
    return new Semaphore;
}

void Semaphore_Free(Semaphore* sema)
{
    delete sema;
}

void Semaphore_Reset(Semaphore* sema)
{
    if (!sema) return;
    std::lock_guard<std::mutex> lock(sema->mtx);
    sema->count = 0;
}

void Semaphore_Wait(Semaphore* sema)
{
    if (!sema) return;
    std::unique_lock<std::mutex> lock(sema->mtx);
    sema->cv.wait(lock, [sema]() { return sema->count > 0; });
    sema->count--;
}

bool Semaphore_TryWait(Semaphore* sema, int timeout_ms)
{
    if (!sema) return false;
    std::unique_lock<std::mutex> lock(sema->mtx);
    if (timeout_ms == 0)
    {
        if (sema->count > 0)
        {
            sema->count--;
            return true;
        }
        return false;
    }
    
    bool signaled = sema->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [sema]() { return sema->count > 0; });
    if (signaled)
    {
        sema->count--;
        return true;
    }
    return false;
}

void Semaphore_Post(Semaphore* sema, int count)
{
    if (!sema) return;
    std::lock_guard<std::mutex> lock(sema->mtx);
    sema->count += count;
    if (count == 1)
    {
        sema->cv.notify_one();
    }
    else
    {
        sema->cv.notify_all();
    }
}

Mutex* Mutex_Create()
{
    return reinterpret_cast<Mutex*>(new std::mutex());
}

void Mutex_Free(Mutex* mutex)
{
    delete reinterpret_cast<std::mutex*>(mutex);
}

void Mutex_Lock(Mutex* mutex)
{
    if (!mutex) return;
    reinterpret_cast<std::mutex*>(mutex)->lock();
}

void Mutex_Unlock(Mutex* mutex)
{
    if (!mutex) return;
    reinterpret_cast<std::mutex*>(mutex)->unlock();
}

bool Mutex_TryLock(Mutex* mutex)
{
    if (!mutex) return false;
    return reinterpret_cast<std::mutex*>(mutex)->try_lock();
}

void Sleep(u64 usecs)
{
    std::this_thread::sleep_for(std::chrono::microseconds(usecs));
}

u64 GetMSCount()
{
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
}

u64 GetUSCount()
{
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
}

void WriteNDSSave(const u8* savedata, u32 savelen, u32 writeoffset, u32 writelen, void* userdata)
{
#ifdef MELON3DS_PROFILE
    std::unique_ptr<melonDS::NDS::ProfileScope> profileScope;
    if (melonDS::NDS::Current)
        profileScope = std::make_unique<melonDS::NDS::ProfileScope>(*melonDS::NDS::Current, melonDS::NDSProfileBucket::SaveIO);
#endif

    FILE* f = fopen(CurrentSavePath.c_str(), "r+b");
    bool writeWholeFile = false;
    if (!f)
    {
        f = fopen(CurrentSavePath.c_str(), "wb");
        writeWholeFile = true;
    }

    if (f)
    {
        if (writelen == 0 || writeoffset >= savelen || writelen > savelen - writeoffset)
        {
            writeoffset = 0;
            writelen = savelen;
        }

        if (writeWholeFile)
        {
            writeoffset = 0;
            writelen = savelen;
        }

        fseek(f, writeoffset, SEEK_SET);
        fwrite(savedata + writeoffset, 1, writelen, f);
        fclose(f);
    }
}

void WriteGBASave(const u8* savedata, u32 savelen, u32 writeoffset, u32 writelen, void* userdata)
{
#ifdef MELON3DS_PROFILE
    std::unique_ptr<melonDS::NDS::ProfileScope> profileScope;
    if (melonDS::NDS::Current)
        profileScope = std::make_unique<melonDS::NDS::ProfileScope>(*melonDS::NDS::Current, melonDS::NDSProfileBucket::SaveIO);
#endif

    FILE* f = fopen(CurrentGBASavePath.c_str(), "r+b");
    bool writeWholeFile = false;
    if (!f)
    {
        f = fopen(CurrentGBASavePath.c_str(), "wb");
        writeWholeFile = true;
    }

    if (f)
    {
        if (writelen == 0 || writeoffset >= savelen || writelen > savelen - writeoffset)
        {
            writeoffset = 0;
            writelen = savelen;
        }

        if (writeWholeFile)
        {
            writeoffset = 0;
            writelen = savelen;
        }

        fseek(f, writeoffset, SEEK_SET);
        fwrite(savedata + writeoffset, 1, writelen, f);
        fclose(f);
    }
}

void WriteFirmware(const Firmware& firmware, u32 writeoffset, u32 writelen, void* userdata)
{
#ifdef MELON3DS_PROFILE
    std::unique_ptr<melonDS::NDS::ProfileScope> profileScope;
    if (melonDS::NDS::Current)
        profileScope = std::make_unique<melonDS::NDS::ProfileScope>(*melonDS::NDS::Current, melonDS::NDSProfileBucket::SaveIO);
#endif

    FILE* f = fopen("sdmc:/Melon3DS/firmware.bin", "r+b");
    if (!f) f = fopen("sdmc:/Melon3DS/firmware.bin", "wb");
    if (f)
    {
        fseek(f, writeoffset, SEEK_SET);
        fwrite(firmware.Buffer() + writeoffset, 1, writelen, f);
        fclose(f);
    }
}

void WriteDateTime(int year, int month, int day, int hour, int minute, int second, void* userdata)
{
    // Stub
}

void MP_Begin(void* userdata) {}
void MP_End(void* userdata) {}
int MP_SendPacket(u8* data, int len, u64 timestamp, void* userdata) { return 0; }
int MP_RecvPacket(u8* data, u64* timestamp, void* userdata) { return 0; }
int MP_SendCmd(u8* data, int len, u64 timestamp, void* userdata) { return 0; }
int MP_SendReply(u8* data, int len, u64 timestamp, u16 aid, void* userdata) { return 0; }
int MP_SendAck(u8* data, int len, u64 timestamp, void* userdata) { return 0; }
int MP_RecvHostPacket(u8* data, u64* timestamp, void* userdata) { return 0; }
u16 MP_RecvReplies(u8* data, u64 timestamp, u16 aidmask, void* userdata) { return 0; }

int Net_SendPacket(u8* data, int len, void* userdata) { return 0; }
int Net_RecvPacket(u8* data, void* userdata) { return 0; }

void Camera_Start(int num, void* userdata) {}
void Camera_Stop(int num, void* userdata) {}
void Camera_CaptureFrame(int num, u32* frame, int width, int height, bool yuv, void* userdata) {}

void Mic_Start(void* userdata) {}
void Mic_Stop(void* userdata) {}
int Mic_ReadInput(s16* data, int maxlength, void* userdata) { return 0; }

AACDecoder* AAC_Init() { return nullptr; }
void AAC_DeInit(AACDecoder* dec) {}
bool AAC_Configure(AACDecoder* dec, int frequency, int channels) { return false; }
bool AAC_DecodeFrame(AACDecoder* dec, const void* input, int inputlen, void* output, int outputlen) { return false; }

bool Addon_KeyDown(KeyType type, void* userdata) { return false; }
void Addon_RumbleStart(u32 len, void* userdata) {}
void Addon_RumbleStop(void* userdata) {}
float Addon_MotionQuery(MotionQueryType type, void* userdata) { return 0.0f; }

DynamicLibrary* DynamicLibrary_Load(const char* lib) { return nullptr; }
void DynamicLibrary_Unload(DynamicLibrary* lib) {}
void* DynamicLibrary_LoadFunction(DynamicLibrary* lib, const char* name) { return nullptr; }

} // namespace Platform

} // namespace melonDS
