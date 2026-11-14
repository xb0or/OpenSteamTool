// version.dll HiJack Project - Dynamic Wrapper + OpenSteamTool loader.
//
// Steam.exe (current builds, e.g. 10.52.09.55) imports VerQueryValueW from
// VERSION.dll but NOT dwmapi.dll / xinput1_4.dll, so the classic dwmapi
// proxy never triggers. VERSION.dll is not a KnownDLL, which means the
// loader picks this DLL up from the Steam root directory first.
//
// All real exports are forwarded to %SystemRoot%\System32\version.dll;
// OpenSteamTool.dll is only loaded when the host process is steam.exe.
#include <windows.h>
#include <cstring>
#include <string>

// ─── 1. Real version.dll function pointers ───────────────────────
static HMODULE g_hRealVersion = nullptr;

static DWORD(WINAPI* o_GetFileVersionInfoSizeA)(LPCSTR, LPDWORD);
static DWORD(WINAPI* o_GetFileVersionInfoSizeW)(LPCWSTR, LPDWORD);
static DWORD(WINAPI* o_GetFileVersionInfoSizeExA)(DWORD, LPCSTR, LPDWORD);
static DWORD(WINAPI* o_GetFileVersionInfoSizeExW)(DWORD, LPCWSTR, LPDWORD);
static BOOL(WINAPI* o_GetFileVersionInfoA)(LPCSTR, DWORD, DWORD, LPVOID);
static BOOL(WINAPI* o_GetFileVersionInfoW)(LPCWSTR, DWORD, DWORD, LPVOID);
static BOOL(WINAPI* o_GetFileVersionInfoExA)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
static BOOL(WINAPI* o_GetFileVersionInfoExW)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
static BOOL(WINAPI* o_GetFileVersionInfoByHandle)(HANDLE, DWORD, DWORD, LPVOID);
static BOOL(WINAPI* o_VerQueryValueA)(LPCVOID, LPCSTR, LPVOID*, PUINT);
static BOOL(WINAPI* o_VerQueryValueW)(LPCVOID, LPCWSTR, LPVOID*, PUINT);
static DWORD(WINAPI* o_VerFindFileA)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT, LPSTR, PUINT);
static DWORD(WINAPI* o_VerFindFileW)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT, LPWSTR, PUINT);
static DWORD(WINAPI* o_VerInstallFileA)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT);
static DWORD(WINAPI* o_VerInstallFileW)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT);
static DWORD(WINAPI* o_VerLanguageNameA)(DWORD, LPSTR, DWORD);
static DWORD(WINAPI* o_VerLanguageNameW)(DWORD, LPWSTR, DWORD);

// ─── 2. Bind to the real System32 version.dll ────────────────────
void LoadRealVersion() {
    if (g_hRealVersion) return;

    char sysDir[MAX_PATH];
    GetSystemDirectoryA(sysDir, MAX_PATH);
    std::string realPath = std::string(sysDir) + "\\version.dll";

    g_hRealVersion = LoadLibraryA(realPath.c_str());
    if (g_hRealVersion) {
        o_GetFileVersionInfoSizeA    = (DWORD(WINAPI*)(LPCSTR, LPDWORD))GetProcAddress(g_hRealVersion, "GetFileVersionInfoSizeA");
        o_GetFileVersionInfoSizeW    = (DWORD(WINAPI*)(LPCWSTR, LPDWORD))GetProcAddress(g_hRealVersion, "GetFileVersionInfoSizeW");
        o_GetFileVersionInfoSizeExA  = (DWORD(WINAPI*)(DWORD, LPCSTR, LPDWORD))GetProcAddress(g_hRealVersion, "GetFileVersionInfoSizeExA");
        o_GetFileVersionInfoSizeExW  = (DWORD(WINAPI*)(DWORD, LPCWSTR, LPDWORD))GetProcAddress(g_hRealVersion, "GetFileVersionInfoSizeExW");
        o_GetFileVersionInfoA        = (BOOL(WINAPI*)(LPCSTR, DWORD, DWORD, LPVOID))GetProcAddress(g_hRealVersion, "GetFileVersionInfoA");
        o_GetFileVersionInfoW        = (BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID))GetProcAddress(g_hRealVersion, "GetFileVersionInfoW");
        o_GetFileVersionInfoExA      = (BOOL(WINAPI*)(DWORD, LPCSTR, DWORD, DWORD, LPVOID))GetProcAddress(g_hRealVersion, "GetFileVersionInfoExA");
        o_GetFileVersionInfoExW      = (BOOL(WINAPI*)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID))GetProcAddress(g_hRealVersion, "GetFileVersionInfoExW");
        o_GetFileVersionInfoByHandle = (BOOL(WINAPI*)(HANDLE, DWORD, DWORD, LPVOID))GetProcAddress(g_hRealVersion, "GetFileVersionInfoByHandle");
        o_VerQueryValueA             = (BOOL(WINAPI*)(LPCVOID, LPCSTR, LPVOID*, PUINT))GetProcAddress(g_hRealVersion, "VerQueryValueA");
        o_VerQueryValueW             = (BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT))GetProcAddress(g_hRealVersion, "VerQueryValueW");
        o_VerFindFileA               = (DWORD(WINAPI*)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT, LPSTR, PUINT))GetProcAddress(g_hRealVersion, "VerFindFileA");
        o_VerFindFileW               = (DWORD(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT, LPWSTR, PUINT))GetProcAddress(g_hRealVersion, "VerFindFileW");
        o_VerInstallFileA            = (DWORD(WINAPI*)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT))GetProcAddress(g_hRealVersion, "VerInstallFileA");
        o_VerInstallFileW            = (DWORD(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT))GetProcAddress(g_hRealVersion, "VerInstallFileW");
        o_VerLanguageNameA           = (DWORD(WINAPI*)(DWORD, LPSTR, DWORD))GetProcAddress(g_hRealVersion, "VerLanguageNameA");
        o_VerLanguageNameW           = (DWORD(WINAPI*)(DWORD, LPWSTR, DWORD))GetProcAddress(g_hRealVersion, "VerLanguageNameW");
    }
}

// ─── 3. Native exports (forward to the real version.dll) ─────────
extern "C" {
    DWORD WINAPI GetFileVersionInfoSizeA(LPCSTR lptstrFilename, LPDWORD lpdwHandle) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_GetFileVersionInfoSizeA ? o_GetFileVersionInfoSizeA(lptstrFilename, lpdwHandle) : 0;
    }
    DWORD WINAPI GetFileVersionInfoSizeW(LPCWSTR lptstrFilename, LPDWORD lpdwHandle) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_GetFileVersionInfoSizeW ? o_GetFileVersionInfoSizeW(lptstrFilename, lpdwHandle) : 0;
    }
    DWORD WINAPI GetFileVersionInfoSizeExA(DWORD dwFlags, LPCSTR lptstrFilename, LPDWORD lpdwHandle) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_GetFileVersionInfoSizeExA ? o_GetFileVersionInfoSizeExA(dwFlags, lptstrFilename, lpdwHandle) : 0;
    }
    DWORD WINAPI GetFileVersionInfoSizeExW(DWORD dwFlags, LPCWSTR lptstrFilename, LPDWORD lpdwHandle) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_GetFileVersionInfoSizeExW ? o_GetFileVersionInfoSizeExW(dwFlags, lptstrFilename, lpdwHandle) : 0;
    }
    BOOL WINAPI GetFileVersionInfoA(LPCSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_GetFileVersionInfoA ? o_GetFileVersionInfoA(lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
    }
    BOOL WINAPI GetFileVersionInfoW(LPCWSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_GetFileVersionInfoW ? o_GetFileVersionInfoW(lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
    }
    BOOL WINAPI GetFileVersionInfoExA(DWORD dwFlags, LPCSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_GetFileVersionInfoExA ? o_GetFileVersionInfoExA(dwFlags, lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
    }
    BOOL WINAPI GetFileVersionInfoExW(DWORD dwFlags, LPCWSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_GetFileVersionInfoExW ? o_GetFileVersionInfoExW(dwFlags, lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
    }
    BOOL WINAPI GetFileVersionInfoByHandle(HANDLE hFile, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_GetFileVersionInfoByHandle ? o_GetFileVersionInfoByHandle(hFile, dwHandle, dwLen, lpData) : FALSE;
    }
    BOOL WINAPI VerQueryValueA(LPCVOID pBlock, LPCSTR lpSubBlock, LPVOID* lplpBuffer, PUINT puLen) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_VerQueryValueA ? o_VerQueryValueA(pBlock, lpSubBlock, lplpBuffer, puLen) : FALSE;
    }
    BOOL WINAPI VerQueryValueW(LPCVOID pBlock, LPCWSTR lpSubBlock, LPVOID* lplpBuffer, PUINT puLen) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_VerQueryValueW ? o_VerQueryValueW(pBlock, lpSubBlock, lplpBuffer, puLen) : FALSE;
    }
    DWORD WINAPI VerFindFileA(DWORD dwFlags, LPCSTR szFileName, LPCSTR szWinDir, LPCSTR szAppDir, LPSTR szCurDir, PUINT lpuCurDirLen, LPSTR szDestDir, PUINT lpuDestDirLen) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_VerFindFileA ? o_VerFindFileA(dwFlags, szFileName, szWinDir, szAppDir, szCurDir, lpuCurDirLen, szDestDir, lpuDestDirLen) : 0;
    }
    DWORD WINAPI VerFindFileW(DWORD dwFlags, LPCWSTR szFileName, LPCWSTR szWinDir, LPCWSTR szAppDir, LPWSTR szCurDir, PUINT lpuCurDirLen, LPWSTR szDestDir, PUINT lpuDestDirLen) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_VerFindFileW ? o_VerFindFileW(dwFlags, szFileName, szWinDir, szAppDir, szCurDir, lpuCurDirLen, szDestDir, lpuDestDirLen) : 0;
    }
    DWORD WINAPI VerInstallFileA(DWORD uFlags, LPCSTR szSrcFileName, LPCSTR szDestFileName, LPCSTR szSrcDir, LPCSTR szDestDir, LPCSTR szCurDir, LPSTR szTmpFile, PUINT lpuTmpFileLen) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_VerInstallFileA ? o_VerInstallFileA(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, lpuTmpFileLen) : 0;
    }
    DWORD WINAPI VerInstallFileW(DWORD uFlags, LPCWSTR szSrcFileName, LPCWSTR szDestFileName, LPCWSTR szSrcDir, LPCWSTR szDestDir, LPCWSTR szCurDir, LPWSTR szTmpFile, PUINT lpuTmpFileLen) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_VerInstallFileW ? o_VerInstallFileW(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, lpuTmpFileLen) : 0;
    }
    DWORD WINAPI VerLanguageNameA(DWORD wLang, LPSTR szLang, DWORD cchLang) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_VerLanguageNameA ? o_VerLanguageNameA(wLang, szLang, cchLang) : 0;
    }
    DWORD WINAPI VerLanguageNameW(DWORD wLang, LPWSTR szLang, DWORD cchLang) {
        if (!g_hRealVersion) LoadRealVersion();
        return o_VerLanguageNameW ? o_VerLanguageNameW(wLang, szLang, cchLang) : 0;
    }
}

// ─── 4. OpenSteamTool injection ───────────────────────────────────
// Only inject when the host process is steam.exe (case-insensitive).
// LoadLibraryA guarantees OpenSteamTool.dll's DllMain runs at most once
// per process, so multiple hijack DLLs can call this safely.
BOOL OpenSteamToolLoad() {
    char exePath[MAX_PATH];
    if (GetModuleFileNameA(NULL, exePath, MAX_PATH)) {
        const char* exeName = strrchr(exePath, '\\');
        exeName = exeName ? exeName + 1 : exePath;
        if (_stricmp(exeName, "steam.exe") != 0)
            return TRUE;   // not Steam — let the proxy load, but don't inject
    }
    return LoadLibraryA("OpenSteamTool.dll") != NULL;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD dwReason, PVOID pvReserved) {
    switch (dwReason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);
        LoadRealVersion();
        if (!OpenSteamToolLoad())
            return FALSE;
        break;
    }
    return TRUE;
}
