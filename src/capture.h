#pragma once

#include <cstdint>
#include <string>

namespace tvc {

using MediaReadFunction = int (*)(void* opaque, std::uint8_t* buffer, int bufferSize);
using MediaSeekFunction = std::int64_t (*)(void* opaque, std::int64_t offset, int whence);

bool CaptureInitialize(
    const std::wstring& outputDirectory,
    unsigned idleSeconds,
    bool autoComplete);
int CaptureRead(
    void* opaque,
    std::uint8_t* buffer,
    int bufferSize,
    MediaReadFunction original,
    MediaSeekFunction originalSeek);
std::int64_t CaptureSeek(
    void* opaque,
    std::int64_t offset,
    int whence,
    MediaSeekFunction original);
void CaptureShutdown();

} // namespace tvc
