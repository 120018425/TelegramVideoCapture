#include "locator.h"

#include "util.h"

#include <windows.h>
#include <cstring>

namespace tvc {
namespace {

constexpr std::uintptr_t kReadRva = 0x2C67460;
constexpr std::uintptr_t kSeekRva = 0x2C675E0;
constexpr std::uintptr_t kCallSiteRva = 0x2C687D4;
constexpr std::uintptr_t kMakeFormatPointerRva = 0x4910870;

constexpr unsigned char kReadSignature[] = {
    0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48,
    0x83, 0xEC, 0x50, 0x49, 0x63, 0xF8, 0x48,
};

constexpr unsigned char kSeekSignature[] = {
    0x45, 0x85, 0xC0, 0x74, 0x67, 0x41, 0x83, 0xE8,
    0x01, 0x74, 0x41, 0x41, 0x83, 0xE8, 0x01, 0x74,
};

bool IsExecutable(const void* address) {
    MEMORY_BASIC_INFORMATION information = {};
    if (!VirtualQuery(address, &information, sizeof(information))) {
        return false;
    }
    if (information.State != MEM_COMMIT) {
        return false;
    }
    const auto protection = information.Protect & 0xFF;
    return protection == PAGE_EXECUTE
        || protection == PAGE_EXECUTE_READ
        || protection == PAGE_EXECUTE_READWRITE
        || protection == PAGE_EXECUTE_WRITECOPY;
}

const unsigned char* ResolveRipRelative(const unsigned char* instruction) {
    std::int32_t displacement = 0;
    std::memcpy(&displacement, instruction + 3, sizeof(displacement));
    return instruction + 7 + displacement;
}

const unsigned char* ResolveCall(const unsigned char* instruction) {
    std::int32_t displacement = 0;
    std::memcpy(&displacement, instruction + 1, sizeof(displacement));
    return instruction + 5 + displacement;
}

bool ValidateCallSite(
    std::uintptr_t base,
    const unsigned char* read,
    const unsigned char* seek,
    std::wstring& error) {
    const auto callSite = reinterpret_cast<const unsigned char*>(base + kCallSiteRva);
    if (!IsExecutable(callSite)) {
        error = L"The MakeFormatPointer call site is not executable.";
        return false;
    }

    const auto expectedSeek = callSite[0] == 0x48
        && callSite[1] == 0x8D
        && callSite[2] == 0x05
        && ResolveRipRelative(callSite) == seek;
    const auto readInstruction = callSite + 12;
    const auto expectedRead = readInstruction[0] == 0x4C
        && readInstruction[1] == 0x8D
        && readInstruction[2] == 0x05
        && ResolveRipRelative(readInstruction) == read;
    const auto call = callSite + 25;
    const auto expectedCall = call[0] == 0xE8
        && ResolveCall(call) == reinterpret_cast<const unsigned char*>(
            base + kMakeFormatPointerRva);

    if (!expectedSeek || !expectedRead || !expectedCall) {
        error = L"The Read/Seek callback call site does not match Telegram 7.5.4.";
        return false;
    }
    return true;
}

} // namespace

bool LocateMediaTargets(MediaTargets& targets, std::wstring& error) {
#ifndef _WIN64
    error = L"This test DLL supports x64 Telegram only.";
    return false;
#else
    const auto version = GetProcessProductVersion();
    if (version != L"7.5.4.0") {
        error = L"Unsupported Telegram product version: " + version
            + L". Expected 7.5.4.0.";
        return false;
    }

    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) {
        error = L"GetModuleHandle failed for the Telegram process.";
        return false;
    }

    const auto read = reinterpret_cast<const unsigned char*>(base + kReadRva);
    const auto seek = reinterpret_cast<const unsigned char*>(base + kSeekRva);
    if (!IsExecutable(read) || !IsExecutable(seek)) {
        error = L"The calculated Read/Seek addresses are not executable.";
        return false;
    }
    if (std::memcmp(read, kReadSignature, sizeof(kReadSignature)) != 0) {
        error = L"The Read function signature does not match Telegram 7.5.4.";
        return false;
    }
    if (std::memcmp(seek, kSeekSignature, sizeof(kSeekSignature)) != 0) {
        error = L"The Seek function signature does not match Telegram 7.5.4.";
        return false;
    }
    if (!ValidateCallSite(base, read, seek, error)) {
        return false;
    }

    targets.moduleBase = base;
    targets.read = const_cast<unsigned char*>(read);
    targets.seek = const_cast<unsigned char*>(seek);
    return true;
#endif
}

} // namespace tvc
