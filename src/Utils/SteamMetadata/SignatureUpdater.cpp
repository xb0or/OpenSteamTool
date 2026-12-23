#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "SignatureUpdater.h"
#include "AutoUpdateBaseline.h"
#include "Utils/Logging/Log.h"
#include "Utils/Support/FnvHash.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

namespace SignatureUpdater {

namespace {

namespace fs = std::filesystem;

struct SectionInfo {
    uint32_t va = 0;
    uint32_t vsize = 0;
    uint32_t rawPtr = 0;
    uint32_t rawSize = 0;
};

struct PeModule {
    std::vector<uint8_t> raw;
    std::vector<SectionInfo> sections;
    uint32_t textRva = 0;
    uint32_t textPtr = 0;
    uint32_t textSize = 0;

    bool InText(uint32_t rva) const
    {
        return rva >= textRva && rva < textRva + textSize;
    }

    std::vector<uint8_t> ReadRva(uint32_t rva, size_t size) const
    {
        for (const auto& s : sections) {
            if (rva >= s.va && rva < s.va + s.rawSize) {
                const uint64_t off = static_cast<uint64_t>(s.rawPtr) + (rva - s.va);
                if (off >= raw.size()) return {};
                const size_t avail = raw.size() - static_cast<size_t>(off);
                const size_t take = std::min(size, avail);
                return std::vector<uint8_t>(raw.begin() + static_cast<ptrdiff_t>(off),
                                            raw.begin() + static_cast<ptrdiff_t>(off + take));
            }
        }
        return {};
    }
};

struct PatternEntry {
    std::string name;
    uint32_t rva = 0;
    std::string sig;
};

struct IpcRequirement {
    const char* iface;
    const char* method;
};

const std::vector<IpcRequirement> kIpcRequirements = {
    { "IClientUser", "GetSteamID" },
    { "IClientUser", "GetAppOwnershipTicketExtendedData" },
    { "IClientUser", "RequestEncryptedAppTicket" },
    { "IClientUser", "GetEncryptedAppTicket" },
    { "IClientUtils", "GetAppID" },
    { "IClientUtils", "GetAPICallResult" },
};

const std::vector<const char*>& RequiredFunctions(const std::string& component)
{
    static const std::vector<const char*> kSteamClient = {
        "BBuildAndAsyncSendFrame", "CUtlBufferEnsureCapacity", "CUtlMemoryGrow",
        "CheckAppOwnership", "CheckDepotOwnership", "ConfigStoreGetBinary",
        "GetAppDataFromAppInfo", "GetPackageInfo", "GetPipeClient",
        "IPCProcessMessage", "MarkLicenseAsChanged", "PchMsgNameFromEMsg",
        "BuildDepotDependency", "SpawnProcess", "BuildSpawnEnvBlock",
        "ProcessPendingLicenseUpdates", "GetAppIDForCurrentPipe", "OptedInMask",
        "SendCallbackToPipe", "RecvPkt",
    };
    static const std::vector<const char*> kSteamUi = {
        "BuildCompleteAppOverviewChange", "CSteamUIAppControllerRunFrame",
        "FillInAppOverview", "GetAppByID", "MarkAppChange",
        "RepeatedFieldUint32_Add",
    };
    static const std::vector<const char*> kEmpty;
    if (component == "steamclient") return kSteamClient;
    if (component == "steamui") return kSteamUi;
    return kEmpty;
}

std::string ToUpper(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

bool IsHexChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int HexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::vector<std::string> TokenizeSig(const std::string& sig)
{
    std::vector<std::string> out;
    size_t i = 0;
    while (i < sig.size()) {
        const unsigned char ch = static_cast<unsigned char>(sig[i]);
        if (std::isspace(ch) || sig[i] == ',') {
            ++i;
            continue;
        }
        if (sig[i] == '?') {
            out.emplace_back("??");
            ++i;
            if (i < sig.size() && sig[i] == '?') ++i;
            continue;
        }
        if (i + 1 >= sig.size() || !IsHexChar(sig[i]) || !IsHexChar(sig[i + 1])) {
            return {};
        }
        std::string t;
        t.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(sig[i]))));
        t.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(sig[i + 1]))));
        out.push_back(std::move(t));
        i += 2;
    }
    return out;
}

bool SigToBytes(const std::vector<std::string>& toks,
                std::vector<uint8_t>& bytes,
                std::vector<uint8_t>& mask)
{
    bytes.clear();
    mask.clear();
    bytes.reserve(toks.size());
    mask.reserve(toks.size());
    for (const auto& t : toks) {
        if (t == "??") {
            bytes.push_back(0);
            mask.push_back(0);
            continue;
        }
        if (t.size() != 2) return false;
        const int hi = HexVal(t[0]);
        const int lo = HexVal(t[1]);
        if (hi < 0 || lo < 0) return false;
        bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
        mask.push_back(1);
    }
    return !bytes.empty();
}

bool LoadPeModule(const std::string& path, PeModule& out)
{
    std::ifstream ifs(fs::u8path(path), std::ios::binary | std::ios::ate);
    if (!ifs) return false;
    const std::streamsize sz = ifs.tellg();
    if (sz <= 0) return false;
    ifs.seekg(0, std::ios::beg);
    out.raw.resize(static_cast<size_t>(sz));
    if (!ifs.read(reinterpret_cast<char*>(out.raw.data()), sz)) return false;

    if (out.raw.size() < sizeof(IMAGE_DOS_HEADER)) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(out.raw.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) return false;
    const size_t ntOff = static_cast<size_t>(dos->e_lfanew);
    if (ntOff + sizeof(IMAGE_NT_HEADERS64) > out.raw.size()) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(out.raw.data() + ntOff);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        return false;
    }
    const uint16_t count = nt->FileHeader.NumberOfSections;
    const size_t secOff = ntOff + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) +
                          nt->FileHeader.SizeOfOptionalHeader;
    if (secOff + static_cast<size_t>(count) * sizeof(IMAGE_SECTION_HEADER) > out.raw.size()) return false;
    const auto* secs = reinterpret_cast<const IMAGE_SECTION_HEADER*>(out.raw.data() + secOff);

    out.sections.clear();
    out.sections.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        const auto& s = secs[i];
        SectionInfo info;
        info.va = s.VirtualAddress;
        info.vsize = s.Misc.VirtualSize;
        info.rawPtr = s.PointerToRawData;
        info.rawSize = s.SizeOfRawData;
        out.sections.push_back(info);
        if (std::memcmp(s.Name, ".text", 5) == 0) {
            out.textRva = s.VirtualAddress;
            out.textPtr = s.PointerToRawData;
            out.textSize = std::min<uint32_t>(s.SizeOfRawData,
                static_cast<uint32_t>(out.raw.size() > s.PointerToRawData
                    ? out.raw.size() - s.PointerToRawData : 0));
        }
    }
    return out.textSize >= 16 && static_cast<uint64_t>(out.textPtr) + out.textSize <= out.raw.size();
}

std::vector<uint32_t> ScanAll(const PeModule& mod, const std::string& sig)
{
    const auto toks = TokenizeSig(sig);
    std::vector<uint8_t> bytes, mask;
    if (!SigToBytes(toks, bytes, mask)) return {};

    std::vector<uint32_t> hits;
    const size_t n = toks.size();
    const size_t textSize = mod.textSize;
    if (n == 0 || textSize < n) return hits;
    const char* text = reinterpret_cast<const char*>(mod.raw.data() + mod.textPtr);
    const std::string_view view(text, textSize);

    size_t prefixLen = 0;
    std::string prefix;
    while (prefixLen < n && mask[prefixLen]) {
        prefix.push_back(static_cast<char>(bytes[prefixLen]));
        ++prefixLen;
    }

    if (prefixLen == 0) {
        for (size_t pos = 0; pos + n <= textSize; ++pos) {
            bool ok = true;
            for (size_t j = 0; j < n; ++j) {
                if (mask[j] && static_cast<uint8_t>(text[pos + j]) != bytes[j]) {
                    ok = false;
                    break;
                }
            }
            if (ok) hits.push_back(mod.textRva + static_cast<uint32_t>(pos));
        }
        return hits;
    }

    size_t pos = 0;
    while (pos + n <= textSize) {
        const size_t found = view.find(prefix, pos);
        if (found == std::string_view::npos || found + n > textSize) break;
        bool ok = true;
        for (size_t j = prefixLen; j < n; ++j) {
            if (mask[j] && static_cast<uint8_t>(text[found + j]) != bytes[j]) {
                ok = false;
                break;
            }
        }
        if (ok) hits.push_back(mod.textRva + static_cast<uint32_t>(found));
        pos = found + 1;
    }
    return hits;
}

std::string RelaxSig(const std::string& sig)
{
    const auto src = TokenizeSig(sig);
    if (src.empty()) return sig;
    std::vector<std::string> out;
    out.reserve(src.size());
    const size_t n = src.size();
    size_t i = 0;
    auto isOp = [](const std::string& t) {
        return t == "8B" || t == "8D" || t == "89" || t == "8A" || t == "8F" || t == "03" || t == "2B";
    };
    while (i < n) {
        const std::string& t = src[i];
        if ((t == "E8" || t == "E9") && i + 4 < n) {
            out.push_back(t);
            out.insert(out.end(), 4, "??");
            i += 5;
            continue;
        }
        if ((t == "48" || t == "4C") && i + 6 < n) {
            const std::string& op = src[i + 1];
            const std::string& mod = src[i + 2];
            if (isOp(op) && mod.size() == 2 && IsHexChar(mod[0]) && IsHexChar(mod[1]) &&
                ((HexVal(mod[0]) << 4 | HexVal(mod[1])) & 0xC7) == 0x05) {
                out.push_back(t);
                out.push_back(op);
                out.push_back(mod);
                out.insert(out.end(), 4, "??");
                i += 7;
                continue;
            }
        }
        if (isOp(t) && i + 5 < n) {
            const std::string& mod = src[i + 1];
            if (mod.size() == 2 && IsHexChar(mod[0]) && IsHexChar(mod[1]) &&
                ((HexVal(mod[0]) << 4 | HexVal(mod[1])) & 0xC7) == 0x05) {
                out.push_back(t);
                out.push_back(mod);
                out.insert(out.end(), 4, "??");
                i += 6;
                continue;
            }
        }
        if (t == "FF" && i + 5 < n && (src[i + 1] == "15" || src[i + 1] == "25")) {
            out.push_back("FF");
            out.push_back(src[i + 1]);
            out.insert(out.end(), 4, "??");
            i += 6;
            continue;
        }
        out.push_back(t);
        ++i;
    }
    std::string result;
    for (size_t k = 0; k < out.size(); ++k) {
        if (k) result.push_back(' ');
        result += out[k];
    }
    return result;
}

bool ContainsBytes(const std::vector<uint8_t>& data, const uint8_t* pat, size_t patLen)
{
    if (patLen == 0 || data.size() < patLen) return false;
    return std::search(data.begin(), data.end(), pat, pat + patLen) != data.end();
}

std::vector<uint32_t> FilterHits(const PeModule& mod,
                                 const std::string& name,
                                 const std::vector<uint32_t>& hits)
{
    if (name != "CUtlMemoryGrow" || hits.empty()) return hits;
    static const uint8_t kShift[4] = { 0x48, 0xC1, 0xE2, 0x02 };
    static const uint8_t kMov[6] = { 0x41, 0xB9, 0x04, 0x00, 0x00, 0x00 };
    std::vector<uint32_t> filtered;
    for (uint32_t h : hits) {
        const auto body = mod.ReadRva(h, 0x140);
        if (ContainsBytes(body, kShift, sizeof(kShift)) &&
            ContainsBytes(body, kMov, sizeof(kMov))) {
            filtered.push_back(h);
        }
    }
    return filtered.empty() ? hits : filtered;
}

bool ParseHexU32(const std::string& text, uint32_t& out)
{
    if (text.empty()) return false;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(text.c_str(), &end, 16);
    if (end == text.c_str() || (end && *end != '\0') || v > 0xFFFFFFFFull) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

bool ParsePatternEntries(const std::string& body, std::vector<PatternEntry>& out)
{
    try {
        const auto tbl = toml::parse(body);
        for (const auto& [key, val] : tbl) {
            if (!val.is_table()) continue;
            const auto& sub = *val.as_table();
            const auto name = sub["name"].value<std::string>();
            if (!name) continue;
            PatternEntry e;
            e.name = *name;
            if (const auto rvaStr = sub["rva"].value<std::string>()) {
                uint32_t rva = 0;
                if (ParseHexU32(*rvaStr, rva)) e.rva = rva;
            }
            if (const auto sig = sub["sig"].value<std::string>()) e.sig = *sig;
            out.push_back(std::move(e));
        }
        return !out.empty();
    } catch (const toml::parse_error&) {
        return false;
    }
}

bool CoversRequired(const std::vector<PatternEntry>& entries, const std::vector<const char*>& required)
{
    for (const char* req : required) {
        bool found = false;
        for (const auto& e : entries) {
            if (e.name == req) {
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

std::string ReadFileText(const fs::path& path)
{
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return {};
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

bool WriteFileText(const fs::path& path, const std::string& text)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(text.data(), static_cast<std::streamsize>(text.size()));
    return ofs.good();
}

bool IEquals(const std::string& a, const std::string& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

std::string FindPatternBaseline(const fs::path& dir,
                                const std::string& currentFileName,
                                const std::vector<const char*>& required)
{
    std::error_code ec;
    const fs::path baseline = dir / "_baseline.toml";
    std::vector<fs::path> candidates;
    if (fs::exists(baseline, ec)) candidates.push_back(baseline);
    if (fs::exists(dir, ec)) {
        std::vector<fs::path> others;
        for (const auto& item : fs::directory_iterator(dir, ec)) {
            if (!item.is_regular_file()) continue;
            const auto p = item.path();
            if (p.extension() != ".toml") continue;
            if (IEquals(p.filename().string(), "_baseline.toml")) continue;
            if (IEquals(p.filename().string(), currentFileName)) continue;
            others.push_back(p);
        }
        std::sort(others.begin(), others.end(), [](const fs::path& a, const fs::path& b) {
            std::error_code ea, eb;
            return fs::last_write_time(a, ea) > fs::last_write_time(b, eb);
        });
        candidates.insert(candidates.end(), others.begin(), others.end());
    }
    for (const auto& path : candidates) {
        const std::string text = ReadFileText(path);
        if (text.empty()) continue;
        std::vector<PatternEntry> entries;
        if (ParsePatternEntries(text, entries) && CoversRequired(entries, required)) {
            return text;
        }
    }
    return {};
}

void CleanupTomlDir(const fs::path& dir, const std::vector<std::string>& keep)
{
    std::error_code ec;
    if (!fs::exists(dir, ec)) return;
    size_t removed = 0;
    for (const auto& item : fs::directory_iterator(dir, ec)) {
        if (!item.is_regular_file()) continue;
        const auto p = item.path();
        if (p.extension() != ".toml") continue;
        const std::string fname = p.filename().string();
        bool keepIt = false;
        for (const auto& k : keep) {
            if (IEquals(fname, k)) {
                keepIt = true;
                break;
            }
        }
        if (!keepIt) {
            std::error_code rmEc;
            if (fs::remove(p, rmEc)) ++removed;
        }
    }
    if (removed) {
        LOG_INFO("SignatureUpdater: removed {} stale cache file(s) in {}", removed, dir.string());
    }
}

std::string MakeKeyString(const std::string& name)
{
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0')
        << Fnv1aHash(name.c_str());
    return oss.str();
}

std::string MakeRvaString(uint32_t rva)
{
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex << rva;
    return oss.str();
}

std::string MakeSigString(const std::vector<uint8_t>& data)
{
    std::ostringstream oss;
    for (size_t i = 0; i < data.size(); ++i) {
        if (i) oss << ' ';
        oss << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
            << static_cast<unsigned>(data[i]);
    }
    return oss.str();
}

bool RelocatePattern(const PeModule& mod,
                     const std::vector<PatternEntry>& base,
                     const std::vector<const char*>& required,
                     const std::string& component,
                     const std::string& sha,
                     std::string& outToml)
{
    const size_t count = base.size();
    std::vector<std::vector<uint32_t>> hits(count);
    std::vector<bool> resolved(count, false);
    std::vector<uint32_t> resolvedRva(count, 0);
    std::vector<std::pair<uint32_t, uint32_t>> anchors;
    std::vector<size_t> pending;

    for (size_t i = 0; i < count; ++i) {
        if (!base[i].sig.empty()) hits[i] = ScanAll(mod, base[i].sig);
        if (hits[i].size() == 1 && mod.InText(hits[i][0])) {
            resolved[i] = true;
            resolvedRva[i] = hits[i][0];
            anchors.emplace_back(base[i].rva, hits[i][0]);
        } else {
            pending.push_back(i);
        }
    }

    auto predict = [&](uint32_t oldRva, uint32_t& out) -> bool {
        if (anchors.empty()) return false;
        int64_t bestDiff = INT64_MAX;
        int64_t delta = 0;
        for (const auto& a : anchors) {
            const int64_t diff = std::llabs(static_cast<int64_t>(a.first) - static_cast<int64_t>(oldRva));
            if (diff < bestDiff) {
                bestDiff = diff;
                delta = static_cast<int64_t>(a.second) - static_cast<int64_t>(a.first);
            }
        }
        const int64_t predicted = static_cast<int64_t>(oldRva) + delta;
        if (predicted < 0) return false;
        out = static_cast<uint32_t>(predicted);
        return true;
    };

    auto choose = [](const std::vector<uint32_t>& candidates,
                     bool hasPred, uint32_t pred, uint32_t& out) -> bool {
        if (candidates.empty()) return false;
        if (hasPred) {
            uint32_t best = candidates[0];
            uint32_t bestDist = static_cast<uint32_t>(std::abs(static_cast<int64_t>(best) - pred));
            for (size_t k = 1; k < candidates.size(); ++k) {
                const uint32_t d = static_cast<uint32_t>(std::abs(static_cast<int64_t>(candidates[k]) - pred));
                if (d < bestDist) {
                    bestDist = d;
                    best = candidates[k];
                }
            }
            if (bestDist > 0x80000) return false;
            out = best;
            return true;
        }
        if (candidates.size() == 1) {
            out = candidates[0];
            return true;
        }
        return false;
    };

    bool progress = true;
    while (progress) {
        progress = false;
        std::vector<size_t> remain;
        for (size_t idx : pending) {
            if (resolved[idx]) continue;
            uint32_t pred = 0;
            const bool hasPred = predict(base[idx].rva, pred);
            uint32_t chosen = 0;
            bool ok = false;
            const auto filtered = FilterHits(mod, base[idx].name, hits[idx]);
            ok = choose(filtered, hasPred, pred, chosen);
            if (!ok) {
                const std::string relaxed = RelaxSig(base[idx].sig);
                if (relaxed != base[idx].sig) {
                    const auto relaxedHits = FilterHits(mod, base[idx].name, ScanAll(mod, relaxed));
                    ok = choose(relaxedHits, hasPred, pred, chosen);
                }
            }
            if (ok && mod.InText(chosen)) {
                resolved[idx] = true;
                resolvedRva[idx] = chosen;
                anchors.emplace_back(base[idx].rva, chosen);
                progress = true;
            } else {
                remain.push_back(idx);
            }
        }
        pending.swap(remain);
    }

    std::unordered_map<std::string, size_t> byName;
    for (size_t i = 0; i < count; ++i) byName[base[i].name] = i;
    for (const char* req : required) {
        const auto it = byName.find(req);
        if (it == byName.end() || !resolved[it->second]) {
            LOG_WARN("SignatureUpdater: failed to relocate '{}' for {}", req, component);
            return false;
        }
    }

    std::ostringstream toml;
    toml << "# OpenSteamTool signature cache for " << component << "\n";
    toml << "# " << component << " sha256 = " << sha << "\n\n";
    for (size_t i = 0; i < count; ++i) {
        if (!resolved[i]) continue;
        const auto toks = TokenizeSig(base[i].sig);
        const size_t n = std::max<size_t>(toks.size(), 16);
        const auto data = mod.ReadRva(resolvedRva[i], n);
        if (data.size() < n) {
            LOG_WARN("SignatureUpdater: short read for '{}' at 0x{:X}", base[i].name, resolvedRva[i]);
            return false;
        }
        toml << "[" << MakeKeyString(base[i].name) << "]\n";
        toml << "name = \"" << base[i].name << "\"\n";
        toml << "rva = \"" << MakeRvaString(resolvedRva[i]) << "\"\n";
        toml << "sig = \"" << MakeSigString(data) << "\"\n\n";
    }
    outToml = toml.str();
    return true;
}

bool IpcComplete(const std::string& text)
{
    try {
        const auto tbl = toml::parse(text);
        for (const auto& req : kIpcRequirements) {
            const auto* itf = tbl[req.iface].as_table();
            if (!itf) return false;
            const auto* method = (*itf)[req.method].as_table();
            if (!method) return false;
            if (!method->operator[](std::string("funcHash")).value<std::string>()) return false;
        }
        return true;
    } catch (const toml::parse_error&) {
        return false;
    }
}

std::string FindIpcBaseline(const fs::path& dir)
{
    std::error_code ec;
    const fs::path baseline = dir / "_baseline.toml";
    std::vector<fs::path> candidates;
    if (fs::exists(baseline, ec)) candidates.push_back(baseline);
    if (fs::exists(dir, ec)) {
        std::vector<fs::path> others;
        for (const auto& item : fs::directory_iterator(dir, ec)) {
            if (!item.is_regular_file()) continue;
            const auto p = item.path();
            if (p.extension() != ".toml") continue;
            if (IEquals(p.filename().string(), "_baseline.toml")) continue;
            others.push_back(p);
        }
        std::sort(others.begin(), others.end(), [](const fs::path& a, const fs::path& b) {
            std::error_code ea, eb;
            return fs::last_write_time(a, ea) > fs::last_write_time(b, eb);
        });
        candidates.insert(candidates.end(), others.begin(), others.end());
    }
    for (const auto& path : candidates) {
        const std::string text = ReadFileText(path);
        if (IpcComplete(text)) return text;
    }
    return {};
}

std::string RewriteIpcHeader(const std::string& source, const std::string& sha)
{
    std::ostringstream out;
    out << "# Auto-generated by OpenSteamTool\n";
    out << "# steamclient64.dll sha256 = " << sha << "\n\n";
    std::istringstream in(source);
    std::string line;
    bool started = false;
    while (std::getline(in, line)) {
        if (line.rfind("# Auto-generated", 0) == 0) continue;
        if (line.rfind("# steamclient64.dll sha256 =", 0) == 0) continue;
        if (!started && line.empty()) continue;
        started = true;
        out << line << "\n";
    }
    return out.str();
}

} // namespace

bool GeneratePattern(const std::string& dllPath,
                     const std::string& component,
                     const std::string& sha256,
                     std::string& outBody)
{
    const auto& required = RequiredFunctions(component);
    if (required.empty()) return false;

    PeModule mod;
    if (!LoadPeModule(dllPath, mod)) {
        LOG_WARN("SignatureUpdater: could not open/parse {} for {}", dllPath, component);
        return false;
    }

    const fs::path steamRoot = fs::path(dllPath).parent_path();
    const fs::path dir = steamRoot / "opensteamtool" / "pattern" / component;
    const std::string fileName = sha256 + ".toml";

    std::string baseline = FindPatternBaseline(dir, fileName, required);
    bool fromDisk = !baseline.empty();
    if (!fromDisk) {
        if (component == "steamclient") baseline = SignatureUpdaterBaseline::kSteamClientPattern;
        else if (component == "steamui") baseline = SignatureUpdaterBaseline::kSteamUiPattern;
    }

    std::vector<PatternEntry> entries;
    if (!ParsePatternEntries(baseline, entries) || !CoversRequired(entries, required)) {
        LOG_WARN("SignatureUpdater: no complete baseline signatures for {}", component);
        return false;
    }

    std::string body;
    if (!RelocatePattern(mod, entries, required, component, sha256, body)) {
        LOG_WARN("SignatureUpdater: relocation failed for {}", component);
        return false;
    }

    if (!WriteFileText(dir / fileName, body)) {
        LOG_WARN("SignatureUpdater: failed to write {}", (dir / fileName).string());
    }
    WriteFileText(dir / "_baseline.toml", body);
    CleanupTomlDir(dir, { fileName, "_baseline.toml" });
    LOG_INFO("SignatureUpdater: relocated {} entries for {} from {} baseline",
             required.size(), component, fromDisk ? "disk" : "embedded");
    outBody = std::move(body);
    return true;
}

bool GenerateIpc(const std::string& steamclientPath,
                 const std::string& sha256,
                 std::string& outBody)
{
    const fs::path steamRoot = fs::path(steamclientPath).parent_path();
    const fs::path dir = steamRoot / "opensteamtool" / "ipc" / "steamclient";
    const std::string fileName = sha256 + ".toml";

    std::string baseline = FindIpcBaseline(dir);
    bool fromDisk = !baseline.empty();
    if (!fromDisk) baseline = SignatureUpdaterBaseline::kIpcSpec;
    if (!IpcComplete(baseline)) {
        LOG_WARN("SignatureUpdater: no complete IPC baseline");
        return false;
    }

    std::string body = RewriteIpcHeader(baseline, sha256);
    if (!IpcComplete(body)) {
        LOG_WARN("SignatureUpdater: generated IPC spec is invalid");
        return false;
    }

    if (!WriteFileText(dir / fileName, body)) {
        LOG_WARN("SignatureUpdater: failed to write {}", (dir / fileName).string());
    }
    WriteFileText(dir / "_baseline.toml", body);
    CleanupTomlDir(dir, { fileName, "_baseline.toml" });
    LOG_INFO("SignatureUpdater: generated IPC spec for {} from {} baseline",
             sha256, fromDisk ? "disk" : "embedded");
    outBody = std::move(body);
    return true;
}

bool IsPatternComplete(const std::string& body, const std::string& component)
{
    const auto& required = RequiredFunctions(component);
    if (required.empty()) return false;
    std::vector<PatternEntry> entries;
    return ParsePatternEntries(body, entries) && CoversRequired(entries, required);
}

bool IsIpcComplete(const std::string& body)
{
    return IpcComplete(body);
}

} // namespace SignatureUpdater
