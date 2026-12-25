#pragma once

namespace tvc {

bool InstallMediaHooks(void* readTarget, void* seekTarget);
void RemoveMediaHooks();

} // namespace tvc
