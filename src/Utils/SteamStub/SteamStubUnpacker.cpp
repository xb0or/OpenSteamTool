#include "SteamStubUnpacker.h"
#include "Utils/Config/Config.h"
#include "Utils/Logging/Log.h"

#include <windows.h>

#include <cstring>
#include <fstream>
#include <vector>

namespace {

    // Path of the bundled Steamless CLI, deployed next to the tool config.
    std::string SteamlessCliPath() {
        return Config::GetLogDir() + "\\tools\\steamless\\Steamless.CLI.exe";
    }

    std::string DirectoryOf(const std::string& path) {
        const size_t pos = path.find_last_of("\\/");
        return pos == std::string::npos ? std::string() : path.substr(0, pos);
    }

    bool ReadSectionNames(const std::string& exePath, std::vector<std::string>& names) {
        std::ifstream file(exePath, std::ios::binary);
        if (!file) return false;

        IMAGE_DOS_HEADER dos{};
        file.read(reinterpret_cast<char*>(&dos), sizeof(dos));
        if (!file || dos.e_magic != IMAGE_DOS_SIGNATURE) return false;

        file.seekg(dos.e_lfanew, std::ios::beg);
        DWORD signature = 0;
        file.read(reinterpret_cast<char*>(&signature), sizeof(signature));
        if (!file || signature != IMAGE_NT_SIGNATURE) return false;

        IMAGE_FILE_HEADER fileHeader{};
        file.read(reinterpret_cast<char*>(&fileHeader), sizeof(fileHeader));
        if (!file) return false;

        file.seekg(fileHeader.SizeOfOptionalHeader, std::ios::cur);
        if (!file) return false;

        for (unsigned i = 0; i < fileHeader.NumberOfSections; ++i) {
            IMAGE_SECTION_HEADER section{};
            file.read(reinterpret_cast<char*>(&section), sizeof(section));
            if (!file) return false;

            char name[9]{};
            std::memcpy(name, section.Name, 8);
            names.emplace_back(name);
        }
        return true;
    }

    bool RunSteamless(const std::string& cliPath, const std::string& exePath) {
        std::string commandLine = "\"" + cliPath + "\" \"" + exePath + "\"";
        std::string workDir = DirectoryOf(cliPath);

        STARTUPINFOA startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};

        if (!CreateProcessA(nullptr, commandLine.data(), nullptr, nullptr, FALSE,
                            CREATE_NO_WINDOW, nullptr, workDir.c_str(),
                            &startup, &process)) {
            LOG_MISC_WARN("SteamStub: failed to start Steamless ({})", GetLastError());
            return false;
        }

        const DWORD wait = WaitForSingleObject(process.hProcess, 180000);
        DWORD exitCode = 1;
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);

        if (wait != WAIT_OBJECT_0) {
            LOG_MISC_WARN("SteamStub: Steamless timed out on {}", exePath);
            return false;
        }
        if (exitCode != 0) {
            LOG_MISC_WARN("SteamStub: Steamless exited with {} on {}", exitCode, exePath);
            return false;
        }
        return true;
    }

} // namespace

namespace SteamStub {

    bool IsPacked(const std::string& exePath) {
        std::vector<std::string> sections;
        if (!ReadSectionNames(exePath, sections)) return false;

        for (const auto& name : sections) {
            if (name == ".bind") return true;
        }
        return false;
    }

    bool UnpackIfNeeded(const std::string& exePath) {
        if (!IsPacked(exePath)) return true;

        const std::string cliPath = SteamlessCliPath();
        if (GetFileAttributesA(cliPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            LOG_MISC_WARN("SteamStub: {} is packed and Steamless is missing at {}",
                          exePath, cliPath);
            return false;
        }

        LOG_MISC_INFO("SteamStub: unpacking {}", exePath);
        if (!RunSteamless(cliPath, exePath)) return false;

        const std::string unpackedPath = exePath + ".unpacked.exe";
        if (GetFileAttributesA(unpackedPath.c_str()) == INVALID_FILE_ATTRIBUTES
            || IsPacked(unpackedPath)) {
            LOG_MISC_WARN("SteamStub: Steamless produced no usable output for {}", exePath);
            return false;
        }

        const std::string backupPath = exePath + ".steamstub.bak";
        if (GetFileAttributesA(backupPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            if (!CopyFileA(exePath.c_str(), backupPath.c_str(), TRUE))
                LOG_MISC_WARN("SteamStub: backup failed for {} ({})", exePath, GetLastError());
        }

        if (!MoveFileExA(unpackedPath.c_str(), exePath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            LOG_MISC_WARN("SteamStub: replace failed for {} ({})", exePath, GetLastError());
            return false;
        }

        if (IsPacked(exePath)) {
            LOG_MISC_WARN("SteamStub: {} still carries a .bind section", exePath);
            return false;
        }

        LOG_MISC_INFO("SteamStub: unpacked {} (backup: {})", exePath, backupPath);
        return true;
    }

} // namespace SteamStub
