#pragma once

#include <string>

namespace SteamStub {

    // True when the PE file carries a SteamStub `.bind` section.
    bool IsPacked(const std::string& exePath);

    // Unpacks the executable in place when it is SteamStub packed.
    // The original file is kept once at <exe>.steamstub.bak.
    // Returns true when the file is clean afterwards (already clean counts as true).
    bool UnpackIfNeeded(const std::string& exePath);

} // namespace SteamStub
