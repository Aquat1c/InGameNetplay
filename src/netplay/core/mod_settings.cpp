#include "netplay/core/mod_settings.h"

#include "logger.h"

#include <windows.h>

#include <cwchar>
#include <string>

namespace netplay::mod_settings
{
namespace
{
Settings g_settings = {};

std::wstring ResolveRevivalIniPathWide()
{
    wchar_t exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0)
    {
        return L"EfzRevival.ini";
    }

    std::wstring iniPath = exePath;
    const size_t sep = iniPath.find_last_of(L"\\/");
    if (sep == std::wstring::npos)
    {
        return L"EfzRevival.ini";
    }

    iniPath.resize(sep + 1);
    iniPath += L"EfzRevival.ini";

    const DWORD exeAttrs = GetFileAttributesW(iniPath.c_str());
    if (exeAttrs != INVALID_FILE_ATTRIBUTES && (exeAttrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
    {
        return iniPath;
    }

    const DWORD localAttrs = GetFileAttributesW(L"EfzRevival.ini");
    if (localAttrs != INVALID_FILE_ATTRIBUTES && (localAttrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
    {
        return L"EfzRevival.ini";
    }

    return iniPath;
}

std::string ReadStringValue(
    const wchar_t* sectionName,
    const wchar_t* keyName,
    const wchar_t* defaultValue,
    const std::wstring& iniPath)
{
    wchar_t buffer[128] = {};
    GetPrivateProfileStringW(
        sectionName,
        keyName,
        defaultValue,
        buffer,
        static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])),
        iniPath.c_str());

    char utf8[256] = {};
    const int bytes = WideCharToMultiByte(
        CP_UTF8,
        0,
        buffer,
        -1,
        utf8,
        static_cast<int>(std::size(utf8)),
        nullptr,
        nullptr);
    if (bytes <= 0)
    {
        return {};
    }

    return utf8;
}

bool ReadBoolValue(
    const wchar_t* sectionName,
    const wchar_t* keyName,
    bool defaultValue,
    const std::wstring& iniPath)
{
    return GetPrivateProfileIntW(sectionName, keyName, defaultValue ? 1 : 0, iniPath.c_str()) != 0;
}

bool TryReadBoolValue(
    const wchar_t* sectionName,
    const wchar_t* keyName,
    bool* outValue,
    const std::wstring& iniPath)
{
    if (outValue == nullptr)
    {
        return false;
    }

    wchar_t buffer[16] = {};
    static constexpr wchar_t kMissing[] = L"__missing__";
    GetPrivateProfileStringW(
        sectionName,
        keyName,
        kMissing,
        buffer,
        static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])),
        iniPath.c_str());

    if (std::wcscmp(buffer, kMissing) == 0)
    {
        return false;
    }

    *outValue = ReadBoolValue(sectionName, keyName, false, iniPath);
    return true;
}

void SeedIniKeyIfMissing(
    const wchar_t* sectionName,
    const wchar_t* keyName,
    const wchar_t* defaultValue,
    const std::wstring& iniPath)
{
    wchar_t buffer[16] = {};
    static constexpr wchar_t kMissing[] = L"__missing__";
    GetPrivateProfileStringW(
        sectionName, keyName, kMissing, buffer,
        static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])),
        iniPath.c_str());
    if (std::wcscmp(buffer, kMissing) == 0)
    {
        (void)WritePrivateProfileStringW(
            sectionName, keyName, defaultValue, iniPath.c_str());
    }
}
}

ScopedIniWriteLock::ScopedIniWriteLock()
    : handle_(CreateMutexW(nullptr, FALSE, L"Local\\EfzNetplayIniWrite"))
{
    if (handle_ != nullptr)
    {
        const DWORD wait = WaitForSingleObject(handle_, 2000);
        owned_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    }
}

ScopedIniWriteLock::~ScopedIniWriteLock()
{
    if (handle_ != nullptr)
    {
        if (owned_)
        {
            (void)ReleaseMutex(handle_);
        }
        (void)CloseHandle(handle_);
    }
}

void Reload()
{
    const std::wstring iniPath = ResolveRevivalIniPathWide();

    Settings loaded = {};
    loaded.offlineVsHumanMode =
        ReadStringValue(L"Others", L"OfflineVsHumanMode", L"VS Human", iniPath);
    if (loaded.offlineVsHumanMode != "Tournament")
    {
        loaded.offlineVsHumanMode = "VS Human";
    }
    loaded.writeLogFile =
        ReadBoolValue(L"Others", L"WriteLogFile", true, iniPath);
    loaded.preserveModLogAcrossLaunches =
        ReadBoolValue(L"Others", L"PreserveModLogAcrossLaunches", false, iniPath);
    if (!TryReadBoolValue(
            L"Others",
            L"PreserveRevivalLogsAcrossLaunches",
            &loaded.preserveRevivalLogsAcrossLaunches,
            iniPath))
    {
        loaded.preserveRevivalLogsAcrossLaunches =
            ReadBoolValue(L"Others", L"PreserveLogEfzAcrossLaunches", false, iniPath);
    }
    loaded.enableConsole =
        ReadBoolValue(L"Others", L"EnableConsole", false, iniPath);
    loaded.enableDebugMenu =
        ReadBoolValue(L"Others", L"EnableDebugMenu", false, iniPath);
    if (!TryReadBoolValue(
            L"Others",
            L"VerboseBridgePatchLogging",
            &loaded.verboseBridgePatchLogging,
            iniPath))
    {
        loaded.verboseBridgePatchLogging =
            ReadBoolValue(L"Others", L"EnableBridgePatchDiagnostics", false, iniPath);
    }
    if (!TryReadBoolValue(
            L"Others",
            L"VerboseSyncDiagnostics",
            &loaded.verboseSyncDiagnostics,
            iniPath))
    {
        loaded.verboseSyncDiagnostics =
            ReadBoolValue(L"Others", L"EnableSyncDiagnostics", false, iniPath);
    }
    loaded.verboseRevival102jLifecycleLogging =
        ReadBoolValue(
            L"Others",
            L"VerboseRevival102jLifecycleLogging",
            false,
            iniPath);
    loaded.hideEmptySetsInBattleLog =
        ReadBoolValue(L"Others", L"HideEmptySetsInBattleLog", true, iniPath);

#if !MOD_LIFECYCLE_TRACE_COMPILED
    loaded.verboseBridgePatchLogging = false;
    loaded.verboseSyncDiagnostics = false;
    loaded.verboseRevival102jLifecycleLogging = false;
#endif
    loaded.menuTtfText =
        ReadBoolValue(L"Others", L"MenuTtfText", true, iniPath);
    loaded.menuTtfFontFace =
        ReadStringValue(L"Others", L"MenuTtfFont", L"Yu Gothic", iniPath);
    if (loaded.menuTtfFontFace.empty())
    {
        loaded.menuTtfFontFace = "Yu Gothic";
    }
    loaded.language = ReadStringValue(L"Others", L"Language", L"English", iniPath);
    if (loaded.language.empty())
    {
        loaded.language = "English";
    }
    loaded.hostingTipFontFace =
        ReadStringValue(L"Others", L"HostingTipFont", L"Yu Gothic", iniPath);
    if (loaded.hostingTipFontFace.empty())
    {
        loaded.hostingTipFontFace = "Yu Gothic";
    }
    loaded.asyncHostReturnKey =
        ReadStringValue(L"Others", L"AsyncHostReturnKey", L"DIK_F1", iniPath);
    if (loaded.asyncHostReturnKey.empty())
    {
        loaded.asyncHostReturnKey = "DIK_F1";
    }
    loaded.onlineCustomColors =
        ReadBoolValue(L"Others", L"OnlineCustomColors", true, iniPath);
    loaded.checkForUpdates =
        ReadBoolValue(L"Others", L"CheckForUpdates", true, iniPath);
    loaded.connectionCheck =
        ReadBoolValue(L"Others", L"ConnectionCheck", true, iniPath);
    loaded.connectionCheckUrl =
        ReadStringValue(L"Others", L"ConnectionCheckUrl", L"", iniPath);
    loaded.modInteropLoopback =
        ReadBoolValue(L"Others", L"ModInteropLoopback", false, iniPath);
    loaded.modInteropPeer =
        ReadStringValue(L"Others", L"ModInteropPeer", L"", iniPath);
    loaded.modInteropPort = static_cast<uint16_t>(
        GetPrivateProfileIntW(
            L"Others", L"ModInteropPort", 10801, iniPath.c_str()));
    loaded.modInteropSide = (GetPrivateProfileIntW(
        L"Others", L"ModInteropSide", 0, iniPath.c_str()) != 0) ? 1 : 0;

    // Seeding a missing or empty file would leave an INI with only [Others] in it.
    const ScopedIniWriteLock writeLock;
    WIN32_FILE_ATTRIBUTE_DATA iniInfo = {};
    if (writeLock.Acquired()
        && GetFileAttributesExW(iniPath.c_str(), GetFileExInfoStandard, &iniInfo) != FALSE
        && (iniInfo.nFileSizeLow != 0 || iniInfo.nFileSizeHigh != 0))
    {
        SeedIniKeyIfMissing(L"Others", L"OnlineCustomColors", L"1", iniPath);
        SeedIniKeyIfMissing(L"Others", L"CheckForUpdates", L"1", iniPath);
        SeedIniKeyIfMissing(L"Others", L"ConnectionCheck", L"1", iniPath);
        SeedIniKeyIfMissing(L"Others", L"ConnectionCheckUrl", L"", iniPath);
    }

    g_settings = loaded;

#if defined(EFZ_LIFECYCLE_TRACE)
    mod::SetLifecycleTraceEnabled(
        ReadBoolValue(L"Others", L"LifecycleTrace", true, iniPath));
#endif
}

const Settings& Get()
{
    return g_settings;
}

bool UseTournamentModeForOfflineVsHuman()
{
    return g_settings.offlineVsHumanMode == "Tournament";
}

bool IsFileLoggingEnabled()
{
    return g_settings.writeLogFile;
}

bool PreserveModLogAcrossLaunches()
{
    return g_settings.preserveModLogAcrossLaunches;
}

bool PreserveRevivalLogsAcrossLaunches()
{
    return g_settings.preserveRevivalLogsAcrossLaunches;
}

bool IsConsoleEnabled()
{
    return g_settings.enableConsole;
}

bool IsDebugMenuEnabled()
{
    return g_settings.enableDebugMenu;
}

bool AreOnlineCustomColorsEnabled()
{
    return g_settings.onlineCustomColors;
}

void SetOnlineCustomColorsEnabled(bool enabled)
{
    g_settings.onlineCustomColors = enabled;
}

bool IsUpdateCheckEnabled()
{
    return g_settings.checkForUpdates;
}

bool IsConnectionCheckEnabled()
{
    return g_settings.connectionCheck;
}

const std::string& ConnectionCheckUrl()
{
    return g_settings.connectionCheckUrl;
}

bool IsModInteropLoopbackEnabled()
{
    return g_settings.modInteropLoopback;
}

const std::string& ModInteropPeer()
{
    return g_settings.modInteropPeer;
}

uint16_t ModInteropPort()
{
    return g_settings.modInteropPort;
}

int ModInteropSide()
{
    return g_settings.modInteropSide;
}

bool IsVerboseBridgePatchLoggingEnabled()
{
    return g_settings.verboseBridgePatchLogging;
}

bool IsVerboseSyncDiagnosticsEnabled()
{
    return g_settings.verboseSyncDiagnostics;
}

bool IsVerboseRevival102jLifecycleLoggingEnabled()
{
    return g_settings.verboseRevival102jLifecycleLogging;
}

bool AreAllVerboseLogsEnabled()
{
    return g_settings.verboseBridgePatchLogging
        && g_settings.verboseSyncDiagnostics
        && g_settings.verboseRevival102jLifecycleLogging;
}

bool HideEmptySetsInBattleLogByDefault()
{
    return g_settings.hideEmptySetsInBattleLog;
}

bool IsMenuTtfTextEnabled()
{
    return g_settings.menuTtfText;
}

const std::string& MenuTtfFontFace()
{
    return g_settings.menuTtfFontFace;
}

const std::string& Language()
{
    return g_settings.language;
}

const std::string& HostingTipFontFace()
{
    return g_settings.hostingTipFontFace;
}

bool IsWindowsXpFamily()
{
    // GetVersionEx is shimmed by compatibility modes, so ask ntdll directly.
    static const bool s_isXpFamily = []() {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
        const HMODULE ntdll = GetModuleHandleA("ntdll.dll");
        const auto rtlGetVersion = ntdll != nullptr
            ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))
            : nullptr;
        OSVERSIONINFOEXW version = {};
        version.dwOSVersionInfoSize = sizeof(version);
        return rtlGetVersion != nullptr
            && rtlGetVersion(&version) == 0
            && version.dwMajorVersion == 5;
    }();
    return s_isXpFamily;
}

const std::string& AsyncHostReturnKeyBinding()
{
    return g_settings.asyncHostReturnKey;
}
}
