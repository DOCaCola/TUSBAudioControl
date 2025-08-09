#include <windows.h>
#include <iostream>
#include <vector>
#include <string>
#include <algorithm>
#include <cctype>

using uint = unsigned int;
using TUsbAudioStatus = unsigned int;
using TSTATUS = unsigned int;

constexpr int TUSBAUDIO_MAX_STRDESC_STRLEN = 160;

struct TUsbAudioClockSource
{
    uint clockSourceId;
    uint clockSourceUnitId;
    uint clockSelectorPinNumber;
    uint clockIsValid;
    uint sampleRate;
    wchar_t clockNameString[TUSBAUDIO_MAX_STRDESC_STRLEN];
};

using TUsbAudioHandle = void*;

using Fn_EnumerateDevices = TUsbAudioStatus (WINAPI*)();
using Fn_GetDeviceCount = uint (WINAPI*)();
using Fn_OpenDeviceByIndex = TUsbAudioStatus (WINAPI*)(uint, TUsbAudioHandle*);
using Fn_CloseDevice = TUsbAudioStatus (WINAPI*)(TUsbAudioHandle);
using Fn_GetSupportedClockSources = TUsbAudioStatus (WINAPI*)(TUsbAudioHandle, uint, TUsbAudioClockSource*, uint*);
using Fn_GetCurrentClockSource = TUsbAudioStatus (WINAPI*)(TUsbAudioHandle, TUsbAudioClockSource*);
using Fn_SetCurrentClockSource = TUsbAudioStatus (WINAPI*)(TUsbAudioHandle, uint);
using Fn_StatusCodeStringA = const char* (WINAPI*)(TSTATUS);

struct TusApi
{
    HMODULE dll = nullptr;
    Fn_EnumerateDevices EnumerateDevices = nullptr;
    Fn_GetDeviceCount GetDeviceCount = nullptr;
    Fn_OpenDeviceByIndex OpenDeviceByIndex = nullptr;
    Fn_CloseDevice CloseDevice = nullptr;
    Fn_GetSupportedClockSources GetSupportedClockSources = nullptr;
    Fn_GetCurrentClockSource GetCurrentClockSource = nullptr;
    Fn_SetCurrentClockSource SetCurrentClockSource = nullptr;
    Fn_StatusCodeStringA StatusCodeStringA = nullptr;
};

bool LoadApi(TusApi& api, const wchar_t* dllName)
{
    api.dll = LoadLibraryW(dllName);
    if (!api.dll)
    {
        std::wcerr << L"Failed to load DLL: " << dllName << L" (error " << GetLastError() << L")\n"
                   << L"Please provide a compatible TUSBAudio compatible api .dll file using the -dllpath argument.\n";
        return false;
    }

    auto get = [&](const char* name) -> FARPROC { return GetProcAddress(api.dll, name); };

    api.EnumerateDevices = reinterpret_cast<Fn_EnumerateDevices>(get("TUSBAUDIO_EnumerateDevices"));
    api.GetDeviceCount = reinterpret_cast<Fn_GetDeviceCount>(get("TUSBAUDIO_GetDeviceCount"));
    api.OpenDeviceByIndex = reinterpret_cast<Fn_OpenDeviceByIndex>(get("TUSBAUDIO_OpenDeviceByIndex"));
    api.CloseDevice = reinterpret_cast<Fn_CloseDevice>(get("TUSBAUDIO_CloseDevice"));
    api.GetSupportedClockSources = reinterpret_cast<Fn_GetSupportedClockSources>(get("TUSBAUDIO_GetSupportedClockSources"));
    api.GetCurrentClockSource = reinterpret_cast<Fn_GetCurrentClockSource>(get("TUSBAUDIO_GetCurrentClockSource"));
    api.SetCurrentClockSource = reinterpret_cast<Fn_SetCurrentClockSource>(get("TUSBAUDIO_SetCurrentClockSource"));
    api.StatusCodeStringA = reinterpret_cast<Fn_StatusCodeStringA>(get("TUSBAUDIO_StatusCodeStringA"));

    if (!api.EnumerateDevices || !api.GetDeviceCount || !api.OpenDeviceByIndex
        || !api.CloseDevice || !api.GetSupportedClockSources
        || !api.GetCurrentClockSource || !api.SetCurrentClockSource)
    {
        std::cerr << "Missing one or more required exports in the DLL.\n";
        return false;
    }
    return true;
}

void UnloadApi(TusApi& api)
{
    if (api.dll)
    {
        FreeLibrary(api.dll);
        api.dll = nullptr;
    }
}

std::string StatusString(TusApi& api, TSTATUS s)
{
    if (api.StatusCodeStringA)
    {
        const char* txt = api.StatusCodeStringA(s);
        if (txt) return std::string(txt);
    }
    return std::to_string(s);
}

void PrintUsage()
{
    std::cout <<
        "Usage:\n"
        "  TUsbAudioControl [-dllpath <path>] [-setclocksource <deviceIndex> <clockIndexOrName>] [-showclocksource <deviceIndex>]\n"
        "  TUsbAudioControl -help\n"
        "\n"
        "Options:\n"
        "  -dllpath <path>         Path to a compatible TUSBAudio api .dll (default: tusbaudioapi.dll in current dir)\n"
        "  -setclocksource ...     Set clock source directly without interactive mode\n"
        "  -showclocksource <idx>  Display current clock source for the given device index\n"
        "  -help                   Show this help\n"
        "\n"
        "Examples:\n"
        "  TUsbAudioControl\n"
        "  TUsbAudioControl -dllpath C:\\Drivers\\tusbaudioapi.dll -setclocksource 0 1\n"
        "  TUsbAudioControl -setclocksource 1 \"Internal Clock\"\n"
        "  TUsbAudioControl -showclocksource 0\n";
}

bool iequals(const std::string& a, const std::string& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
        [](char a, char b) { return std::tolower(a) == std::tolower(b); });
}

void ShowCurrentClockSource(TusApi& api, uint devIndex)
{
    TUsbAudioHandle handle = nullptr;
    TUsbAudioStatus st = api.OpenDeviceByIndex(devIndex, &handle);
    if (st != 0 || !handle)
    {
        std::cerr << "OpenDeviceByIndex failed: " << StatusString(api, st) << "\n";
        return;
    }

    TUsbAudioClockSource cur{};
    st = api.GetCurrentClockSource(handle, &cur);
    if (st != 0)
    {
        std::cerr << "GetCurrentClockSource failed: " << StatusString(api, st) << "\n";
    }
    else
    {
        std::wcout << L"Current clock source: ID=" << cur.clockSourceId
                   << L" name=\"" << cur.clockNameString << L"\" valid=" << cur.clockIsValid;
        if (cur.clockIsValid)
            std::wcout << L" sampleRate=" << cur.sampleRate;
        std::wcout << L"\n";
    }

    api.CloseDevice(handle);
}

int main(int argc, char* argv[])
{
    SetConsoleOutputCP(CP_UTF8);

    std::wstring dllPath = L"tusbaudioapi.dll";
    bool setClockSourceMode = false;
    bool showClockSourceMode = false;
    int devIndex = -1;
    std::string clockParam;

    // Parse args
    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        if (iequals(arg, "-help"))
        {
            PrintUsage();
            return 0;
        }
        else if (iequals(arg, "-dllpath"))
        {
            if (i + 1 >= argc)
            {
                std::cerr << "-dllpath requires a path\n";
                return 1;
            }
            std::string path = argv[++i];
            dllPath.assign(path.begin(), path.end());
        }
        else if (iequals(arg, "-setclocksource"))
        {
            if (i + 2 >= argc)
            {
                std::cerr << "-setclocksource requires deviceIndex and clockIndexOrName\n";
                return 1;
            }
            devIndex = std::stoi(argv[++i]);
            clockParam = argv[++i];
            setClockSourceMode = true;
        }
        else if (iequals(arg, "-showclocksource"))
        {
            if (i + 1 >= argc)
            {
                std::cerr << "-showclocksource requires deviceIndex\n";
                return 1;
            }
            devIndex = std::stoi(argv[++i]);
            showClockSourceMode = true;
        }
        else
        {
            std::cerr << "Unknown argument: " << arg << "\n";
            PrintUsage();
            return 1;
        }
    }

    TusApi api;
    if (!LoadApi(api, dllPath.c_str()))
    {
        return 1;
    }

    TUsbAudioStatus st = api.EnumerateDevices();
    if (st != 0)
    {
        std::cerr << "TUSBAUDIO_EnumerateDevices failed: " << StatusString(api, st) << "\n";
        UnloadApi(api);
        return 1;
    }

    uint deviceCount = api.GetDeviceCount();
    if (deviceCount == 0)
    {
        std::cout << "No devices found.\n";
        UnloadApi(api);
        return 0;
    }

    if (showClockSourceMode)
    {
        if (devIndex < 0 || static_cast<uint>(devIndex) >= deviceCount)
        {
            std::cerr << "Invalid device index.\n";
            UnloadApi(api);
            return 1;
        }
        ShowCurrentClockSource(api, devIndex);
        UnloadApi(api);
        return 0;
    }

    if (setClockSourceMode)
    {
        if (devIndex < 0 || static_cast<uint>(devIndex) >= deviceCount)
        {
            std::cerr << "Invalid device index.\n";
            UnloadApi(api);
            return 1;
        }

        TUsbAudioHandle handle = nullptr;
        st = api.OpenDeviceByIndex(devIndex, &handle);
        if (st != 0 || !handle)
        {
            std::cerr << "OpenDeviceByIndex failed: " << StatusString(api, st) << "\n";
            UnloadApi(api);
            return 1;
        }

        constexpr uint MAX_CLK = 32;
        std::vector<TUsbAudioClockSource> clocks(MAX_CLK);
        uint clockCount = 0;
        st = api.GetSupportedClockSources(handle, MAX_CLK, clocks.data(), &clockCount);
        if (st != 0)
        {
            std::cerr << "GetSupportedClockSources failed: " << StatusString(api, st) << "\n";
            api.CloseDevice(handle);
            UnloadApi(api);
            return 1;
        }

        uint selId = UINT_MAX;
        if (!clockParam.empty() && std::all_of(clockParam.begin(), clockParam.end(), ::isdigit))
        {
            uint idx = std::stoi(clockParam);
            if (idx < clockCount) selId = clocks[idx].clockSourceId;
        }
        else
        {
            std::string search = clockParam;
            std::ranges::transform(search, search.begin(), ::tolower);
            for (uint i = 0; i < clockCount; ++i)
            {
                std::wstring wname(clocks[i].clockNameString);
                std::string name(wname.begin(), wname.end());
                std::string lname = name;
                std::ranges::transform(lname, lname.begin(), ::tolower);
                if (lname.find(search) != std::string::npos)
                {
                    selId = clocks[i].clockSourceId;
                    break;
                }
            }
        }

        if (selId == UINT_MAX)
        {
            std::cerr << "Clock source not found.\n";
            api.CloseDevice(handle);
            UnloadApi(api);
            return 1;
        }

        st = api.SetCurrentClockSource(handle, selId);
        if (st != 0)
        {
            std::cerr << "SetCurrentClockSource failed: " << StatusString(api, st) << "\n";
        }
        else
        {
            std::cout << "Clock source set successfully.\n";
        }

        api.CloseDevice(handle);
        UnloadApi(api);
        return 0;
    }

    // Interactive mode
    std::cout << "Found " << deviceCount << " device(s):\n";
    for (uint i = 0; i < deviceCount; ++i)
    {
        std::cout << "  [" << i << "] Device\n";
    }

    uint chosen = 0;
    std::cout << "Enter device index: ";
    if (!(std::cin >> chosen) || chosen >= deviceCount)
    {
        std::cerr << "Invalid index.\n";
        UnloadApi(api);
        return 1;
    }

    ShowCurrentClockSource(api, chosen);

    TUsbAudioHandle handle = nullptr;
    st = api.OpenDeviceByIndex(chosen, &handle);
    if (st != 0 || !handle)
    {
        std::cerr << "OpenDeviceByIndex failed: " << StatusString(api, st) << "\n";
        UnloadApi(api);
        return 1;
    }

    constexpr uint MAX_CLK = 32;
    std::vector<TUsbAudioClockSource> clocks(MAX_CLK);
    uint clockCount = 0;
    st = api.GetSupportedClockSources(handle, MAX_CLK, clocks.data(), &clockCount);
    if (st != 0)
    {
        std::cerr << "GetSupportedClockSources failed: " << StatusString(api, st) << "\n";
    }
    else
    {
        std::cout << "Supported clock sources (" << clockCount << "):\n";
        for (uint i = 0; i < clockCount; ++i)
        {
            std::wcout << L"  [" << i << L"] ID=" << clocks[i].clockSourceId
                       << L" name=\"" << clocks[i].clockNameString << L"\"\n";
        }
    }

    std::cout << "Enter clock index to set (or 'n' to skip): ";
    std::string token;
    std::cin >> token;
    if (token != "n" && token != "N")
    {
        int sel = std::stoi(token);
        if (sel >= 0 && static_cast<uint>(sel) < clockCount)
        {
            st = api.SetCurrentClockSource(handle, clocks[sel].clockSourceId);
            if (st == 0)
                std::cout << "Clock source set.\n";
            else
                std::cerr << "SetCurrentClockSource failed: " << StatusString(api, st) << "\n";
        }
    }

    api.CloseDevice(handle);
    UnloadApi(api);
    return 0;
}
