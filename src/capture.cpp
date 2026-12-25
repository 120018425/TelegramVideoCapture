#include "capture.h"

#include "logger.h"
#include "util.h"

#include <windows.h>
#include <winioctl.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <exception>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tvc {
namespace {

constexpr std::int64_t kAvSeekSize = 0x10000;
constexpr std::int64_t kAvErrorEof = -541478725;
constexpr std::size_t kCompleteReadSize = 256 * 1024;
constexpr std::size_t kMaxQueuedWrites = 256;
constexpr std::uint64_t kProgressStep = 16ull * 1024ull * 1024ull;
constexpr std::size_t kContextSizeOffset = 0x38;

class Coverage {
public:
    void Add(std::int64_t begin, std::int64_t end) {
        if (begin < 0 || end <= begin) {
            return;
        }

        auto position = ranges_.begin();
        while (position != ranges_.end()) {
            if (end < position->first) {
                break;
            }
            if (begin > position->second) {
                ++position;
                continue;
            }
            begin = (std::min)(begin, position->first);
            end = (std::max)(end, position->second);
            position = ranges_.erase(position);
        }
        ranges_.insert(position, std::make_pair(begin, end));

        covered_ = 0;
        for (const auto& range : ranges_) {
            covered_ += range.second - range.first;
        }
    }

    std::int64_t covered() const {
        return covered_;
    }

    bool Complete(std::int64_t size) const {
        return size > 0 && covered_ == size;
    }

private:
    std::vector<std::pair<std::int64_t, std::int64_t>> ranges_;
    std::int64_t covered_ = 0;
};

struct Document {
    Document(std::uint64_t sequence, std::int64_t mediaSize, std::wstring basePath)
        : id(sequence), size(mediaSize), partPath(basePath + L".part"),
          finalBasePath(std::move(basePath)) {
    }

    const std::uint64_t id;
    const std::int64_t size;
    const std::wstring partPath;
    const std::wstring finalBasePath;

    std::atomic<ULONGLONG> lastActivity{ GetTickCount64() };
    std::atomic<long> active{ 0 };
    std::atomic<long> pending{ 0 };
    std::atomic<bool> closed{ false };
    std::atomic<bool> complete{ false };
    std::atomic<bool> completing{ false };

    HANDLE file = INVALID_HANDLE_VALUE;
    bool preSized = false;
    bool sparseWarningWritten = false;
    bool idleClosed = false;
    Coverage coverage;
    std::vector<unsigned char> header;
    std::uint64_t nextProgress = kProgressStep;
};

struct Playback {
    Playback(void* owner, std::shared_ptr<Document> media)
        : opaque(owner), document(std::move(media)) {
    }

    void* const opaque;
    const std::shared_ptr<Document> document;
    std::int64_t offset = 0;
};

struct ActivityGuard {
    explicit ActivityGuard(const std::shared_ptr<Playback>& value) : playback(value) {
        if (playback) {
            ++playback->document->active;
            playback->document->lastActivity = GetTickCount64();
        }
    }
    ~ActivityGuard() {
        if (playback) {
            playback->document->lastActivity = GetTickCount64();
            --playback->document->active;
        }
    }

    std::shared_ptr<Playback> playback;
};

struct CompletionGuard {
    explicit CompletionGuard(Document& value) : document(value) {
    }
    ~CompletionGuard() {
        document.completing = false;
    }

    Document& document;
};

struct WriteTask {
    std::shared_ptr<Document> document;
    std::int64_t offset = 0;
    std::vector<unsigned char> data;
};

class CaptureManager {
public:
    ~CaptureManager() {
        if (running_) {
            Shutdown();
        }
    }

    bool Start(
        const std::wstring& outputDirectory,
        unsigned idleSeconds,
        bool autoComplete) {
        std::lock_guard<std::mutex> lock(lifecycleMutex_);
        if (running_) {
            return true;
        }
        if (!CreateDirectories(outputDirectory)) {
            Log(L"Capture: cannot create output directory, error=%lu.", GetLastError());
            return false;
        }

        outputDirectory_ = outputDirectory;
        idleMilliseconds_ = (std::max)(5u, idleSeconds) * 1000ull;
        autoComplete_ = autoComplete;
        stopping_ = false;
        running_ = true;
        worker_ = std::thread([this] { Worker(); });
        Log(
            L"Capture: writer started, idle timeout=%llu ms autoComplete=%d.",
            idleMilliseconds_,
            autoComplete_ ? 1 : 0);
        return true;
    }

    std::shared_ptr<Playback> GetPlayback(void* opaque) {
        if (!running_ || stopping_) {
            return std::shared_ptr<Playback>();
        }

        std::lock_guard<std::mutex> lock(mapMutex_);
        const auto found = playbacks_.find(opaque);
        if (found != playbacks_.end()) {
            return found->second;
        }

        const auto size = ReadContextSize(opaque);
        std::shared_ptr<Document> document;
        const auto existing = documents_.find(size);
        if (existing != documents_.end()) {
            document = existing->second;
            Log(
                L"Capture: linking repeated playback opaque=%p to existing media id=%llu size=%lld complete=%d.",
                opaque,
                document->id,
                document->size,
                document->complete ? 1 : 0);
        } else {
            const auto id = ++sequence_;
            wchar_t name[160] = {};
            _snwprintf_s(
                name,
                _countof(name),
                _TRUNCATE,
                L"video_%llu_%lld",
                id,
                size);
            document = std::make_shared<Document>(
                id,
                size,
                JoinPath(outputDirectory_, name));
            documents_.emplace(size, document);
            Log(
                L"Capture: new media id=%llu opaque=%p size=%lld part=%s.",
                id,
                opaque,
                size,
                document->partPath.c_str());
        }

        auto playback = std::make_shared<Playback>(opaque, document);
        playbacks_.emplace(opaque, playback);
        return playback;
    }

    void Enqueue(
        const std::shared_ptr<Playback>& playback,
        std::int64_t offset,
        const std::uint8_t* data,
        int size) {
        if (!playback || size <= 0) {
            return;
        }
        EnqueueDocument(playback->document, offset, data, size);
    }

    void CompleteFromEof(
        const std::shared_ptr<Playback>& playback,
        MediaReadFunction originalRead,
        MediaSeekFunction originalSeek) {
        if (!autoComplete_ || !playback || !originalRead || !originalSeek) {
            return;
        }
        const auto document = playback->document;
        if (document->complete || document->size <= 0) {
            return;
        }
        bool expected = false;
        if (!document->completing.compare_exchange_strong(expected, true)) {
            Log(
                L"Capture: EOF completion already running for media id=%llu.",
                document->id);
            return;
        }
        CompletionGuard completionGuard(*document);

        WaitForPending(document);
        if (document->complete) {
            return;
        }

        const auto resumeOffset = playback->offset;
        Log(
            L"Capture: EOF reached for media id=%llu; reading the entire file to fill missing ranges.",
            document->id);
        std::vector<unsigned char> buffer(kCompleteReadSize);
        std::int64_t offset = 0;
        bool success = true;
        while (offset < document->size && !stopping_) {
            const auto amount = static_cast<int>((std::min)(
                static_cast<std::int64_t>(buffer.size()),
                document->size - offset));
            if (originalSeek(playback->opaque, offset, SEEK_SET) != offset) {
                Log(
                    L"Capture: completion seek failed media id=%llu offset=%lld.",
                    document->id,
                    offset);
                success = false;
                break;
            }

            const auto result = originalRead(
                playback->opaque,
                buffer.data(),
                amount);
            if (result <= 0) {
                Log(
                    L"Capture: completion read failed media id=%llu offset=%lld result=%d.",
                    document->id,
                    offset,
                    result);
                success = false;
                break;
            }
            EnqueueDocument(document, offset, buffer.data(), result);
            offset += result;
            document->lastActivity = GetTickCount64();
        }

        const auto restored = originalSeek(playback->opaque, resumeOffset, SEEK_SET);
        playback->offset = resumeOffset;
        if (restored != resumeOffset) {
            Log(
                L"Capture: failed to restore EOF position media id=%llu offset=%lld.",
                document->id,
                resumeOffset);
        }
        WaitForPending(document);
        Log(
            L"Capture: EOF completion finished media id=%llu success=%d covered=%lld size=%lld complete=%d.",
            document->id,
            success ? 1 : 0,
            document->coverage.covered(),
            document->size,
            document->complete ? 1 : 0);
    }

    void Shutdown() {
        Log(L"Capture: shutdown requested.");
        {
            std::lock_guard<std::mutex> lock(lifecycleMutex_);
            if (!running_) {
                return;
            }
            stopping_ = true;
        }
        queueCondition_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }

        std::lock_guard<std::mutex> lock(lifecycleMutex_);
        running_ = false;
        Log(L"Capture: writer stopped.");
    }

private:
    std::int64_t ReadContextSize(void* opaque) const {
        if (!opaque) {
            return -1;
        }
        std::int64_t size = -1;
        std::memcpy(
            &size,
            static_cast<const unsigned char*>(opaque) + kContextSizeOffset,
            sizeof(size));
        return size > 0 ? size : -1;
    }

    void EnqueueDocument(
        const std::shared_ptr<Document>& document,
        std::int64_t offset,
        const std::uint8_t* data,
        int size) {
        if (!document || document->closed || document->complete
            || stopping_ || size <= 0) {
            return;
        }

        WriteTask task;
        task.document = document;
        task.offset = offset;
        task.data.assign(data, data + size);

        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            while (!stopping_ && queue_.size() >= kMaxQueuedWrites) {
                queueCondition_.wait_for(
                    lock,
                    std::chrono::milliseconds(100));
            }
            if (stopping_) {
                return;
            }
            ++document->pending;
            queue_.emplace_back(std::move(task));
        }
        queueCondition_.notify_one();
    }

    void WaitForPending(const std::shared_ptr<Document>& document) {
        while (document && document->pending > 0 && !stopping_) {
            Sleep(1);
        }
    }

    void Worker() {
        Log(L"Capture: writer thread entered; the DLL is executing code.");
        auto nextCleanup = GetTickCount64() + 2000;
        auto nextHeartbeat = GetTickCount64() + 30000;
        while (true) {
            WriteTask task;
            bool hasTask = false;
            {
                std::unique_lock<std::mutex> lock(queueMutex_);
                queueCondition_.wait_for(
                    lock,
                    std::chrono::seconds(1),
                    [this] { return stopping_ || !queue_.empty(); });
                if (!queue_.empty()) {
                    task = std::move(queue_.front());
                    queue_.pop_front();
                    hasTask = true;
                } else if (stopping_) {
                    break;
                }
            }
            if (hasTask) {
                queueCondition_.notify_one();
                Process(task);
            }
            const auto now = GetTickCount64();
            if (now >= nextCleanup) {
                CleanupIdle();
                nextCleanup = now + 2000;
            }
            if (now >= nextHeartbeat) {
                Log(
                    L"Capture: writer heartbeat; DLL thread=%lu is still executing.",
                    GetCurrentThreadId());
                nextHeartbeat = now + 30000;
            }
        }

        Log(L"Capture: writer is draining queued data before exit.");
        while (true) {
            WriteTask task;
            {
                std::lock_guard<std::mutex> lock(queueMutex_);
                if (queue_.empty()) {
                    break;
                }
                task = std::move(queue_.front());
                queue_.pop_front();
            }
            Process(task);
        }
        CloseAll();
        Log(L"Capture: writer thread exiting.");
    }

    void Process(WriteTask& task) {
        auto& document = *task.document;
        if (!document.closed && !document.complete) {
            if (EnsureOpen(document)
                && PreSize(document)
                && WriteAt(document, task.offset, task.data)) {
                document.coverage.Add(
                    task.offset,
                    task.offset + static_cast<std::int64_t>(task.data.size()));
                CaptureHeader(document, task.offset, task.data);
                ReportProgress(document);
            }
        }
        --document.pending;
        document.lastActivity = GetTickCount64();
    }

    bool EnsureOpen(Document& document) {
        if (document.file != INVALID_HANDLE_VALUE) {
            return true;
        }

        document.file = CreateFileW(
            document.partPath.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (document.file == INVALID_HANDLE_VALUE) {
            Log(
                L"Capture: CreateFile failed id=%llu error=%lu.",
                document.id,
                GetLastError());
            return false;
        }
        document.idleClosed = false;

        DWORD ignored = 0;
        if (!DeviceIoControl(
                document.file,
                FSCTL_SET_SPARSE,
                nullptr,
                0,
                nullptr,
                0,
                &ignored,
                nullptr)
            && !document.sparseWarningWritten) {
            document.sparseWarningWritten = true;
            Log(
                L"Capture: FSCTL_SET_SPARSE unavailable id=%llu error=%lu; using a normal file.",
                document.id,
                GetLastError());
        }
        return true;
    }

    bool PreSize(Document& document) {
        if (document.preSized || document.size <= 0) {
            return true;
        }

        LARGE_INTEGER end = {};
        end.QuadPart = document.size;
        if (!SetFilePointerEx(document.file, end, nullptr, FILE_BEGIN)
            || !SetEndOfFile(document.file)) {
            Log(
                L"Capture: cannot pre-size file id=%llu error=%lu.",
                document.id,
                GetLastError());
            return false;
        }
        document.preSized = true;
        Log(L"Capture: media id=%llu size=%lld bytes.", document.id, document.size);
        return true;
    }

    bool WriteAt(
        Document& document,
        std::int64_t offset,
        const std::vector<unsigned char>& data) {
        if (offset < 0 || data.empty()
            || offset > (std::numeric_limits<std::int64_t>::max)()
                - static_cast<std::int64_t>(data.size())) {
            Log(L"Capture: invalid write range id=%llu offset=%lld.", document.id, offset);
            return false;
        }

        LARGE_INTEGER position = {};
        position.QuadPart = offset;
        if (!SetFilePointerEx(document.file, position, nullptr, FILE_BEGIN)) {
            Log(
                L"Capture: SetFilePointerEx failed id=%llu error=%lu.",
                document.id,
                GetLastError());
            return false;
        }

        size_t writtenTotal = 0;
        while (writtenTotal < data.size()) {
            const auto remaining = data.size() - writtenTotal;
            const auto amount = static_cast<DWORD>((std::min)(
                remaining,
                static_cast<size_t>((std::numeric_limits<DWORD>::max)())));
            DWORD written = 0;
            if (!WriteFile(
                    document.file,
                    data.data() + writtenTotal,
                    amount,
                    &written,
                    nullptr)
                || !written) {
                Log(
                    L"Capture: WriteFile failed id=%llu error=%lu.",
                    document.id,
                    GetLastError());
                return false;
            }
            writtenTotal += written;
        }
        return true;
    }

    void CaptureHeader(
        Document& document,
        std::int64_t offset,
        const std::vector<unsigned char>& data) {
        if (offset != 0 || data.empty() || !document.header.empty()) {
            return;
        }
        const auto amount = (std::min)(static_cast<size_t>(16), data.size());
        document.header.assign(data.begin(), data.begin() + amount);
    }

    void ReportProgress(Document& document) {
        const auto covered = document.coverage.covered();
        if (document.coverage.Complete(document.size)) {
            FinishComplete(document);
            return;
        }
        if (covered >= 0
            && static_cast<std::uint64_t>(covered) >= document.nextProgress) {
            Log(
                L"Capture: progress id=%llu covered=%lld size=%lld.",
                document.id,
                covered,
                document.size);
            document.nextProgress += kProgressStep;
        }
    }

    void FinishComplete(Document& document) {
        FlushFileBuffers(document.file);
        CloseHandle(document.file);
        document.file = INVALID_HANDLE_VALUE;

        const auto extension = DetectExtension(document.header);
        const auto finalPath = document.finalBasePath + extension;
        if (!MoveFileExW(
                document.partPath.c_str(),
                finalPath.c_str(),
                MOVEFILE_REPLACE_EXISTING)) {
            Log(
                L"Capture: complete but rename failed id=%llu error=%lu path=%s.",
                document.id,
                GetLastError(),
                document.partPath.c_str());
            document.closed = true;
            return;
        }

        document.complete = true;
        document.closed = true;
        Log(
            L"Capture: COMPLETE id=%llu size=%lld path=%s.",
            document.id,
            document.size,
            finalPath.c_str());
    }

    const wchar_t* DetectExtension(const std::vector<unsigned char>& header) const {
        if (header.size() >= 12 && std::memcmp(header.data() + 4, "ftyp", 4) == 0) {
            return L".mp4";
        }
        constexpr unsigned char ebml[] = { 0x1A, 0x45, 0xDF, 0xA3 };
        if (header.size() >= 4 && std::memcmp(header.data(), ebml, 4) == 0) {
            return L".webm";
        }
        return L".bin";
    }

    void CleanupIdle() {
        const auto now = GetTickCount64();
        std::lock_guard<std::mutex> lock(mapMutex_);
        for (auto iterator = playbacks_.begin(); iterator != playbacks_.end();) {
            auto& document = *iterator->second->document;
            const auto idle = now - document.lastActivity.load();
            if (!document.closed && !document.complete && document.active == 0
                && document.pending == 0 && idle >= idleMilliseconds_) {
                if (!document.idleClosed) {
                    SuspendIdle(document);
                }
                iterator = playbacks_.erase(iterator);
            } else if (document.closed || document.complete) {
                iterator = playbacks_.erase(iterator);
            } else {
                ++iterator;
            }
        }
    }

    void SuspendIdle(Document& document) {
        if (document.file != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(document.file);
            CloseHandle(document.file);
            document.file = INVALID_HANDLE_VALUE;
        }
        document.idleClosed = true;
        Log(
            L"Capture: media id=%llu suspended after idle timeout; partial data is retained for the next playback. covered=%lld size=%lld path=%s.",
            document.id,
            document.coverage.covered(),
            document.size,
            document.partPath.c_str());
    }

    void CloseAll() {
        std::lock_guard<std::mutex> lock(mapMutex_);
        for (auto& entry : documents_) {
            auto& document = *entry.second;
            if (document.file != INVALID_HANDLE_VALUE) {
                FlushFileBuffers(document.file);
                CloseHandle(document.file);
                document.file = INVALID_HANDLE_VALUE;
            }
            if (!document.complete) {
                document.closed = true;
                Log(
                    L"Capture: PARTIAL id=%llu covered=%lld size=%lld path=%s.",
                    document.id,
                    document.coverage.covered(),
                    document.size,
                    document.partPath.c_str());
            }
        }
        playbacks_.clear();
    }

    std::mutex lifecycleMutex_;
    std::atomic<bool> running_{ false };
    std::atomic<bool> stopping_{ false };
    std::wstring outputDirectory_;
    unsigned long long idleMilliseconds_ = 120000;
    bool autoComplete_ = true;
    std::thread worker_;

    std::mutex mapMutex_;
    std::unordered_map<void*, std::shared_ptr<Playback>> playbacks_;
    std::unordered_map<std::int64_t, std::shared_ptr<Document>> documents_;
    std::uint64_t sequence_ = 0;

    std::mutex queueMutex_;
    std::condition_variable queueCondition_;
    std::deque<WriteTask> queue_;
};

CaptureManager* g_manager = nullptr;

} // namespace

bool CaptureInitialize(
    const std::wstring& outputDirectory,
    unsigned idleSeconds,
    bool autoComplete) {
    if (g_manager) {
        return true;
    }
    auto manager = std::make_unique<CaptureManager>();
    if (!manager->Start(outputDirectory, idleSeconds, autoComplete)) {
        return false;
    }
    g_manager = manager.release();
    return true;
}

int CaptureRead(
    void* opaque,
    std::uint8_t* buffer,
    int bufferSize,
    MediaReadFunction original,
    MediaSeekFunction originalSeek) {
    if (!original) {
        return -1;
    }
    const auto manager = g_manager;
    if (!manager) {
        return original(opaque, buffer, bufferSize);
    }

    std::shared_ptr<Playback> playback;
    try {
        playback = manager->GetPlayback(opaque);
    } catch (const std::exception& error) {
        Log(L"Capture: cannot create Read state: %hs.", error.what());
        return original(opaque, buffer, bufferSize);
    } catch (...) {
        Log(L"Capture: unknown error while creating Read state.");
        return original(opaque, buffer, bufferSize);
    }

    ActivityGuard activity(playback);
    const auto readOffset = playback ? playback->offset : 0;
    const auto result = original(opaque, buffer, bufferSize);
    if (playback && result > 0 && buffer) {
        try {
            playback->offset = readOffset + result;
            manager->Enqueue(playback, readOffset, buffer, result);
        } catch (const std::exception& error) {
            Log(L"Capture: cannot queue Read data: %hs.", error.what());
        } catch (...) {
            Log(L"Capture: unknown error while queueing Read data.");
        }
    } else if (playback && result == kAvErrorEof) {
        try {
            manager->CompleteFromEof(playback, original, originalSeek);
        } catch (const std::exception& error) {
            Log(L"Capture: EOF completion exception: %hs.", error.what());
        } catch (...) {
            Log(L"Capture: unknown EOF completion exception.");
        }
    }
    return result;
}

std::int64_t CaptureSeek(
    void* opaque,
    std::int64_t offset,
    int whence,
    MediaSeekFunction original) {
    if (!original) {
        return -1;
    }
    const auto manager = g_manager;
    if (!manager) {
        return original(opaque, offset, whence);
    }

    std::shared_ptr<Playback> playback;
    try {
        playback = manager->GetPlayback(opaque);
    } catch (const std::exception& error) {
        Log(L"Capture: cannot create Seek state: %hs.", error.what());
        return original(opaque, offset, whence);
    } catch (...) {
        Log(L"Capture: unknown error while creating Seek state.");
        return original(opaque, offset, whence);
    }

    ActivityGuard activity(playback);
    const auto result = original(opaque, offset, whence);
    if (playback && result >= 0 && whence != kAvSeekSize) {
        playback->offset = result;
    }
    return result;
}

void CaptureShutdown() {
    const auto manager = g_manager;
    g_manager = nullptr;
    if (manager) {
        manager->Shutdown();
        delete manager;
    }
}

} // namespace tvc
