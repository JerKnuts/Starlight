#include "Report.h"

#include "Soak.h"

#include <SFSE/SFSE.h>

#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cwctype>
#include <format>
#include <string>
#include <vector>

namespace rt::report
{
    namespace
    {
        std::atomic<unsigned> g_vendor{ 0 };  // 0.6.145

        std::string Narrow(const wchar_t* w)
        {
            const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
            if (n <= 1) return {};
            std::string s(static_cast<std::size_t>(n - 1), '\0');
            WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
            return s;
        }

        std::string RegString(const wchar_t* key, const wchar_t* value)
        {
            wchar_t buf[256]{};
            DWORD size = sizeof(buf);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return "?";
            return Narrow(buf);
        }

        std::string FileVersion(const wchar_t* path)
        {
            DWORD handle = 0;
            const DWORD size = GetFileVersionInfoSizeW(path, &handle);
            if (!size) return {};
            std::vector<std::uint8_t> data(size);
            VS_FIXEDFILEINFO* info = nullptr;
            UINT len = 0;
            if (!GetFileVersionInfoW(path, 0, size, data.data()) ||
                !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &len) || !info) return {};
            return std::format("{}.{}.{}.{}", HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS),
                HIWORD(info->dwFileVersionLS), LOWORD(info->dwFileVersionLS));
        }

        void Both(const std::string& text)
        {
            REX::INFO("Starlight: [report] {}", text);
            if (rt::soak::Enabled()) rt::soak::Line("REPORT", text);
        }
    }

    std::string NoUser(std::string text)
    {
        for (std::size_t at = text.find("Users"); at != std::string::npos; at = text.find("Users", at + 5)) {
            std::size_t from = at + 5;
            while (from < text.size() && (text[from] == '\\' || text[from] == '/')) ++from;
            if (from == at + 5) continue;
            std::size_t to = text.find_first_of("\\/\r\n\"'", from);
            if (to == std::string::npos) to = text.size();
            text.replace(from, to - from, "<user>");
        }
        return text;
    }

    bool NotNvidia() { const unsigned v = g_vendor.load(); return v != 0 && v != 0x10DE; }

    std::vector<std::string> SystemLines(ID3D12Device* device)
    {
        std::vector<std::string> lines;
        Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
        Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
        if (device && SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter)))) {
            DXGI_ADAPTER_DESC d{};
            adapter->GetDesc(&d);
            g_vendor = d.VendorId;
            std::string driver = "?";
            LARGE_INTEGER v{};
            if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v))) {
                const unsigned a = HIWORD(v.HighPart), b = LOWORD(v.HighPart), c = HIWORD(v.LowPart), e = LOWORD(v.LowPart);
                driver = std::format("{}.{}.{}.{}", a, b, c, e);
                if (d.VendorId == 0x10DE) {  // NVIDIA's own number: last digit of the third part + the fourth
                    const unsigned nv = (c % 10) * 10000 + e;
                    driver += std::format(" (NVIDIA {}.{:02})", nv / 100, nv % 100);
                }
            }
            lines.push_back(std::format("graphics card: {} (vendor {:04x} device {:04x}), {} MB video memory, driver {}", Narrow(d.Description),
                d.VendorId, d.DeviceId, d.DedicatedVideoMemory >> 20, driver));
        }
        MEMORYSTATUSEX mem{ sizeof(mem) };
        GlobalMemoryStatusEx(&mem);
        const wchar_t* nt = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
        lines.push_back(std::format("CPU: {}, RAM {} MB, Windows build {} ({})",
            RegString(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString"), mem.ullTotalPhys >> 20,
            RegString(nt, L"CurrentBuildNumber"), RegString(nt, L"DisplayVersion")));
        return lines;
    }

    void LogSystem(ID3D12Device* device)
    {
        for (const auto& line : SystemLines(device)) Both(line);
        if (NotNvidia())  // 0.6.145
            Both("not an NVIDIA card: DLSS and Ray Reconstruction are not available; Starlight's own smoothing is used. This card "
                 "is untested.");
    }

    void LogModules()
    {
        std::vector<HMODULE> mods(2048);
        DWORD bytes = 0;
        if (!K32EnumProcessModules(GetCurrentProcess(), mods.data(), static_cast<DWORD>(mods.size() * sizeof(HMODULE)), &bytes)) return;
        mods.resize((std::min)(mods.size(), static_cast<std::size_t>(bytes / sizeof(HMODULE))));
        wchar_t winDir[MAX_PATH]{};
        GetWindowsDirectoryW(winDir, MAX_PATH);
        const std::size_t winLen = wcslen(winDir);
        std::string list;
        int n = 0;
        for (HMODULE m : mods) {
            wchar_t path[1024]{};
            if (!GetModuleFileNameW(m, path, 1024) || _wcsnicmp(path, winDir, winLen) == 0) continue;
            const wchar_t* name = wcsrchr(path, L'\\');
            name = name ? name + 1 : path;
            const std::string ver = FileVersion(path);
            list += std::format("{}{}{}{}", list.empty() ? "" : ", ", Narrow(name), ver.empty() ? "" : " ", ver);
            if (++n % 8 == 0) {  // a few per line
                Both("loaded: " + list);
                list.clear();
            }
        }
        if (!list.empty()) Both("loaded: " + list);
    }

    void FrameTick(bool loading)
    {
        using Clock = std::chrono::steady_clock;
        static const Clock::time_point start = Clock::now();
        static Clock::time_point last = start, next = start + std::chrono::minutes(1);
        static double seconds = 0.0, worstMs = 0.0;
        static std::uint64_t frames = 0;
        const auto now = Clock::now();
        const double dt = std::chrono::duration<double>(now - last).count();
        last = now;
        if (!loading && dt < 1.0) {  // loading screens and alt-tab pauses don't count
            seconds += dt;
            ++frames;
            worstMs = (std::max)(worstMs, dt * 1000.0);
        }
        if (now < next) return;
        next = now + std::chrono::minutes(5);
        std::string text = std::format("session summary: {:.0f} min since start, average {:.0f} fps rendered, worst frame {:.0f} ms",
            std::chrono::duration<double>(now - start).count() / 60.0, seconds > 0.0 ? frames / seconds : 0.0, worstMs);
        const auto s = rt::soak::GetSummary();
        if (s.on) {
            text += std::format("; shadow pops {}, flickers {}, light jumps {}, hitches {}, character copy problems {}", s.pops,
                s.flickers, s.lightEvents, s.hitches, s.charAnomalies);
        }
        Both(text);
    }
}
