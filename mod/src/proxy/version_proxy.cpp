#include "proxy/version_proxy.h"

#include <mutex>
#include <string>

namespace {

using Fn_GetFileVersionInfoA        = BOOL(WINAPI*)(LPCSTR, DWORD, DWORD, LPVOID);
using Fn_GetFileVersionInfoByHandle = int(WINAPI*)(int, LPCWSTR, int, int);
using Fn_GetFileVersionInfoExA      = BOOL(WINAPI*)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
using Fn_GetFileVersionInfoExW      = BOOL(WINAPI*)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
using Fn_GetFileVersionInfoSizeA    = DWORD(WINAPI*)(LPCSTR, LPDWORD);
using Fn_GetFileVersionInfoSizeExA  = DWORD(WINAPI*)(DWORD, LPCSTR, LPDWORD);
using Fn_GetFileVersionInfoSizeExW  = DWORD(WINAPI*)(DWORD, LPCWSTR, LPDWORD);
using Fn_GetFileVersionInfoSizeW    = DWORD(WINAPI*)(LPCWSTR, LPDWORD);
using Fn_GetFileVersionInfoW        = BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID);
using Fn_VerFindFileA               = DWORD(WINAPI*)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT, LPSTR, PUINT);
using Fn_VerFindFileW               = DWORD(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT, LPWSTR, PUINT);
using Fn_VerInstallFileA            = DWORD(WINAPI*)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT);
using Fn_VerInstallFileW            = DWORD(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT);
using Fn_VerLanguageNameA           = DWORD(WINAPI*)(DWORD, LPSTR, DWORD);
using Fn_VerLanguageNameW           = DWORD(WINAPI*)(DWORD, LPWSTR, DWORD);
using Fn_VerQueryValueA             = BOOL(WINAPI*)(LPCVOID, LPCSTR, LPVOID*, PUINT);
using Fn_VerQueryValueW             = BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT);

HMODULE g_realVersionDll = nullptr;
std::once_flag g_initFlag;

Fn_GetFileVersionInfoA        p_GetFileVersionInfoA        = nullptr;
Fn_GetFileVersionInfoByHandle p_GetFileVersionInfoByHandle = nullptr;
Fn_GetFileVersionInfoExA      p_GetFileVersionInfoExA      = nullptr;
Fn_GetFileVersionInfoExW      p_GetFileVersionInfoExW      = nullptr;
Fn_GetFileVersionInfoSizeA    p_GetFileVersionInfoSizeA    = nullptr;
Fn_GetFileVersionInfoSizeExA  p_GetFileVersionInfoSizeExA  = nullptr;
Fn_GetFileVersionInfoSizeExW  p_GetFileVersionInfoSizeExW  = nullptr;
Fn_GetFileVersionInfoSizeW    p_GetFileVersionInfoSizeW    = nullptr;
Fn_GetFileVersionInfoW        p_GetFileVersionInfoW        = nullptr;
Fn_VerFindFileA               p_VerFindFileA               = nullptr;
Fn_VerFindFileW               p_VerFindFileW               = nullptr;
Fn_VerInstallFileA            p_VerInstallFileA            = nullptr;
Fn_VerInstallFileW            p_VerInstallFileW            = nullptr;
Fn_VerLanguageNameA           p_VerLanguageNameA           = nullptr;
Fn_VerLanguageNameW           p_VerLanguageNameW           = nullptr;
Fn_VerQueryValueA             p_VerQueryValueA             = nullptr;
Fn_VerQueryValueW             p_VerQueryValueW             = nullptr;

template <typename T>
void ResolveProc(T& fn, const char* name) {
    if (g_realVersionDll) {
        fn = reinterpret_cast<T>(GetProcAddress(g_realVersionDll, name));
    }
}

void LoadRealVersionDllOnce() {
    wchar_t sysDir[MAX_PATH] = {};
    UINT len = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return;
    }

    std::wstring dllPath(sysDir, len);
    dllPath += L"\\version.dll";

    g_realVersionDll = LoadLibraryW(dllPath.c_str());
    if (!g_realVersionDll) {
        return;
    }

    ResolveProc(p_GetFileVersionInfoA,        "GetFileVersionInfoA");
    ResolveProc(p_GetFileVersionInfoByHandle, "GetFileVersionInfoByHandle");
    ResolveProc(p_GetFileVersionInfoExA,      "GetFileVersionInfoExA");
    ResolveProc(p_GetFileVersionInfoExW,      "GetFileVersionInfoExW");
    ResolveProc(p_GetFileVersionInfoSizeA,    "GetFileVersionInfoSizeA");
    ResolveProc(p_GetFileVersionInfoSizeExA,  "GetFileVersionInfoSizeExA");
    ResolveProc(p_GetFileVersionInfoSizeExW,  "GetFileVersionInfoSizeExW");
    ResolveProc(p_GetFileVersionInfoSizeW,    "GetFileVersionInfoSizeW");
    ResolveProc(p_GetFileVersionInfoW,        "GetFileVersionInfoW");
    ResolveProc(p_VerFindFileA,               "VerFindFileA");
    ResolveProc(p_VerFindFileW,               "VerFindFileW");
    ResolveProc(p_VerInstallFileA,            "VerInstallFileA");
    ResolveProc(p_VerInstallFileW,            "VerInstallFileW");
    ResolveProc(p_VerLanguageNameA,           "VerLanguageNameA");
    ResolveProc(p_VerLanguageNameW,           "VerLanguageNameW");
    ResolveProc(p_VerQueryValueA,             "VerQueryValueA");
    ResolveProc(p_VerQueryValueW,             "VerQueryValueW");
}

void EnsureLoaded() {
    std::call_once(g_initFlag, LoadRealVersionDllOnce);
}

} // namespace

namespace mbcoop::proxy {

bool InitializeVersionProxy() {
    EnsureLoaded();
    return g_realVersionDll != nullptr;
}

void ShutdownVersionProxy() {
    if (g_realVersionDll) {
        FreeLibrary(g_realVersionDll);
        g_realVersionDll = nullptr;
    }
}

} // namespace mbcoop::proxy

extern "C" {

BOOL WINAPI Proxy_GetFileVersionInfoA(LPCSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    EnsureLoaded();
    return p_GetFileVersionInfoA ? p_GetFileVersionInfoA(lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

int WINAPI Proxy_GetFileVersionInfoByHandle(int flags, LPCWSTR filename, int a3, int a4) {
    EnsureLoaded();
    return p_GetFileVersionInfoByHandle ? p_GetFileVersionInfoByHandle(flags, filename, a3, a4) : 0;
}

BOOL WINAPI Proxy_GetFileVersionInfoExA(DWORD dwFlags, LPCSTR lpwstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    EnsureLoaded();
    return p_GetFileVersionInfoExA ? p_GetFileVersionInfoExA(dwFlags, lpwstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

BOOL WINAPI Proxy_GetFileVersionInfoExW(DWORD dwFlags, LPCWSTR lpwstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    EnsureLoaded();
    return p_GetFileVersionInfoExW ? p_GetFileVersionInfoExW(dwFlags, lpwstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeA(LPCSTR lptstrFilename, LPDWORD lpdwHandle) {
    EnsureLoaded();
    return p_GetFileVersionInfoSizeA ? p_GetFileVersionInfoSizeA(lptstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeExA(DWORD dwFlags, LPCSTR lpwstrFilename, LPDWORD lpdwHandle) {
    EnsureLoaded();
    return p_GetFileVersionInfoSizeExA ? p_GetFileVersionInfoSizeExA(dwFlags, lpwstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeExW(DWORD dwFlags, LPCWSTR lpwstrFilename, LPDWORD lpdwHandle) {
    EnsureLoaded();
    return p_GetFileVersionInfoSizeExW ? p_GetFileVersionInfoSizeExW(dwFlags, lpwstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeW(LPCWSTR lptstrFilename, LPDWORD lpdwHandle) {
    EnsureLoaded();
    return p_GetFileVersionInfoSizeW ? p_GetFileVersionInfoSizeW(lptstrFilename, lpdwHandle) : 0;
}

BOOL WINAPI Proxy_GetFileVersionInfoW(LPCWSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    EnsureLoaded();
    return p_GetFileVersionInfoW ? p_GetFileVersionInfoW(lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

DWORD WINAPI Proxy_VerFindFileA(DWORD uFlags, LPCSTR szFileName, LPCSTR szWinDir, LPCSTR szAppDir,
                                LPSTR szCurDir, PUINT puCurDirLen, LPSTR szDestDir, PUINT puDestDirLen) {
    EnsureLoaded();
    return p_VerFindFileA ? p_VerFindFileA(uFlags, szFileName, szWinDir, szAppDir, szCurDir, puCurDirLen, szDestDir, puDestDirLen) : 0;
}

DWORD WINAPI Proxy_VerFindFileW(DWORD uFlags, LPCWSTR szFileName, LPCWSTR szWinDir, LPCWSTR szAppDir,
                                LPWSTR szCurDir, PUINT puCurDirLen, LPWSTR szDestDir, PUINT puDestDirLen) {
    EnsureLoaded();
    return p_VerFindFileW ? p_VerFindFileW(uFlags, szFileName, szWinDir, szAppDir, szCurDir, puCurDirLen, szDestDir, puDestDirLen) : 0;
}

DWORD WINAPI Proxy_VerInstallFileA(DWORD uFlags, LPCSTR szSrcFileName, LPCSTR szDestFileName,
                                   LPCSTR szSrcDir, LPCSTR szDestDir, LPCSTR szCurDir,
                                   LPSTR szTmpFile, PUINT puTmpFileLen) {
    EnsureLoaded();
    return p_VerInstallFileA ? p_VerInstallFileA(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, puTmpFileLen) : 0;
}

DWORD WINAPI Proxy_VerInstallFileW(DWORD uFlags, LPCWSTR szSrcFileName, LPCWSTR szDestFileName,
                                   LPCWSTR szSrcDir, LPCWSTR szDestDir, LPCWSTR szCurDir,
                                   LPWSTR szTmpFile, PUINT puTmpFileLen) {
    EnsureLoaded();
    return p_VerInstallFileW ? p_VerInstallFileW(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, puTmpFileLen) : 0;
}

DWORD WINAPI Proxy_VerLanguageNameA(DWORD wLang, LPSTR szLang, DWORD cchLang) {
    EnsureLoaded();
    return p_VerLanguageNameA ? p_VerLanguageNameA(wLang, szLang, cchLang) : 0;
}

DWORD WINAPI Proxy_VerLanguageNameW(DWORD wLang, LPWSTR szLang, DWORD cchLang) {
    EnsureLoaded();
    return p_VerLanguageNameW ? p_VerLanguageNameW(wLang, szLang, cchLang) : 0;
}

BOOL WINAPI Proxy_VerQueryValueA(LPCVOID pBlock, LPCSTR lpSubBlock, LPVOID* lplpBuffer, PUINT puLen) {
    EnsureLoaded();
    return p_VerQueryValueA ? p_VerQueryValueA(pBlock, lpSubBlock, lplpBuffer, puLen) : FALSE;
}

BOOL WINAPI Proxy_VerQueryValueW(LPCVOID pBlock, LPCWSTR lpSubBlock, LPVOID* lplpBuffer, PUINT puLen) {
    EnsureLoaded();
    return p_VerQueryValueW ? p_VerQueryValueW(pBlock, lpSubBlock, lplpBuffer, puLen) : FALSE;
}

} // extern "C"
