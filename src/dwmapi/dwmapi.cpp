#include <windows.h>
#include <cstring>

static HMODULE g_realDwm = nullptr;

static HMODULE RealDwm() {
    if (g_realDwm) return g_realDwm;
    char dir[MAX_PATH];
    UINT len = GetSystemDirectoryA(dir, MAX_PATH);
    if (!len || len >= MAX_PATH) return nullptr;
    char path[MAX_PATH + 32];
    lstrcpyA(path, dir);
    lstrcatA(path, "\\dwmapi.dll");
    g_realDwm = LoadLibraryExA(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!g_realDwm) g_realDwm = LoadLibraryA(path);
    return g_realDwm;
}

template <typename T>
static T ResolveDwm(const char* name) {
    HMODULE h = RealDwm();
    return h ? reinterpret_cast<T>(GetProcAddress(h, name)) : nullptr;
}

#define DWM_FWD_HRESULT(name, params, args) \
extern "C" HRESULT WINAPI name params { \
    using Fn = HRESULT (WINAPI*) params; \
    static Fn fn = nullptr; \
    if (!fn) fn = ResolveDwm<Fn>(#name); \
    return fn ? fn args : E_NOTIMPL; \
}

DWM_FWD_HRESULT(DllCanUnloadNow, (), ())

extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    using Fn = HRESULT (WINAPI*)(REFCLSID, REFIID, LPVOID*);
    static Fn fn = nullptr;
    if (!fn) fn = ResolveDwm<Fn>("DllGetClassObject");
    return fn ? fn(rclsid, riid, ppv) : E_NOTIMPL;
}

DWM_FWD_HRESULT(DwmEnableBlurBehindWindow, (HWND hwnd, const void* pBlurBehind), (hwnd, pBlurBehind))
DWM_FWD_HRESULT(DwmEnableComposition, (UINT uCompositionAction), (uCompositionAction))
DWM_FWD_HRESULT(DwmEnableMMCSS, (BOOL fEnableMMCSS), (fEnableMMCSS))
DWM_FWD_HRESULT(DwmExtendFrameIntoClientArea, (HWND hwnd, const void* pMarInset), (hwnd, pMarInset))
DWM_FWD_HRESULT(DwmFlush, (), ())
DWM_FWD_HRESULT(DwmGetColorizationColor, (DWORD* pcrColorization, BOOL* pfOpaqueBlend), (pcrColorization, pfOpaqueBlend))
DWM_FWD_HRESULT(DwmGetCompositionTimingInfo, (HWND hwnd, void* pTimingInfo), (hwnd, pTimingInfo))
DWM_FWD_HRESULT(DwmGetWindowAttribute, (HWND hwnd, DWORD dwAttribute, PVOID pvAttribute, DWORD cbAttribute), (hwnd, dwAttribute, pvAttribute, cbAttribute))
DWM_FWD_HRESULT(DwmInvalidateIconicBitmaps, (HWND hwnd), (hwnd))
DWM_FWD_HRESULT(DwmIsCompositionEnabled, (BOOL* pfEnabled), (pfEnabled))
DWM_FWD_HRESULT(DwmModifyPreviousDxFrameDuration, (HWND hwnd, INT cRefreshes, BOOL fRelative), (hwnd, cRefreshes, fRelative))
DWM_FWD_HRESULT(DwmQueryThumbnailSourceSize, (HANDLE hThumbnail, void* pSize), (hThumbnail, pSize))
DWM_FWD_HRESULT(DwmRegisterThumbnail, (HWND hwndDestination, HWND hwndSource, HANDLE* phThumbnailId), (hwndDestination, hwndSource, phThumbnailId))
DWM_FWD_HRESULT(DwmSetDxFrameDuration, (HWND hwnd, INT cRefreshes), (hwnd, cRefreshes))
DWM_FWD_HRESULT(DwmSetIconicLivePreviewBitmap, (HWND hwnd, HBITMAP hbmp, POINT* pptClient, DWORD dwSITFlags), (hwnd, hbmp, pptClient, dwSITFlags))
DWM_FWD_HRESULT(DwmSetIconicThumbnail, (HWND hwnd, HBITMAP hbmp, DWORD dwSITFlags), (hwnd, hbmp, dwSITFlags))
DWM_FWD_HRESULT(DwmSetPresentParameters, (HWND hwnd, const void* pPresentParams), (hwnd, pPresentParams))
DWM_FWD_HRESULT(DwmSetWindowAttribute, (HWND hwnd, DWORD dwAttribute, LPCVOID pvAttribute, DWORD cbAttribute), (hwnd, dwAttribute, pvAttribute, cbAttribute))
DWM_FWD_HRESULT(DwmUnregisterThumbnail, (HANDLE hThumbnailId), (hThumbnailId))
DWM_FWD_HRESULT(DwmUpdateThumbnailProperties, (HANDLE hThumbnailId, const void* ptnProperties), (hThumbnailId, ptnProperties))

extern "C" BOOL WINAPI DwmDefWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* plResult) {
    using Fn = BOOL (WINAPI*)(HWND, UINT, WPARAM, LPARAM, LRESULT*);
    static Fn fn = nullptr;
    if (!fn) fn = ResolveDwm<Fn>("DwmDefWindowProc");
    return fn ? fn(hwnd, msg, wParam, lParam, plResult) : FALSE;
}

extern "C" BOOL WINAPI DwmpDxgiIsThreadDesktopComposited() {
    using Fn = BOOL (WINAPI*)();
    static Fn fn = nullptr;
    if (!fn) fn = ResolveDwm<Fn>("DwmpDxgiIsThreadDesktopComposited");
    return fn ? fn() : FALSE;
}

#define DWM_STUB(name) extern "C" HRESULT WINAPI name() { return E_NOTIMPL; }

DWM_STUB(DwmAttachMilContent)
DWM_STUB(DwmDetachMilContent)
DWM_STUB(DwmGetGraphicsStreamClient)
DWM_STUB(DwmGetGraphicsStreamTransformHint)
DWM_STUB(DwmGetTransportAttributes)
DWM_STUB(DwmGetUnmetTabRequirements)
DWM_STUB(DwmRenderGesture)
DWM_STUB(DwmShowContact)
DWM_STUB(DwmTetherContact)
DWM_STUB(DwmTetherTextContact)
DWM_STUB(DwmTransitionOwnedWindow)
DWM_STUB(DwmpAllocateSecurityDescriptor)
DWM_STUB(DwmpDxGetWindowSharedSurface)
DWM_STUB(DwmpDxUpdateWindowSharedSurface)
DWM_STUB(DwmpEnableDDASupport)
DWM_STUB(DwmpFreeSecurityDescriptor)
DWM_STUB(DwmpGetColorizationParameters)
DWM_STUB(DwmpRenderFlick)
DWM_STUB(DwmpSetColorizationParameters)
DWM_STUB(DwmpUpdateProxyWindowForCapture)

#define DWM_ORDINAL_STUB(n) extern "C" INT_PTR WINAPI DwmOrdinalStub##n() { return 0; }

DWM_ORDINAL_STUB(103)
DWM_ORDINAL_STUB(104)
DWM_ORDINAL_STUB(105)
DWM_ORDINAL_STUB(106)
DWM_ORDINAL_STUB(107)
DWM_ORDINAL_STUB(108)
DWM_ORDINAL_STUB(109)
DWM_ORDINAL_STUB(110)
DWM_ORDINAL_STUB(112)
DWM_ORDINAL_STUB(113)
DWM_ORDINAL_STUB(114)
DWM_ORDINAL_STUB(124)
DWM_ORDINAL_STUB(132)
DWM_ORDINAL_STUB(138)
DWM_ORDINAL_STUB(139)
DWM_ORDINAL_STUB(140)
DWM_ORDINAL_STUB(141)
DWM_ORDINAL_STUB(142)
DWM_ORDINAL_STUB(144)
DWM_ORDINAL_STUB(145)
DWM_ORDINAL_STUB(146)
DWM_ORDINAL_STUB(147)
DWM_ORDINAL_STUB(148)
DWM_ORDINAL_STUB(150)
DWM_ORDINAL_STUB(151)
DWM_ORDINAL_STUB(152)
DWM_ORDINAL_STUB(153)
DWM_ORDINAL_STUB(154)
DWM_ORDINAL_STUB(155)
DWM_ORDINAL_STUB(157)
DWM_ORDINAL_STUB(158)
DWM_ORDINAL_STUB(159)
DWM_ORDINAL_STUB(160)
DWM_ORDINAL_STUB(161)
DWM_ORDINAL_STUB(162)
DWM_ORDINAL_STUB(163)
DWM_ORDINAL_STUB(164)
DWM_ORDINAL_STUB(165)
DWM_ORDINAL_STUB(166)
DWM_ORDINAL_STUB(167)
DWM_ORDINAL_STUB(168)
DWM_ORDINAL_STUB(169)
DWM_ORDINAL_STUB(170)
DWM_ORDINAL_STUB(171)
DWM_ORDINAL_STUB(172)
DWM_ORDINAL_STUB(173)
DWM_ORDINAL_STUB(174)
DWM_ORDINAL_STUB(175)
DWM_ORDINAL_STUB(176)
DWM_ORDINAL_STUB(177)
DWM_ORDINAL_STUB(178)
DWM_ORDINAL_STUB(179)
DWM_ORDINAL_STUB(180)
DWM_ORDINAL_STUB(181)
DWM_ORDINAL_STUB(182)
DWM_ORDINAL_STUB(184)
DWM_ORDINAL_STUB(185)
DWM_ORDINAL_STUB(186)
DWM_ORDINAL_STUB(187)

BOOL OpenSteamToolLoad()
{
    char exePath[MAX_PATH];
    if (GetModuleFileNameA(NULL, exePath, MAX_PATH))
    {
        const char* exeName = strrchr(exePath, '\\');
        exeName = exeName ? exeName + 1 : exePath;
        if (_stricmp(exeName, "steam.exe") != 0)
            return TRUE;
    }
    return LoadLibraryA("OpenSteamTool.dll") != NULL;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD dwReason, PVOID pvReserved)
{
    switch (dwReason)
    {
    case DLL_PROCESS_ATTACH:
        {
            DisableThreadLibraryCalls(hModule);
            if (!OpenSteamToolLoad())
                return FALSE;
            break;
        }
    case DLL_THREAD_ATTACH:
    case DLL_THREAD_DETACH:
    case DLL_PROCESS_DETACH:
        break;
    }
    return TRUE;
}
