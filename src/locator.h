#pragma once

#include <cstdint>
#include <string>

namespace tvc {

struct MediaTargets {
    void* read = nullptr;
    void* seek = nullptr;
    std::uintptr_t moduleBase = 0;
};

bool LocateMediaTargets(MediaTargets& targets, std::wstring& error);

} // namespace tvc
