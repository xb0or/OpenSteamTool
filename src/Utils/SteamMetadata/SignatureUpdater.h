#pragma once

#include <string>

namespace SignatureUpdater {

    bool GeneratePattern(const std::string& dllPath,
                         const std::string& component,
                         const std::string& sha256,
                         std::string& outBody);

    bool GenerateIpc(const std::string& steamclientPath,
                     const std::string& sha256,
                     std::string& outBody);

    bool IsPatternComplete(const std::string& body, const std::string& component);
    bool IsIpcComplete(const std::string& body);

}
