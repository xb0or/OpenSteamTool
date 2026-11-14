#pragma once

#include <string>

namespace SteamStub {

    // True when the PE file carries a SteamStub `.bind` section.
    bool IsPacked(const std::string& exePath);

    // Unpacks the executable in place when it is SteamStub packed.
    // The original file is kept once at <exe>.steamstub.bak.
    // Returns true when the file is clean afterwards (already clean counts as true).
    bool UnpackIfNeeded(const std::string& exePath);

    // Called from the SpawnProcess hook before the process is created.
    // A packed image is left untouched on the first attempt: the legacy IPC
    // ticket path covers most `.bind` stubs, so unpacking would be wasted work.
    // A watchdog then watches the launched process and unpacks the executable
    // only when it dies before it can run.
    void PrepareForLaunch(const std::string& exePath);

} // namespace SteamStub
