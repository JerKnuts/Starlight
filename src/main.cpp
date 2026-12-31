// Starlight - Phase 0.
// 0.1.1: found that passes record straight into D3D12 command lists (through Streamline).
// 0.1.3: found that ShadowMaskRenderPass is a 64x64 depth-only caster mask, not the sun shadow mask.
// 0.1.4: pass survey. Hooks Execute (vtable slot 7) of several candidate passes and logs what each
//        one records: draws/dispatches, bound targets, and every resource barrier with the resource's
//        size/format/states. Goal: find the screen-space buffers where sun shadowing and lighting land.
// 0.1.5: optional PIX GPU capturer loading ([Debug] bLoadPixGpuCapturer) so PIX can attach.
// 0.1.6: points PIX at the game window (SetGlobalTargetWindow) and adds an in-game hotkey
//        (default F10) that takes a programmatic one-frame GPU capture to Documents\Starlight Captures.
// 0.1.8: first write into the lighting: a checker pattern dispatched into the contact shadow mask
//        right after TiledDeferredContactShadowsBlurY ([Debug] iMaskTest).
// Read-only: nothing is written into the frame.

#include <functional>
#include <SFSE/SFSE.h>
#include <RE/C/CreationRenderer.h>
#include <RE/T/TESGlobal.h>
#include <RE/P/PlayerCamera.h>     // 0.53.8: first or third person
#include "CamPath.h"             // 0.59.0: camera tracks
#include <RE/P/PlayerCharacter.h>  // 0.5.156: in-world check for start-up warnings
#include <RE/U/UI.h>               // 0.5.208: menus for the soak monitor
#include <RE/U/UIMessageQueue.h>   // 0.43.0: the benchmark hides the HUD
#include <RE/B/BGSLocation.h>
#include <RE/I/INIPrefSettingCollection.h>  // 0.6.122: the benchmark holds off the idle camera
#include <RE/T/TESObjectCELL.h>
#include <RE/T/TESWorldSpace.h>
#include <RE/B/BSTEvent.h>        // 0.3.1: on-screen hotkey messages
#include <RE/B/BSFixedString.h>
#include <Windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include "SettingsPage.h"
#include "generated/MaskTestPatternCS.h"  // compiled from shaders/MaskTestPattern.hlsl with dxc
#include "DeviceHooks.h"
#include "Blas.h"
#include "Terrain.h"
#include "SunShafts.h"  // 0.110.0
#include "RtShadows.h"
#include "Reflections.h"
#include "GpuTimer.h"
#include "BenchShot.h"
#include "StreamlineHooks.h"  // 0.4.11
#include "Compare.h"
#include "Bloom.h"  // 0.108.0
#include "Soak.h"  // 0.5.205: soak monitor
#include "Overlay.h"  // 0.5.206: overlay window
#include "Report.h"  // 0.6.68
#include "GpuStats.h"  // 0.49.10: clocks and power in the benchmark
#include <psapi.h>
#include <chrono>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <cstdint>
#include <fstream>
#include <filesystem>
#include <format>
#include <mutex>
#include <tuple>  // 0.5.129: cube survey keys
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>  // 0.5.233
#include <utility>
#include <vector>

namespace
{
    using Microsoft::WRL::ComPtr;
    constexpr REL::Version kSupportedRuntime{ 1, 16, 244, 0 };

    // ---------------------------------------------------------------- pass table (1.16.244 RVAs)

    struct PassHook
    {
        const char*       name;
        std::uintptr_t    vtableRva;   // render pass vtable
        std::uintptr_t    executeRva;  // expected stock pointer in slot 7
        void*             original = nullptr;
        std::atomic<int>  logged{ 0 };
    };

    constexpr std::size_t kExecuteSlot = 7;
    constexpr int         kLogsPerPass = 3;
    constexpr std::size_t kMaxBarriersLogged = 12;

    PassHook g_passes[] = {
        { "ShadowMask", 0x4EE48F0, 0x2B911D0 },
        { "ScreenSpaceShadows", 0x4DB4EA0, 0x29AC5F0 },
        { "TiledDeferredContactShadows", 0x4DB4EE8, 0x29ACA60 },
        { "TiledDeferredContactShadowsBlurX", 0x4DB4F30, 0x29AD0E0 },
        { "TiledDeferredContactShadowsBlurY", 0x4DB4F78, 0x29AD5B0 },
        { "TiledDeferredLightingProcessLights", 0x4EE2CA8, 0x2B6B0C0 },
        { "Lighting", 0x4EE1168, 0x2A53BB0 },
        { "SkyLighting", 0x4EE2890, 0x2B668E0 },
        { "SAO", 0x4DB5F18, 0x2A53BB0 },
        { "DeferredGBuffer", 0x4EDF578, 0x2B32020 },
        { "DeferredComposite", 0x4EDF480, 0x2B31710 },
        { "SunDisk", 0x4EDD650, 0x2B07940 },
        { "ThinDeferredLighting", 0x4EDE1C0, 0x2B1ED00 },
        { "TiledBinning_idTech7SampleIndirectLighting", 0x4ED5E10, 0x2A73C80 },
        { "GatherGeometryInstances", 0x4DBAA38, 0x2A238B0 },
        { "GatherTransforms", 0x4ED63A8, 0x2A784B0 },
        // 0.2.5: shadow-map passes (vtables from RTTI), surveyed to find the one that draws the sun cascades.
        { "ShadowMapInstance", 0x4EE1FA8, 0x2B58E50 },
        { "GroupedDynamicShadowMap", 0x4EE2090, 0x2B63240 },
        { "ClearShadowMaps", 0x4ED7800, 0x2B5E340 },
        { "ClearShadowMapGroup", 0x4ED77B8, 0x2B5E990 },
        { "TerrainShadows", 0x4DB2E10, 0x2996780 },
        { "SetupDynamicShadow", 0x4EE2168, 0x2B5CE60 },
        // 0.2.22: R1 of RT reflections. GatherIndirect draws Indirect#0 (indirect diffuse + probe specular).
        { "GatherIndirect", 0x4DB3C48, 0x299F180 },
        // 0.2.38: G1 glass survey. Transparent and forward passes (vtables from CommonLibSF IDs_VTABLE.h + the 1.16.244
        // address library, Execute read from the exe; tools/pass_vtables.py). Glass draws LayeredEffect with
        // moment-based OIT: moments (half res), transparency (RGBA16), then CompositeMomentBasedOIT into the HDR target.
        { "Forward", 0x4ED9CE8, 0x2ABEEA0 },
        { "ForwardBlendedMainFullRes", 0x4ED9D30, 0x2ABF750 },
        { "ForwardBlendedMainHalfRes", 0x4ED9AA8, 0x2AC0C30 },
        { "ForwardBlendedFullResAlways", 0x4ED9A60, 0x2AC01C0 },
        { "UnsortedForwardBlendedPreMBOIT", 0x4ED9B80, 0x2ABF750 },
        { "UnsortedForwardBlendedPostMBOIT", 0x4ED9BC8, 0x2ABF750 },
        { "UnsortedForwardBlendedPreClouds", 0x4ED9B38, 0x2AC2210 },
        { "MomentBasedOITRenderMoments", 0x4ED9C10, 0x2AC2BF0 },
        { "MomentBasedOITRenderTransparency", 0x4ED9C58, 0x2AC3660 },
        { "MomentBasedOITRenderAdditiveTransparency", 0x4ED9D78, 0x2AC4170 },
        { "CompositeMomentBasedOIT", 0x4DB9288, 0x2A02720 },
        { "DeferredGBufferTranslucent", 0x4EDF530, 0x2AC5D80 },
        { "RefractionMask", 0x4ED9F10, 0x2AC5FA0 },
        { "ForwardBlendedCorrection", 0x4ED9AF0, 0x2AC16A0 },
        { "ForwardBlendedCopyToDest", 0x4ED9CA0, 0x2B7AAE0 },
        { "ForwardBlendedAlphaOutput", 0x4ED9E20, 0x2AC5350 },
        // 0.5.228: the water surface pass (tools/pass_vtables.py "Water"). It reads the game's reflection probes, which are
        // blanked while RT reflections are on: water reflected black (flat dark navy, no wave highlights). It keeps them.
        { "Water", 0x4EE3618, 0x2B737F0 },
        // 0.5.229: the other water passes (0.5.228's Water hook alone didn't change the flat water): they keep the probes too.
        { "WaterPrepare", 0x4EE3660, 0x2B733C0 },
        { "WaterMV", 0x4EE36A8, 0x2B748C0 },
        { "WaterRenderGraph", 0x4EE36F0, 0x2A53BB0 },
        { "VolumetricLightingProcessLights", 0x4EE3170, 0x2B70F50 },  // 0.6.109: P7, the fog's lamp pass
        // 0.6.113 (P7): the passes that light see-through particles (steam, dust)
        { "ParticleComputeLightingLevel0", 0x4DB6828, 0x29C1E30 },
        { "ParticleComputeLightingLevel1", 0x4DB6878, 0x29C25C0 },
        { "ParticleComputeLightingLevel2", 0x4DB68C8, 0x29C2CB0 },
        { "ParticleComputeLightingLevel3", 0x4DB6918, 0x29C33A0 },
    };
    constexpr std::size_t kFirstGlassPass = 23;  // index of "Forward" above (0.2.38)
    constexpr std::size_t kShadowCandidateEnd = 22;   // one past SetupDynamicShadow (F3 skip-test range)
    constexpr std::size_t kFirstShadowCandidate = 16;  // index of ShadowMapInstance above
    constexpr std::size_t kSunShadowMapPass = 16;      // 0.2.6: ShadowMapInstance draws the sun cascades (4096x4096 DSV)
    constexpr std::size_t kPassCount = std::size(g_passes);

    // ---------------------------------------------------------------- settings / PIX

    // 0.30.0: RT-only water. The water passes no longer keep the game's baked reflection probes (they are blanked like
    // everywhere else); the game's sky cubemap stays, since RT has no sky of its own. g_waterRtOnlyNow = wanted and the RT
    // water pass is actually running (updated with the keys, so the render hooks read one flag).
    std::atomic<bool> g_waterRtOnly{ true };       // [RT] bRTWaterOnly, a key until 0.107.2
    std::atomic<bool> g_waterRtOnlyNow{ false };
    bool g_waterRtPass = true;                     // [RT] bRTWaterReflections
    int g_sunToggleKey = VK_NUMPAD3;  // [RT] iSunToggleKey: live on/off for RT sun shadows (0 = disabled; 0.4.1: was F11)
    bool g_showcase = false; // 0.109.0: an empty "Starlight.showcase" next to the ini: the live comparison keys (the Showcase mod)
    bool g_devCopy = false;  // an empty "Starlight.dev" next to the ini: overlay and test keys
    // 0.48.10: keys count only while the game is in front (Numpad 9 typed elsewhere could switch to Insane).
    // 0.52.0: vk may carry modifier bits (0x100 Shift, 0x200 Ctrl, 0x400 Alt, from a setting such as "Shift+F8"): then the key counts only
    // while those modifiers are held too. A plain key ignores modifiers, as before (Ctrl+F8 still reaches the F8 code).
    inline SHORT KeyState(int vk)
    {
        DWORD pid = 0;
        const HWND front = GetForegroundWindow();
        if (front) GetWindowThreadProcessId(front, &pid);
        // 0.82.1: a key that reads as held at the first check (or on coming back to the window) counts only once it has been
        // released. Two sessions on 2026-12-26 started with Numpad . 0 1 2 4 reading as held, which switched four effects
        // off and took a probe; the owner had pressed nothing. Shift, Ctrl and Alt are exempt: they are only read when the
        // key they go with is already down.
        static std::atomic<bool> s_released[256]{};
        if (pid != GetCurrentProcessId()) {
            for (auto& r : s_released) r = false;
            return static_cast<SHORT>(0);
        }
        const int key = vk & 0xFF;
        const SHORT state = GetAsyncKeyState(key);
        if (key != VK_SHIFT && key != VK_CONTROL && key != VK_MENU) {
            if ((state & 0x8000) == 0)
                s_released[key] = true;
            else if (!s_released[key]) {
                static std::atomic<int> s_logged{ 0 };
                static std::atomic<bool> s_seen[256]{};
                if (!s_seen[key].exchange(true) && s_logged.fetch_add(1) < 16)
                    REX::INFO("Starlight: [keys] key {:#x} already read as held at its first check: ignored until released", key);
                return static_cast<SHORT>(0);
            }
        }
        if ((vk & 0x700) != 0) {
            if (((vk & 0x100) && !(GetAsyncKeyState(VK_SHIFT) & 0x8000)) || ((vk & 0x200) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) ||
                ((vk & 0x400) && !(GetAsyncKeyState(VK_MENU) & 0x8000)))
                return static_cast<SHORT>(0);
        }
        return state;
    }
    // 0.46.7 (owner): the release has only F8, Alt+F11, Numpad 1-5 and Numpad . : Ctrl / Alt combinations count only with Starlight.dev
    inline bool DevMod(int vk) { return g_devCopy && (KeyState(vk) & 0x8000) != 0; }
    int g_reflectDebugKey = VK_NUMPAD0;  // [Debug] iReflectionDebugKey: 0.2.25 R2 debug views (0 = disabled; 0.4.1: was F2)
    int g_probeKey = VK_DECIMAL;  // [Debug] iProbeKey: log what rays through the screen centre hit (0 = disabled; 0.4.1: was F8)
    std::atomic<bool> g_hideGlassProbe{ true };  // [RT] bHideGameGlassReflections: 0.2.39 (G2), toggled live with iGlassReflectionKey
    ID3D12Resource* g_cubeBlankProbe = nullptr;  // 0.5.130: under g_blackCubeLock
    bool            g_hideGameCubemaps = true;   // 0.5.130: [RT] bHideGameCubemaps
    // 0.37.4 / 0.37.5: the star map draws its sun through the transparency pass with a cube texture at the glass's cubemap
    // entry, so the glass tweaks took it for thick glass and the sun had a black middle. While the map is open nothing is
    // swapped, blanked or skipped (PollLoadReset sets this).
    std::atomic<bool> g_starMapOpen{ false };
    int g_glassReflKey = VK_NUMPAD8;             // [RT] iGlassReflectionKey (0.2.41: Numpad 8, was Home)
    std::atomic<bool> g_sharpGlass{ true };      // [RT] bSharpGlass: 0.2.42, toggled live with iSharpGlassKey
    int g_sharpGlassKey = VK_NUMPAD9;            // [RT] iSharpGlassKey
    std::atomic<bool> g_skipThickGlassLayer{ true };  // [RT] bHideThickGlassLayer: 0.2.48, toggled with iThickGlassLayerKey
    int g_thickGlassKey = VK_NUMPAD6;                 // [RT] iThickGlassLayerKey
    int g_glassSeparateKey = VK_NUMPAD7;
    // 0.48.15 (audit S11): [Debug] bHitNoGameBuffers=1 - the sun, reflection, GI, glass and lamp passes read no game
    // textures or vertex buffers at ray hits (no alpha cutouts, flat grey hits), to test whether a crash comes from them.
    bool g_hitNoGameBuffers = false;
    bool g_verboseLog = false;  // 0.5.156: [Debug] bVerboseLog: the R1/G1/cube binding surveys (thousands of log lines)
    bool g_slowFrameGuard = true;                     // [RT] bSlowFrameGuard: 0.53.6 slow for 8 s with RT on (0.62.11: under 10 fps): Bounce Lighting, then RT Lamps, switch off
    bool g_safeStartNonNvidia = true;                 // [RT] bNonNvidiaSafeStart: 0.53.5 start Bounce Lighting and RT Lamps off on a card that is not NVIDIA; 0.62.0: off by default; 0.62.11: on again (owner)
    bool g_onScreenMessages = true;                   // [RT] bOnScreenMessages: 0.3.1 hotkeys show what they switched on the HUD
    int g_rtLampKey = VK_NUMPAD2;                     // [RT] iRTLampKey: 0.4.0 RT lamps on / off (game lamps)
    int g_giKey = VK_NUMPAD1;                         // [RT] iGIKey: 0.3.0 RT GI on -> debug -> off
    int g_localLightKey = VK_NUMPAD5;                 // [RT] iLocalLightKey: 0.2.58 game lights in reflections on/off
    int g_aoKey = VK_DIVIDE;                          // [RT] iAOKey: 0.63.0 RT ambient occlusion on / off
    int g_thinGlassKey = VK_NUMPAD4;                  // [RT] iThinGlassKey: 0.2.51 thin-glass RT reflections on/off         // [RT] iGlassSeparateKey: 0.2.44 glass on/off for shadow and reflection rays
    int g_litTestKey = 0;         // [Debug] iLitTestKey: 0.2.4 lit test (RT forced to lit, game sun shadows off); 0.4.1: no default key
    int g_skipCycleKey = 0;       // [Debug] iSkipPassKey: 0.2.5 cycles which shadow-map pass has its draws dropped; 0.4.1: no default key
    std::atomic<int> g_skipPass{ -1 };  // g_passes index whose draws are dropped while RT is on (-1 = none)
    thread_local bool t_suppressDraws = false;
    // 0.6.153: indoors or under a roof the game draws its sun shadow maps after all (see PollLoadReset)
    std::atomic<bool> g_indoorSunMaps{ true };    // [RT] bIndoorGameSunMaps
    bool g_roofSunMaps = false;                   // 0.37.10: bIndoorGameSunMaps=2: also under a roof outdoors (roof check)
    std::atomic<bool> g_forceDropSunMaps{ false };  // a key until 0.107.2 "always dropped"
    std::atomic<bool> g_underCover{ false };
    std::atomic<int> g_replaceGameSunShadows{ 2 };  // 0.6.95: atomic, a key until 0.107.2 switches it live. [RT] bReplaceGameSunShadows: 0 keep the game's sun cascades; 2 drop the cascade
                                           // pass's draws (default again since 0.2.21); 3 re-clear the cascade maps after their
                                           // pass (0.2.10). 1 (patch SceneShadowData, 0.2.11-0.2.20) is gone and acts as 2.
    int g_maskTestMode = 0;   // [Debug] iMaskTest: 0 off, 1 checker cells forced to shadow, 2 forced to lit
    int g_maskTestCell = 64;  // [Debug] iMaskTestCell: checker cell size in pixels
    thread_local std::uint32_t t_dispatchCount = 0;  // engine dispatches recorded on this thread

    std::filesystem::path PluginDirectory()
    {
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&PluginDirectory), &self);
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(self, path, MAX_PATH);
        return std::filesystem::path(path).parent_path();
    }

    // Loads PIX's GPU capturer into the game before the D3D12 device exists, so PIX can
    // attach to a game launched normally through MO2/SFSE ("Attach" -> GPU capture).
    // Picks the newest installed PIX version under %ProgramFiles%\Microsoft PIX.
    void LoadPixGpuCapturer()
    {
        if (GetModuleHandleW(L"WinPixGpuCapturer.dll")) {
            REX::INFO("Starlight: PIX GPU capturer already loaded");
            return;
        }
        wchar_t programFiles[MAX_PATH]{};
        if (!GetEnvironmentVariableW(L"ProgramFiles", programFiles, MAX_PATH)) {
            REX::WARN("Starlight: PIX capturer: %ProgramFiles% not set");
            return;
        }
        const std::filesystem::path pixRoot = std::filesystem::path(programFiles) / L"Microsoft PIX";
        std::error_code ec;
        std::filesystem::path newest;
        for (const auto& entry : std::filesystem::directory_iterator(pixRoot, ec)) {
            if (entry.is_directory() && std::filesystem::exists(entry.path() / L"WinPixGpuCapturer.dll") &&
                (newest.empty() || entry.path().filename().wstring() > newest.filename().wstring())) {
                newest = entry.path();
            }
        }
        if (newest.empty()) {
            REX::WARN("Starlight: PIX capturer requested but no PIX install found under {}", pixRoot.string());
            return;
        }
        const auto dll = newest / L"WinPixGpuCapturer.dll";
        if (LoadLibraryW(dll.c_str())) {
            REX::INFO("Starlight: loaded PIX GPU capturer from {} - attach PIX to Starfield.exe to capture", dll.string());
        } else {
            REX::WARN("Starlight: failed to load {} ({})", dll.string(), GetLastError());
        }
    }

    // ---- PIX programmatic capture (exports of WinPixGpuCapturer.dll, PIX 2610.28) ----
    // BeginProgrammaticGpuCapture takes a PIXCaptureParameters union whose GPU member is
    // { PCWSTR FileName; }. EndProgrammaticGpuCapture takes no arguments.
    using PixBeginFn = HRESULT(WINAPI*)(const void* captureParameters);
    using PixEndFn = HRESULT(WINAPI*)();
    using PixTargetWindowFn = HRESULT(WINAPI*)(HWND);

    PixBeginFn       g_pixBegin = nullptr;
    PixEndFn         g_pixEnd = nullptr;
    int              g_pixCaptureKey = 0;  // 0.4.1: no default key (was F10)
    constexpr int    kCaptureFrames = 2;  // DeferredComposite boundaries to span after Begin

    struct alignas(8) PixCaptureParameters
    {
        const wchar_t* fileName = nullptr;
        std::byte      reserved[120]{};  // rest of the union (timing-capture members), zeroed
    };

    void ResolvePixExports()
    {
        if (HMODULE pix = GetModuleHandleW(L"WinPixGpuCapturer.dll")) {
            g_pixBegin = reinterpret_cast<PixBeginFn>(GetProcAddress(pix, "BeginProgrammaticGpuCapture"));
            g_pixEnd = reinterpret_cast<PixEndFn>(GetProcAddress(pix, "EndProgrammaticGpuCapture"));
            REX::INFO("Starlight: PIX programmatic capture {} (press key {:#x} in-game)",
                g_pixBegin && g_pixEnd ? "available" : "unavailable", g_pixCaptureKey);
        }
    }

    // The game's main window: the largest visible top-level window owned by this process.
    HWND FindGameWindow()
    {
        struct Search { DWORD pid; HWND best; LONG bestArea; } s{ GetCurrentProcessId(), nullptr, 0 };
        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            auto& s = *reinterpret_cast<Search*>(lp);
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid != s.pid || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) {
                return TRUE;
            }
            RECT r{};
            GetClientRect(hwnd, &r);
            const LONG area = (r.right - r.left) * (r.bottom - r.top);
            if (area > s.bestArea) {
                s.best = hwnd;
                s.bestArea = area;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&s));
        return s.best;
    }

    void SetPixTargetWindow()
    {
        HMODULE pix = GetModuleHandleW(L"WinPixGpuCapturer.dll");
        if (!pix) {
            return;
        }
        auto setTarget = reinterpret_cast<PixTargetWindowFn>(GetProcAddress(pix, "SetGlobalTargetWindow"));
        HWND hwnd = FindGameWindow();
        if (setTarget && hwnd) {
            // GetClassNameW reads window data without sending a message. (0.1.6 used GetWindowTextW,
            // which sends WM_GETTEXT to the main thread and deadlocked against the render thread.)
            wchar_t cls[128]{};
            GetClassNameW(hwnd, cls, 128);
            const HRESULT hr = setTarget(hwnd);
            REX::INFO("Starlight: PIX target window {:p} class '{}' -> hr {:#x}", static_cast<void*>(hwnd),
                std::filesystem::path(cls).string(), static_cast<unsigned>(hr));
        } else {
            REX::WARN("Starlight: could not set PIX target window (export {}, window {})", setTarget != nullptr,
                hwnd != nullptr);
        }
    }

    std::wstring NewCapturePath()
    {
        wchar_t profile[MAX_PATH]{};
        GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH);
        const auto dir = std::filesystem::path(profile) / L"Documents" / L"Starlight Captures";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        SYSTEMTIME t{};
        GetLocalTime(&t);
        wchar_t name[64]{};
        swprintf_s(name, L"Starfield_%04u-%02u-%02u_%02u-%02u-%02u.wpix", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        return (dir / name).wstring();
    }

    // Called once per frame from the DeferredComposite hook.
    void PixFrameTick()
    {
        static bool         keyWasDown = false;
        static int          framesLeft = -1;  // -1 idle, >0 capturing
        static std::wstring path;
        static PixCaptureParameters params;
        if (!g_pixBegin || !g_pixEnd) {
            return;
        }
        if (framesLeft > 0 && --framesLeft == 0) {
            const HRESULT hr = g_pixEnd();
            REX::INFO("Starlight: PIX capture ended (hr {:#x}) -> {}", static_cast<unsigned>(hr),
                std::filesystem::path(path).string());
            framesLeft = -1;
        }
        const bool down = (KeyState(g_pixCaptureKey) & 0x8000) != 0;
        if (down && !keyWasDown && framesLeft < 0) {
            path = NewCapturePath();
            params = {};
            params.fileName = path.c_str();
            const HRESULT hr = g_pixBegin(&params);
            REX::INFO("Starlight: PIX capture begin (hr {:#x}) -> {}", static_cast<unsigned>(hr),
                std::filesystem::path(path).string());
            framesLeft = SUCCEEDED(hr) ? kCaptureFrames : -1;
        }
        keyWasDown = down;
    }

    // ---------------------------------------------------------------- quality levels (0.2.34; live since 0.2.36)

    // The ini's individual settings are the base; a quality level (0 off .. 4 ultra, 5 insane) overrides parts of it.
    // -1 = custom: the base unchanged. Applied at startup from the ini and again whenever Gameplay Options change.
    rt::BlasSettings        g_baseBlas;
    rt::SunShadowSettings   g_baseSun;
    rt::ReflectionSettings  g_baseRefl;
    int                     g_iniReflQuality = 2, g_iniShadowQuality = 2;  // 0.53.4: Medium default (0.5.157 to 0.53.3: Ultra)
    int                     g_appliedRefl = -2, g_appliedShadow = -2;
    float                   g_iniMinAngle = -1.0f;  // 0.5.100: [RT] fTlasMinScreenSize (-1 = from the quality level)

    // 0.5.28: baseline = every effect off and the game's own look everywhere: the game's reflections, GI, lamps and sun
    // shadows, no thin-glass pass, no glass tweaks, Ray Reconstruction paused (plain DLSS), reflection gloss / strength 1.
    // [RT] bStartAllOff applies it at startup and after every quality change (Gameplay Options re-applies all modes);
    // a key until 0.107.2 applies it live. Each effect's own key then turns it back on, one at a time.
    std::atomic<bool> g_baselineOff{ false };
    // 0.5.77: F8 master switch. Off remembers what was on and applies the baseline; on restores it (or, if nothing was on,
    // turns every effect on). Kept off across Gameplay Options changes and save loads until F8 is pressed again.
    std::atomic<bool> g_masterOff{ false };
    int g_masterKey = VK_F8;  // [RT] iMasterToggleKey
    float g_neonBloom = 0.0f;  // 0.113.0: [RT] fRTNeonBloom (Ctrl+Alt+Numpad 3 in the developer copy)
    bool g_cockpitRefraction = true;  // 0.110.10: [RT] bRTCockpitRefraction: keep it while piloting (default since 0.115.5)
    bool g_benchPictures = false;  // 0.44.8: [RT] iBenchmarkPictures, or the development copy: the benchmark's screenshots (players: none)
    int g_benchKey = 0;       // 0.6.142: [RT] iBenchmarkKey: starts / cancels the benchmark without Starlight.dev (0.46.7: Alt + this key, Alt+F11 by default)
    rt::overlay::Settings g_overlaySettings;  // 0.5.206

    // ---------------- 0.5.208: place and menus for the soak monitor (read on the game's main thread) ----------------
    bool MenuOpenGuarded(const RE::UI* ui, const RE::BSFixedString* name, bool& open)
    {
        __try {
            open = ui->IsMenuOpen(*name);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    // 0.61.4: a place that is still being set up (seen on a new game) has no vtable yet, and asking for its name read
    // address 0x60 (GetFullName's slot) on every poll.
    const char* NameGuarded(const RE::TESFullName* named)
    {
        if (!named || !*reinterpret_cast<const void* const*>(named)) return nullptr;
        return named->GetFullName();
    }

    // 0.5.210: the player's location (the game's own function), cell and worldspace names; SEH-guarded (raw pointers only)
    bool PlaceGuarded(RE::PlayerCharacter* player, const char** loc, const char** cell, const char** world, bool* interior)
    {
        __try {
            if (RE::BGSLocation* l = player->GetCurrentLocation()) *loc = NameGuarded(l);
            if (RE::TESObjectCELL* c = player->parentCell) {
                *cell = NameGuarded(c);
                *interior = c->IsInterior();
                if (c->cellWorldspace) *world = NameGuarded(c->cellWorldspace);
            }
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    std::atomic<bool> g_gameStateQueued{ false };
    std::atomic<bool> g_menuCheckBroken{ false };

    void PollGameState()
    {
        if (g_gameStateQueued.exchange(true)) return;
        const auto* tasks = SFSE::GetTaskInterface();
        if (!tasks) { g_gameStateQueued = false; return; }
        tasks->AddTask([] {
            rt::soak::GameState g;
            if (!g_menuCheckBroken.load()) {
                static const char* const kMenus[] = { "PauseMenu", "PhotoModeMenu", "LoadingMenu", "DataMenu", "InventoryMenu", "GalaxyStarMapMenu",
                    "Console", "DialogueMenu", "ContainerMenu", "BarterMenu", "SpaceshipEditorMenu", "MainMenu", "LevelUpMenu", "SkillsMenu",
                    "BSMissionMenu", "PickpocketMenu", "WorkshopMenu", "CraftingMenu", "SleepWaitMenu", "FavoritesMenu",
                    "ChargenMenu" };
                static std::vector<RE::BSFixedString> names(std::begin(kMenus), std::end(kMenus));
                if (const auto* ui = RE::UI::GetSingleton()) {
                    for (std::size_t i = 0; i < names.size(); ++i) {
                        bool open = false;
                        if (!MenuOpenGuarded(ui, &names[i], open)) {
                            g_menuCheckBroken = true;
                            REX::WARN("Starlight: [soak] the menu check failed; menus aren't tracked from now on");
                            break;
                        }
                        if (open) g.menus += (g.menus.empty() ? "" : ", ") + std::string(kMenus[i]);
                    }
                }
            }
            // 0.61.4: menus first, so places aren't asked for on a loading screen (they are half set up there); the last
            // place read is kept until it closes.
            static std::string lastLocation, lastCellName;
            static bool lastWasInterior = false;
            if (g.menus.find("LoadingMenu") == std::string::npos) {
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    const char *loc = nullptr, *cell = nullptr, *world = nullptr;
                    bool interior = false;
                    if (PlaceGuarded(player, &loc, &cell, &world, &interior)) {
                        if (loc && *loc) g.location = loc;
                        if (cell && *cell) g.cell = cell;
                        else if (world && *world) g.cell = world;
                        g.interior = interior;
                    }
                }
                lastLocation = g.location;
                lastCellName = g.cell;
                lastWasInterior = g.interior;
            } else {
                g.location = lastLocation;
                g.cell = lastCellName;
                g.interior = lastWasInterior;
            }
            rt::soak::NoteGameState(g);
            g_gameStateQueued = false;
        });
    }
    // 0.6.68: where the player was when they pressed the probe key, so a tester's problem spot can be visited.
    bool WhereGuarded(RE::PlayerCharacter* player, float pos[3], std::uint32_t* cellId)
    {
        __try {
            const auto p = player->GetPosition();
            pos[0] = p.x;
            pos[1] = p.y;
            pos[2] = p.z;
            if (RE::TESObjectCELL* c = player->parentCell) *cellId = c->GetFormID();
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }
    void LogWhere()
    {
        const auto* tasks = SFSE::GetTaskInterface();
        if (!tasks) return;
        tasks->AddTask([] {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                REX::INFO("Starlight: [report] probe position: the player object is not available");
                return;
            }
            const char *loc = nullptr, *cell = nullptr, *world = nullptr;
            bool interior = false;
            float pos[3]{};
            std::uint32_t cellId = 0;
            // 0.6.69: separately. Reading the place names can fail, and 0.6.68 then logged nothing at all.
            const bool posOk = WhereGuarded(player, pos, &cellId);
            const bool namesOk = PlaceGuarded(player, &loc, &cell, &world, &interior);
            const std::string text = std::format("location '{}', cell '{}' ({:08X}, {}), world '{}', position {:.1f} {:.1f} {:.1f}{}{}",
                loc ? loc : "", cell ? cell : "", cellId, interior ? "interior" : "exterior", world ? world : "", pos[0], pos[1], pos[2],
                posOk ? "" : " (position unreadable)", namesOk ? "" : " (some place names unreadable)");
            REX::INFO("Starlight: [report] probe at {}", text);
            if (rt::soak::Enabled()) rt::soak::Line("WHERE", text);
        });
    }
    std::vector<std::pair<std::string, std::string>> OverlayLive();  // 0.5.206: defined near the end of the file
    std::vector<rt::overlay::Row> OverlayKeys();
    // 0.6.65: wipe the RT scene after a loading screen or a move into / out of / between interiors ([RT] bResetOnLoad).
    // Checked on the game's main thread, like the soak monitor's place and menu poll.
    bool g_resetOnLoad = true;
    bool g_dropLeftovers = true;  // 0.37.20: [RT] bDropLeftoversIndoors
    std::atomic<bool> g_loadPollQueued{ false };
    // 0.53.11: the slow-frame guard holds while this is set: at start-up until a save is in the world, at the main menu, on
    // loading screens and in full-screen menus. Left at its last value while the game sends no frames.
    std::atomic<bool> g_guardHold{ true };
    bool CellGuarded(RE::PlayerCharacter* player, const void** cell, bool* interior)
    {
        __try {
            if (RE::TESObjectCELL* c = player->parentCell) {
                *cell = c;
                *interior = c->IsInterior();
            }
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }
    // 0.53.8: does the camera see the player from outside? -1 = couldn't read. Only the plainly third-person states count;
    // every other state keeps the first-person lamp rules.
    int ThirdPersonGuarded()
    {
        __try {
            const auto* cam = RE::PlayerCamera::GetSingleton();
            if (!cam) return -1;
            using S = RE::CameraState;
            for (const S s : { S::kThirdPerson, S::kPhotoMode, S::kFurniture, S::kFreeWalk, S::kAutoVanity })
                if (cam->QCameraEquals(s)) return 1;
            return 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return -1;
        }
    }
    // 0.110.9: piloting a ship (the cockpit and the ship's other views). -1 = couldn't read.
    int PilotingGuarded()
    {
        __try {
            const auto* cam = RE::PlayerCamera::GetSingleton();
            if (!cam) return -1;
            using S = RE::CameraState;
            for (const S s : { S::kFlight, S::kShipFarTravel, S::kShipAction, S::kShipTargeting, S::kShipCombatOrbit })
                if (cam->QCameraEquals(s)) return 1;
            return 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return -1;
        }
    }
    // 0.55.2: full-screen menus, asked every frame (on the main thread): the pause menu and the screens with their own scene.
    // While one is open the plugin records no GPU work. A menu hang was seen right as the game freed its DLSS viewports there,
    // and the 20-frame load poll would see the menu too late.
    std::atomic<bool> g_menuPollQueued{ false };
    void PollMenuPause()
    {
        if (g_menuCheckBroken.load() || g_menuPollQueued.exchange(true)) return;
        const auto* tasks = SFSE::GetTaskInterface();
        if (!tasks) { g_menuPollQueued = false; return; }
        tasks->AddTask([] {
            static const RE::BSFixedString menus[] = { RE::BSFixedString("PauseMenu"), RE::BSFixedString("GalaxyStarMapMenu"),
                RE::BSFixedString("DataMenu"), RE::BSFixedString("InventoryMenu"), RE::BSFixedString("SkillsMenu"),
                RE::BSFixedString("BSMissionMenu"),
                RE::BSFixedString("ChargenMenu") };  // 0.107.3: the character creator (a player's crash on a new game)
            bool map = false;
            const char* which = "";
            if (const auto* ui = RE::UI::GetSingleton()) {
                for (const auto& name : menus) {
                    bool one = false;
                    if (!MenuOpenGuarded(ui, &name, one)) { g_menuCheckBroken = true; map = false; break; }
                    if (one && !map) which = name.c_str();
                    map = map || one;
                }
            }
            if (map != g_starMapOpen.exchange(map)) {  // 0.37.4; 0.37.6: the whole of RT pauses there
                rt::SetStarMapOpen(map);
                REX::INFO("Starlight: full-screen menu {}{}{}: ray tracing {}", map ? "opened" : "closed", map ? " " : "", which, map ? "paused" : "back on");
            }
            g_menuPollQueued = false;
        });
    }

    void PollLoadReset()
    {
        if (g_loadPollQueued.exchange(true)) return;
        const auto* tasks = SFSE::GetTaskInterface();
        if (!tasks) { g_loadPollQueued = false; return; }
        tasks->AddTask([] {
            static bool wasLoading = false, lastInterior = false;
            static const void* lastCell = nullptr;
            static float lastPos[3]{};
            static bool havePos = false;
            static std::uint64_t lastReset = 0;
            static const RE::BSFixedString loadingMenu("LoadingMenu");
            // 0.37.27: menus that draw their own scene over an empty backdrop (the star map, and the character menu with its
            // pages): the passes drew the live city into it (owner: odd shapes behind the character)
            static int lastThird = -2;
            if (const int third = ThirdPersonGuarded(); third != lastThird) {
                lastThird = third;
                rt::SetThirdPersonView(third == 1);
                REX::INFO("Starlight: [camera] {}", third == 1 ? "third person: characters shadow close lamps" :
                    third == 0 ? "first person or other: close lamps skip characters" : "state unreadable: first-person lamp rules");
            }
            // 0.111.1: the pilot seat's camera is not one of the ship camera modes (the log said "not piloting" in the cockpit), so
            // the ship's HUD counts too.
            static int lastPiloting = -1;
            static const RE::BSFixedString shipHud("SpaceshipHudMenu");
            bool hud = false;
            if (!g_menuCheckBroken.load()) {
                if (const auto* ui = RE::UI::GetSingleton())
                    if (!MenuOpenGuarded(ui, &shipHud, hud)) g_menuCheckBroken = true;
            }
            const bool view = PilotingGuarded() == 1;
            if (const int piloting = (hud ? 1 : 0) + (view ? 2 : 0); piloting != lastPiloting) {
                lastPiloting = piloting;
                rt::SetPiloting(piloting != 0 && !g_cockpitRefraction);
                REX::INFO("Starlight: [camera] ship HUD {}, ship camera {}: glass refraction {}", hud ? "open" : "closed", view ? "yes" : "no",
                    piloting != 0 && !g_cockpitRefraction ? "off (piloting)" : "kept");
            }
            bool open = false;
            const bool map = g_starMapOpen.load();  // 0.55.2: PollMenuPause
            if (!g_menuCheckBroken.load()) {
                if (const auto* ui = RE::UI::GetSingleton())
                    if (!MenuOpenGuarded(ui, &loadingMenu, open)) g_menuCheckBroken = true;
            }
            static const RE::BSFixedString mainMenu("MainMenu");
            static bool seenWorld = false;
            bool atMain = false;
            if (!g_menuCheckBroken.load()) {
                if (const auto* ui = RE::UI::GetSingleton())
                    if (!MenuOpenGuarded(ui, &mainMenu, atMain)) g_menuCheckBroken = true;
            }
            if (atMain) seenWorld = false;
            else if (!open && !seenWorld) {
                const void* c = nullptr;
                bool in = false;
                auto* pl = RE::PlayerCharacter::GetSingleton();
                seenWorld = pl && CellGuarded(pl, &c, &in) && c;
            }
            g_guardHold = !seenWorld || open || map;
            const bool opened = open && !wasLoading, closed = wasLoading && !open;
            if (open) rt::SetWorldState(false, false);  // 0.37.21: nothing is noted as outdoors while a loading screen is up
            const char* why = closed ? "after a loading screen" : nullptr;
            wasLoading = open;
            if (!open) {
                const void* cell = nullptr;
                bool interior = false;
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (player && CellGuarded(player, &cell, &interior) && cell) {
                    if (lastCell && cell != lastCell && (interior || lastInterior) && !why) why = "interior change";
                    lastCell = cell;
                    lastInterior = interior;
                    // 0.24.13: under cover = an interior cell, or 7+ of 9 rays up hit something (3 polls to change, so a doorway
                    // or a pipe overhead doesn't flip it back and forth). Many indoor places are exterior cells.
                    static bool roofed = false;
                    static int blocked = 0, clear = 0;
                    const int hits = rt::CameraRoofHits();
                    if (hits >= 7) { ++blocked; clear = 0; }
                    else if (hits >= 0 && hits <= 4) { ++clear; blocked = 0; }
                    if (blocked >= 3) roofed = true;
                    if (clear >= 3) roofed = false;
                    const bool cover = interior || roofed;
                    if (cover != g_underCover.exchange(cover) && g_indoorSunMaps.load()) {
                        REX::INFO("Starlight: [sunmaps] {} (interior cell {}, rays up blocked {} of 9): the game's sun shadow maps are {}",
                            cover ? "under cover" : "in the open", interior ? 1 : 0, hits, cover ? "kept" : "dropped");
                    }
                }
                // 0.6.76: short loads that show no loading screen and stay outdoors (owner: problems build up with short
                // and long loads). The poll runs every 20 frames; no walk, run, jetpack or ship flight covers 300 m in that time
                // (positions are in the same metres as the RT camera: probe position vs main view agree).
                float pos[3];
                std::uint32_t cellId = 0;
                if (player && WhereGuarded(player, pos, &cellId)) {
                    const float dx = pos[0] - lastPos[0], dy = pos[1] - lastPos[1], dz = pos[2] - lastPos[2];
                    if (havePos && dx * dx + dy * dy + dz * dz > 300.0f * 300.0f && !why) why = "teleport (short load)";
                    lastPos[0] = pos[0]; lastPos[1] = pos[1]; lastPos[2] = pos[2];
                    havePos = true;
                    // 0.37.20: in an interior reached from far-away outdoors, the outdoor records are still in the game's table.
                    // Decided once on the way in, so walking around indoors can't flip it; 100 m keeps out ship boarding and the
                    // like, where the same world carries on around you.
                    static float outPos[3]{};
                    static bool haveOut = false, wasInside = false, drop = false;
                    const bool inside = cell && lastInterior;
                    if (!inside) { outPos[0] = pos[0]; outPos[1] = pos[1]; outPos[2] = pos[2]; haveOut = true; drop = false; }
                    else if (!wasInside) {
                        const float ox = pos[0] - outPos[0], oy = pos[1] - outPos[1], oz = pos[2] - outPos[2];
                        drop = g_dropLeftovers && haveOut && ox * ox + oy * oy + oz * oz > 100.0f * 100.0f;
                        if (haveOut)
                            REX::INFO("Starlight: [leftovers] indoors, {:.0f} m from the last spot outdoors: outdoor objects still in the table {}",
                                std::sqrt(ox * ox + oy * oy + oz * oz), drop ? "are left out" : "are kept");
                    }
                    // 0.42.6: a loading screen while already indoors: the world outside is no longer the one noted. Ship take-off
                    // (boarded 67 m from the last outdoor spot, so kept): the planet stayed around the ship in our scene, dozens
                    // of 2 km meshes with the camera inside (5 ms -> 180 ms) and shapes in the floor's reflection.
                    else if (closed && haveOut && g_dropLeftovers && !drop) {
                        drop = true;
                        REX::INFO("Starlight: [leftovers] loading screen while indoors: outdoor objects still in the table are left out");
                    }
                    wasInside = inside;
                    rt::SetWorldState(!inside, drop);
                }
            }
            rt::NoteLoadPoll(!g_menuCheckBroken.load(), open || why != nullptr, open);  // 0.6.92: tells the RT build a real load is on
            // at most one in 10 s: a loading screen and the cell change it brings can be seen on different polls
            // 0.30.1: the meshes are wiped as the loading screen OPENS, so they are rebuilt behind it; when it closes only the
            // learned data and histories are forgotten again. Before, ~12500 BLASes built during the load were thrown away
            // at the close and RT came back seconds later. The 10 s after the close still swallows the cell change and the
            // position jump the same load brings.
            if (g_resetOnLoad && (opened || closed || (why && GetTickCount64() - lastReset > 10000))) {
                lastReset = GetTickCount64();
                rt::RequestSceneReset(opened ? "loading screen opened" : why, closed);
            }
            g_loadPollQueued = false;
        });
    }

    // 0.5.92: Gameplay Options "Ray Tracing" On/Off asks the F8 code (input thread) to switch: -1 nothing, 0 off, 1 on.
    std::atomic<int> g_menuRtRequest{ -1 };
    struct MasterState
    {
        int refl = 5, gi = 1, lamps = 1, sun = 2, glass = 1;
        bool rrPaused = false, hideGlassProbe = true, sharpGlass = true, skipThickGlass = true;
    } g_masterSaved;

    void ApplyBaselineOff(const char* why)
    {
        rt::SetReflectionModeRaw(0);
        rt::SetGiModeRaw(0);
        rt::SetDirectLightsRaw(0);
        rt::SetSunShadowsLive(0);
        rt::SetThinGlassMode(0);
        // 0.5.35: gloss / strength keep their ini values (the tester's tuned 0.65 / 0.5); the baseline no longer resets them.
        rt::SetRrPaused(true);
        g_hideGlassProbe = false;
        g_sharpGlass = false;
        g_skipThickGlassLayer = false;
        REX::INFO("Starlight: baseline ({}): every effect off (reflections, GI, RT lamps, RT sun shadows, thin glass, glass tweaks), "
                  "Ray Reconstruction paused", why);
    }

    // 0.6.42: per-effect On/Off in Gameplay Options (Starlight.esm globals SFRT_Reflections .. SFRT_RayReconstruction).
    // Off keeps that effect off under the master Ray Tracing switch, F8 and quality changes; On puts it back to its normal
    // on state. While everything is off (menu Ray Tracing Off or F8) a change is remembered and applied when RT comes back.
    enum MenuEffect { kMeRefl, kMeGi, kMeLamps, kMeSun, kMeGlass, kMeRr, kMeWater, kMeAo, kMeCount };  // 0.31.0: + water; 0.62.0: + ambient occlusion
    constexpr const char* kMeGlobal[kMeCount] = { "SFRT_Reflections", "SFRT_BounceLight", "SFRT_LampShadows", "SFRT_SunShadows",
        "SFRT_GlassReflections", "SFRT_RayReconstruction", "SFRT_WaterReflections", "SFRT_AmbientOcclusion" };
    constexpr const char* kMeName[kMeCount] = { "Reflections", "Bounce Lighting", "RT Lamps", "Sun Shadows", "Glass Reflections",
        "Ray Reconstruction", "Water Reflections", "RT Ambient Occlusion" };
    std::atomic<RE::TESGlobal*> g_optEffect[kMeCount]{};
    std::atomic<bool> g_menuEffectOn[kMeCount]{ true, true, true, true, true, true, true, true };
    struct { bool hide = true, sharp = true, skip = true, saved = false; } g_glassTweaks;  // the glass tweaks before Glass Off
    // 0.64.3: effects the plugin switched off itself (safe start, slow-frame guard), one bit each. Pending = the OSF page
    // still says On; forced = it was set to Off, so a key that turns the effect on again sets it back.
    std::atomic<std::uint32_t> g_menuOffPending{ 0 }, g_menuForcedOff{ 0 };

    void SetMenuEffect(int e, bool on)
    {
        switch (e) {
        case kMeRefl: rt::SetReflectionModeRaw(on ? 5 : 0); break;
        case kMeGi: rt::SetGiModeRaw(on ? 1 : 0); break;
        case kMeLamps: rt::SetDirectLightsRaw(on ? 1 : 0); break;
        case kMeSun:
            rt::SetSunShadowsLive(on ? -1 : 0);  // -1 = the quality's mode
            if (on && rt::CurrentSunMode() == 0) rt::SetSunShadowsLive(g_baseSun.mode ? g_baseSun.mode : 2);
            break;
        case kMeGlass:
            rt::SetThinGlassMode(on ? 1 : 0);
            // The glass tweaks hide the game's own glass reflection; without RT glass that would leave glass with none.
            if (!on) {
                if (!g_glassTweaks.saved) g_glassTweaks = { g_hideGlassProbe.load(), g_sharpGlass.load(), g_skipThickGlassLayer.load(), true };
                g_hideGlassProbe = false;
                g_sharpGlass = false;
                g_skipThickGlassLayer = false;
            } else if (g_glassTweaks.saved) {
                g_hideGlassProbe = g_glassTweaks.hide;
                g_sharpGlass = g_glassTweaks.sharp;
                g_skipThickGlassLayer = g_glassTweaks.skip;
                g_glassTweaks.saved = false;
            }
            break;
        case kMeRr: rt::SetRrPaused(!on); break;
        case kMeWater:  // 0.31.0: the ini's bRTWaterReflections=0 stays off; Off also gives the water its probes back
            g_waterRtPass = on && g_baseRefl.waterReflections;
            rt::SetWaterReflections(g_waterRtPass);
            break;
        case kMeAo: rt::SetAoMenuOff(!on); break;  // 0.62.0: the ini's bRTAO=0 stays off
        default: break;
        }
    }

    void ApplyMenuEffectOffs()
    {
        // 0.6.124: the Low level has no glass reflections (~1 ms in every benchmark spot): Low and Medium were too close.
        const bool levelGlass = g_appliedRefl != 1;
        if (levelGlass && g_menuEffectOn[kMeGlass].load() && g_glassTweaks.saved) {  // coming back up from Low
            SetMenuEffect(kMeGlass, true);
            if (!g_baseRefl.thinGlass) rt::SetThinGlassMode(0);
        }
        for (int e = 0; e < kMeCount; ++e)
            if (!g_menuEffectOn[e].load() || (e == kMeGlass && !levelGlass)) SetMenuEffect(e, false);
    }

    // 0.6.120: the settings benchmark changes one thing on top of the quality level.
    std::function<void(rt::BlasSettings&, rt::SunShadowSettings&, rt::ReflectionSettings&)> g_benchTweak;

    // 0.70.0: reflections traced once per 2x2 pixels instead of once per pixel, on any level: the ini's
    // bHalfRateReflections, or the benchmark's own steps for it.
    std::atomic<bool> g_halfRateRefl{ false };
    std::atomic<bool> g_halfRateMoving{ false };  // 0.74.1: the 0.70.0 sample pattern, to compare
    std::atomic<bool> g_benchHalfRate{ false };

    void ApplyQuality(int reflQuality, int shadowQuality, const char* source)
    {
        rt::BlasSettings blas = g_baseBlas;
        rt::SunShadowSettings sun = g_baseSun;
        rt::ReflectionSettings refl = g_baseRefl;
        if (reflQuality >= 0) {
            // 0.5.11: high 48 within 30 -> 64 within 40, ultra 64 within 40 -> 128 within 60 (NPCs popped into RT up close).
            // 0.5.88: retuned from the 0.5.87 PERF timings (Neon, 3440x1440 DLAA, everything on): Ultra 66 ms per frame
            // (GI 23.3 ms, reflections 17.7, lamps 4.0, TLAS 1.6), High 34-41 ms (reflections 9-15 ms, GI 2-3).
            // Reflections now trace 1 ray per 2x2 pixels on every level (Ray Reconstruction fills in); the scene range and
            // character radius come back from 0.5.71's 10 km / 100 m (TLAS build 0.6 -> 1.6 ms for objects barely visible).
            // 0.6.86: everything at its maximum (owner: "Ultra should be ultra"); 0.6.87: that is its own level, 5 = Insane
            // (owner: "call this Insane quality"), and Ultra is back to its 0.6.85 values. Insane: characters 256 within
            // 100 m (the New Atlantis plaza had 305 nearby and Ultra's 128 slots were full every frame), reflection and
            // scene reach 10 km, every object down to about a pixel on screen, full-resolution GI with 4 rays.
            constexpr float kSkinRadius[6] = { 20.0f, 10.0f, 20.0f, 40.0f, 60.0f, 100.0f };   // ultra 100 -> 60 again
            constexpr int   kSkinSlots[6] = { 32, 32, 48, 64, 256, 256 };  /* 0.64.7: Low 16 -> 32, Medium 32 -> 48 (ship ramp unshadowed on Low) */  // 0.44.10: Ultra 128 -> 256 (the table's maximum): the Astral Lounge crowd had 333 candidates and only 128 in the RT scene, so about half the people had no RT shadows or reflections
            constexpr int   kScale[6] = { 2, 1, 1, 1, 1, 1 };   /* 0.44.4: a ray per pixel on every level (owner: Low / Medium / High reflections were very noisy, Ultra fine); 0.6.121: high 2x2 (benchmark: 4.1 ms) */                               // 0.5.89: ultra back to 1 ray per pixel (noise; 2.0 ms at 2x2 with DLSS Quality); 0.5.107: high too (soak test: High too noisy, Numpad 0 removed it)
            constexpr float kLength[6] = { 1000.0f, 1000.0f, 1500.0f, 3000.0f, 5000.0f, 10000.0f };  // ultra 10000 -> 5000; 0.5.92: medium 2000 -> 1500
            constexpr int kCull[6] = { 1500, 1000, 1200, 2500, 4000, 10000 };            // ultra 10000 -> 4000, high 3000 -> 2500; 0.5.92: medium 1500 -> 1200
            blas.tlasCullDistance = kCull[reflQuality];
            // 0.5.100: objects smaller than this on screen (bounding radius / distance) are left out: about 3 px radius at
            // 3440 wide on Ultra, 4 on High, 6 on Medium, 8 on Low.
            constexpr float kMinAngle[6] = { 0.004f, 0.004f, 0.003f, 0.002f, 0.0015f, 0.0005f };  // insane: about 1 px
            blas.tlasMinAngle = g_iniMinAngle >= 0.0f ? g_iniMinAngle : kMinAngle[reflQuality];
            blas.skinRadius = kSkinRadius[reflQuality];
            blas.skinSlots = kSkinSlots[reflQuality];
            refl.startOn = reflQuality > 0;
            refl.traceScale = reflQuality > 0 && (g_halfRateRefl.load() || g_benchHalfRate.load()) ? 2 : kScale[reflQuality];  // 0.70.0
            refl.halfRateMoving = g_halfRateMoving.load() && !g_benchHalfRate.load();  // 0.74.1
            // 0.45.8 (owner: "all quality levels as little noise as possible, even if it costs frametime"): glossy rays a pixel a frame,
            // averaged. Off, Low, Medium, High, Ultra, Insane.
            constexpr int kSamples[6] = { 1, 2, 3, 3, 3, 4 };  // 0.45.9: Ultra 4 -> 3 (owner)
            refl.samples = kSamples[reflQuality];
            refl.maxDistance = kLength[reflQuality];
            refl.hitShadows = reflQuality >= 3;  // 0.5.92: High, Ultra (and Insane) only (was Medium too)
            // 0.4.8: GI and RT lamps follow the reflection level too. Ultra = everything at full quality.
            constexpr int kGiScale[6] = { 2, 4, 2, 2, 2, 1 };  // 0.6.87: insane full-res GI (owner)        // 0.5.88: ultra 1 -> 2 (23 ms of the 66); 0.5.92: low/medium 4x4; 0.5.93: medium back to 2x2 (4x4 saved ~1 ms but looked blotchy and crawled)
            constexpr int kGiRays[6] = { 1, 1, 2, 2, 2, 2 };  /* 0.57.8: insane 4 -> 2 (owner; still a cell per pixel) */  /* 0.57.6: medium 1 -> 2 (splotchy, owner) */  /* 0.26.4: ultra 3 -> 2, a trial (about 2 ms of an 8.7 ms pass) */  // insane 4       // 0.5.89: more rays per cell (noise); GI was 2.5 ms on Ultra; 0.6.41: ultra 4 -> 3 (ReSTIR GI reuses samples; GI 7-8.5 ms in the New Atlantis plaza)
            constexpr int kLampShadows[6] = { 2, 1, 2, 4, 8, 8 };  /* 0.5.92: medium 4 -> 2, low 2 -> 1 */    // 0.5.88: 16 -> 8 (the lamp pass caps at 8 anyway)
            refl.giTraceScale = kGiScale[reflQuality];
            refl.giRays = kGiRays[reflQuality];
            refl.localShadowRays = kLampShadows[reflQuality];
            // 0.5.290 (0.6.0 step 5): with the sampled lamp shadows on (bRTLampSampling), fewer lamps need a full shadow ray:
            // the sampled ray, reused across frames and neighbours, covers the rest. High 4 -> 3, Ultra 8 -> 4.
            constexpr int kLampShadowsSampled[6] = { 2, 1, 2, 2, 2, 8 };  // 0.84.1 (P42): High 3 -> 2, Ultra 4 -> 2  // insane: every lamp in the top list traced
            refl.lampShadowsSampled = kLampShadowsSampled[reflQuality];
            // 0.6.85: how far away a screen or sign can light things (P19). Ultra = the most; the list still keeps the 64 that
            // light the most near the camera, so a longer reach only lets big bright far signs in.
            constexpr float kScreenLightRange[6] = { 60.0f, 60.0f, 60.0f, 60.0f, 200.0f, 200.0f };
            refl.screenLightRange = kScreenLightRange[reflQuality];
            // 0.6.121: screens and signs as lights from High up. They cost ~4 ms of the lamp pass on every level (benchmark
            // 2026-12-10), and Low and Medium were barely cheaper than High. bScreenLights=0 still turns them off everywhere.
            refl.screenLights = g_baseRefl.screenLights && reflQuality >= 3;
            refl.screenLightFast = g_baseRefl.screenLightFast && reflQuality < 5;  // 0.27.0: Insane traces every shadow ray
            refl.giBounces = reflQuality >= 5 ? 3 : g_baseRefl.giBounces;  // 0.27.1: Insane = 3 real bounces (owner, told the cost)
        }
        if (shadowQuality >= 0) {  // High = the 0.2.x defaults
            constexpr int kRays[6] = { 0, 2, 2, 2, 8, 8 };  /* 0.64.9: Low to High 2 rays at every pixel (was 4 per 2x2: choppy) */
            constexpr int kScale[6] = { 2, 1, 1, 1, 1, 1 };
            constexpr int kLength[6] = { 0, 1000, 1500, 2000, 4000, 10000 };  // 0.5.88: ultra 10000 -> 4000; 0.6.87: insane 10000
            if (shadowQuality == 0) {
                sun.mode = 0;
            } else {
                if (sun.mode == 0) sun.mode = 2;
                sun.rays = kRays[shadowQuality];
                sun.softScale = kScale[shadowQuality];
                sun.maxDistance = static_cast<float>(kLength[shadowQuality]);
            }
        }
        if (g_appliedRefl != -2) {
            refl.probeAmbient = rt::AdjustReflectionBrightness(1.0f);  // keep PageUp/PageDown changes
            refl.glossRoughScale = rt::AdjustReflectionGloss(0.0f);     // 0.5.24: and the live gloss / strength
            refl.glossStrength = rt::AdjustReflectionStrength(0.0f);
        }
        if (g_benchTweak) g_benchTweak(blas, sun, refl);
        rt::SetBlasSettings(blas);
        rt::SetSunShadowSettings(sun);
        rt::SetReflectionSettings(refl);
        if (reflQuality != g_appliedRefl || shadowQuality != g_appliedShadow)  // 0.5.208
            rt::soak::SettingsSnapshot(std::format("quality ({}): reflections {} -> {}, shadows {} -> {} (0 off, 1 low, 2 medium, 3 high, 4 ultra, 5 insane, -1 custom)",
                source, g_appliedRefl, reflQuality, g_appliedShadow, shadowQuality));
        g_appliedRefl = reflQuality;
        g_appliedShadow = shadowQuality;
        static constexpr const char* kLevel[7] = { "custom", "off", "low", "medium", "high", "ultra", "insane" };
        REX::INFO("Starlight: quality ({}): reflections {} (on {}, 1 ray per {}x{}, length {}, hit shadows {}, characters {} within {}), "
                  "GI 1 cell per {}x{} with {} ray(s), lamp shadows {}, shadows {} (mode {}, {} rays, length {}), RT scene range {}", source,
            kLevel[reflQuality + 1], refl.startOn, refl.traceScale, refl.traceScale, refl.maxDistance, refl.hitShadows, blas.skinSlots,
            blas.skinRadius, refl.giTraceScale, refl.giTraceScale, refl.giRays, refl.rtLampSampling && refl.lampShadowsSampled >= 0 ? (std::min)(refl.localShadowRays, refl.lampShadowsSampled) : refl.localShadowRays, kLevel[shadowQuality + 1], sun.mode,
            sun.rays, sun.maxDistance, blas.tlasCullDistance);
        REX::INFO("Starlight: RT scene: objects smaller than {:.4f} (radius / distance) left out", blas.tlasMinAngle);
        if (g_baselineOff.load() || g_masterOff.load()) ApplyBaselineOff(source);  // 0.5.28; 0.5.77: + F8 off
        else ApplyMenuEffectOffs();  // 0.6.42: the quality sets every effect on again; keep the menu's Off ones off
    }

    // 0.2.36: Gameplay Options (Starlight.esm). Its quest script copies the two options into these globals on every
    // change and save load; the render thread reads them every 30 frames. An ini level of -1 (custom) ignores the menu.
    // 0.5.20: the two option globals are looked up on the game's main thread only (SFSE data-loaded message, then SFSE
    // tasks). Before, a render thread called TESForm::LookupByEditorID every 120 frames until it found them: it walked
    // the game's form table while the main thread was still filling it at startup and at the end of every load. Each load
    // crash of 2026-11-21 came within ~2 s of that lookup (the "Gameplay Options found" line).
    // 0.5.92: one option, Ray Tracing On / Off (global SFRT_RayTracing). It works like F8: Off switches every RT effect
    // off, On switches them back on. Quality comes from the ini (iReflectionQuality / iShadowQuality). Acted on only when
    // the value changes, so F8 still works in between; the first read after a load applies it.
    std::atomic<RE::TESGlobal*> g_optRt{ nullptr };
    std::atomic<bool>           g_optLookupQueued{ false };
    std::atomic<RE::TESGlobal*> g_optQuality{ nullptr };  // 0.6.123: Ray Tracing Quality again, 1 low .. 5 insane
    std::atomic<RE::TESGlobal*> g_optReflAmount{ nullptr };  // 0.6.58: Reflection Amount; 0.6.63: 0 less, 1 medium, 2 maximum (default since 0.6.67)
    // 0.43.16: Reflection Amount is Low / Normal / Maximum. Normal is what Maximum was before (gloss 0.2, strength 3), Low is about
    // half of that, Maximum goes past it (sharper still, strength 8, and the boost also reaches rough surfaces: see LoadSurface).
    std::atomic<int>            g_amountNow{ 2 }, g_refractionNow{ 1 };  // 0.46.7: what the Reflection Amount level / Glass Refraction are now (menu or Numpad), for the hotkeys
    int                         g_refractionIni = 1;  // 0.44.0: [RT] iGlassRefraction, what the menu's Glass Refraction On restores
    float                       g_reflMaxGloss = 0.06f, g_reflMaxStrength = 8.0f;  // ini fReflectionMaxGloss / MaxStrength
    float                       g_reflNormalGloss = 0.2f, g_reflNormalStrength = 3.0f;  // fReflectionNormalGloss / NormalStrength
    float                       g_reflLessGloss = 0.5f, g_reflLessStrength = 1.5f;  // fReflectionLessGloss / LessStrength (Low)
    // 0.45.0: Reflection Amount is 10 equal levels (index 0..9 = level 1..10). Level 1 is the old Low (fReflectionLess*), level 10 the old
    // Maximum (fReflectionMax*); strength steps evenly, gloss steps by an even ratio (it is a multiplier on roughness). The old Default
    // keys (fReflectionNormal*) are no longer used.
    constexpr int kReflLevels = 5;  // 0.46.1: 5 levels (owner); the old level 5 default is now level 3
    void ReflLevelLook(int idx, float& gloss, float& strength)
    {
        // 0.45.3: the middle (level 5, the default) is the look the owner liked as the 0.45.0 level 3 (strength 2.94, gloss 0.312);
        // levels 1-5 step from Low to it, levels 5-10 from it to Maximum. Strength steps evenly, gloss by an even ratio.
        constexpr int   kMid = 2;  // 0.46.1: level 3 = the middle and the default
        constexpr float kMidStrength = 2.9444f, kMidGloss = 0.3120f;
        idx = (std::clamp)(idx, 0, kReflLevels - 1);
        const bool  lower = idx <= kMid;
        const float t = lower ? static_cast<float>(idx) / kMid : static_cast<float>(idx - kMid) / static_cast<float>(kReflLevels - 1 - kMid);
        const float s0 = lower ? g_reflLessStrength : kMidStrength, s1 = lower ? kMidStrength : g_reflMaxStrength;
        const float g0 = lower ? g_reflLessGloss : kMidGloss,       g1 = lower ? kMidGloss : g_reflMaxGloss;
        strength = s0 + (s1 - s0) * t;
        gloss = g0 * std::pow(g1 / g0, t);
    }
    constexpr int kBenchReflLevel = 2;  // 0.46.1: the benchmark's baseline = level 3 (the default)

    void LookupGameOptionsMainThread()
    {
        auto* rt = RE::TESForm::LookupByEditorID<RE::TESGlobal>("SFRT_RayTracing");
        if (rt) {
            std::string effects;
            for (int e = 0; e < kMeCount; ++e) {  // 0.6.42: per-effect On/Off (missing with an older Starlight.esm)
                auto* g = RE::TESForm::LookupByEditorID<RE::TESGlobal>(kMeGlobal[e]);
                g_optEffect[e] = g;
                effects += std::format("{}{} {}", e ? ", " : "", kMeName[e], g ? std::format("{}", g->GetValue()) : std::string("missing"));
            }
            g_optReflAmount = RE::TESForm::LookupByEditorID<RE::TESGlobal>("SFRT_ReflectionAmount");
            auto* quality = RE::TESForm::LookupByEditorID<RE::TESGlobal>("SFRT_RTQuality");  // missing with an older esm
            g_optQuality = quality;
            g_optRt = rt;
            REX::INFO("Starlight: Gameplay Options found (Starlight.esm, main thread): Ray Tracing {}; {}", rt->GetValue(), effects);
        }
        g_optLookupQueued = false;
    }

    void PollGameOptions(std::uint64_t frame)
    {
        static bool reported = false, badValue = false;
        static int last = -1;
        if (frame % 30 != 0) return;
        // 0.6.125: the choices come from OSF Settings when it has our page, else from Starlight.esm's globals.
        // -1 = no such value.
        int rtValue = -1, qualityValue = -1, amountValue = -1, refractionValue = -1, effectValue[kMeCount]{ -1, -1, -1, -1, -1, -1, -1, -1 };
        const char* source = "OSF Settings";
        bool menuStartOff = false;  // 0.116.0: OSF Settings "Start With Ray Tracing Off"
        static_assert(kMeCount == std::size(rt::osf::Values{}.effect));
        if (rt::osf::Values osf; rt::osf::Read(osf)) {
            rtValue = osf.rayTracing;
            menuStartOff = osf.startOff;
            qualityValue = osf.quality;
            amountValue = osf.reflectionAmount;
            refractionValue = osf.glassRefraction ? 1 : 0;  // 0.44.0
            for (int i = 0; i < kMeCount; ++i) effectValue[i] = osf.effect[i];
            // 0.53.0: every key from the OSF menu (rt::osf::kKeyNames order). A key left at the menu's default keeps the ini value, so an ini
            // edit still works; a key changed in the menu wins. 0xFF = cleared = no key.
            struct KeyMap { int* var; int menuDefault; };  // var null = the overlay key
            static const KeyMap kMap[rt::osf::kKeyCount] = {
                { &g_masterKey, VK_F8 }, { nullptr, VK_F7 }, { &g_benchKey, VK_F11 }, { &g_giKey, VK_NUMPAD1 }, { &g_rtLampKey, VK_NUMPAD2 },
                { &g_sunToggleKey, VK_NUMPAD3 }, { &g_thinGlassKey, VK_NUMPAD4 }, { &g_localLightKey, VK_NUMPAD5 }, { &g_thickGlassKey, VK_NUMPAD6 },
                { &g_glassSeparateKey, VK_NUMPAD7 }, { &g_glassReflKey, VK_NUMPAD8 }, { &g_sharpGlassKey, VK_NUMPAD9 },
                { &g_reflectDebugKey, VK_NUMPAD0 }, { &g_probeKey, VK_DECIMAL }, { &g_pixCaptureKey, 0 }, { &g_litTestKey, 0 }, { &g_skipCycleKey, 0 },
                { &g_aoKey, VK_DIVIDE } };
            static int iniKey[rt::osf::kKeyCount];
            static int lastKey[rt::osf::kKeyCount];
            static bool keysInit = false;
            if (!keysInit) {  // the globals still hold the ini values the first time we get here
                keysInit = true;
                for (int i = 0; i < rt::osf::kKeyCount; ++i) { iniKey[i] = kMap[i].var ? *kMap[i].var : g_overlaySettings.key; lastKey[i] = -2; }
            }
            bool changedKeys = false;
            for (int i = 0; i < rt::osf::kKeyCount; ++i) {
                const int menu = osf.key[i];
                if (menu < 0) continue;  // not delivered
                if (g_showcase && i != 0) continue;  // 0.109.1: only F8 stays
                const int use = menu != kMap[i].menuDefault ? menu : iniKey[i];
                if (kMap[i].var) *kMap[i].var = use; else rt::overlay::SetKey(use);
                if (use != lastKey[i]) { lastKey[i] = use; changedKeys = true; }
            }
            if (changedKeys) {
                std::string list;
                for (int i = 0; i < rt::osf::kKeyCount; ++i) if (lastKey[i] != iniKey[i] && lastKey[i] != -2) list += std::format(" {}={:#x}", rt::osf::kKeyNames[i], lastKey[i]);
                REX::INFO("Starlight: [keys] from OSF Settings, changed from the ini:{}", list.empty() ? " none" : list);
            }
        } else {
            source = "Gameplay Options";
            RE::TESGlobal* rtOpt = g_optRt.load();
            if (!rtOpt) {
                // Not found at data load: ask the main thread to look again now and then (never from this thread).
                if (frame % 600 == 0 && !g_optLookupQueued.exchange(true)) {
                    if (const auto* tasks = SFSE::GetTaskInterface()) {
                        tasks->AddTask([] { LookupGameOptionsMainThread(); });
                    } else {
                        g_optLookupQueued = false;
                    }
                }
                if (!reported && frame >= 3600) {
                    reported = true;
                    REX::INFO("Starlight: Starlight.esm not active, no Gameplay Options switch (F8 and the ini only)");
                }
                return;
            }
            const float v = rtOpt->GetValue();
            if (!(v >= -0.01f && v <= 1.01f) || std::abs(v - std::round(v)) > 0.01f) {
                if (!badValue) {
                    badValue = true;
                    REX::WARN("Starlight: Gameplay Options global holds {}, not 0 or 1; ignoring the menu", v);
                }
                return;
            }
            rtValue = static_cast<int>(std::lround(v));
            const auto whole = [](RE::TESGlobal* g, float lo, float hi) {
                if (!g) return -1;
                const float x = g->GetValue();
                return x >= lo - 0.01f && x <= hi + 0.01f ? static_cast<int>(std::lround(x)) : -1;
            };
            qualityValue = whole(g_optQuality.load(), 1.0f, 5.0f);  // 0.27.0: 5 = Insane
            amountValue = whole(g_optReflAmount.load(), 0.0f, 4.0f);  // 0.46.1: 0..4 = levels 1..5
            for (int i = 0; i < kMeCount; ++i) effectValue[i] = whole(g_optEffect[i].load(), 0.0f, 1.0f);
        }
        // 0.6.123: Ray Tracing Quality (1..5) sets both levels, unless the ini says -1 (custom). Acted on when the menu's
        // value changes (the benchmark changes levels itself and must not be overruled). An ini level of 5 (Insane) also stands
        // until the menu is changed.
        {
            static int lastQuality = -1;
            const int ql = qualityValue;
            if (ql >= 1 && ql != lastQuality) {
                const bool first = lastQuality < 0;
                lastQuality = ql;
                const auto pick = [&](int ini) { return ini < 0 || (first && ini == 5) ? ini : ql; };
                const int r = pick(g_iniReflQuality), sh = pick(g_iniShadowQuality);
                REX::INFO("Starlight: {}: Ray Tracing Quality {}", source, ql);
                if (r != g_appliedRefl || sh != g_appliedShadow) ApplyQuality(r, sh, source);
            }
        }
        // 0.6.58: Reflection Amount. Default = the ini's gloss / strength; Less and Maximum = their own ini values. Acted on when the
        // value changes (so the live gloss / strength keys still work in between). Quality changes keep the live look.
        {
            static int lastAmount = -1;  // 0.43.16: Normal has its own values now, so the first read applies it
            if (amountValue >= 0 && amountValue != lastAmount) {
                lastAmount = amountValue;
                g_amountNow = amountValue;
                const std::string name = std::format("level {} of {}", lastAmount + 1, kReflLevels);
                float gloss = 0.0f, strength = 0.0f;
                ReflLevelLook(lastAmount, gloss, strength);
                rt::SetReflectionLook(gloss, strength);
                REX::INFO("Starlight: {}: Reflection Amount {} (gloss {}, strength {})", source, name, gloss, strength);
                rt::soak::SettingsSnapshot(std::format("{}: Reflection Amount {}", source, name));
            }
        }
        // 0.44.0: Glass Refraction On / Off (OSF Settings page only). First read: only an Off does something, so the ini's mode
        // (0 off, 1 window pane, 2 thick) stands until the menu says otherwise; On restores the ini's mode (the window pane if the ini says 0).
        {
            static int lastRefraction = 1;
            if (refractionValue >= 0 && refractionValue != lastRefraction) {
                lastRefraction = refractionValue;
                g_refractionNow = refractionValue;
                const int mode = refractionValue ? (g_refractionIni > 0 ? g_refractionIni : 1) : 0;
                rt::SetGlassRefraction(mode);
                REX::INFO("Starlight: {}: Glass Refraction {} (mode {})", source, refractionValue ? "On" : "Off", mode);
                rt::soak::SettingsSnapshot(std::format("{}: Glass Refraction {}", source, refractionValue ? "On" : "Off"));
            }
        }
        // 0.6.42: per-effect On/Off. Acted on when a value changes (first read: only an Off does something, so the ini's
        // choices stand until the menu says otherwise).
        static int lastEffect[kMeCount]{ 1, 1, 1, 1, 1, 1, 1, 1 };
        for (int e = 0; e < kMeCount; ++e) {
            const int eon = effectValue[e];
            if (eon < 0) continue;
            if (const std::uint32_t bit = 1u << e; (g_menuOffPending.fetch_and(~bit) & bit) != 0) {
                // 0.64.3: AMD players saw Bounce Lighting and RT Lamps as On and had to switch them Off, then On.
                // Gameplay Options can't be set from here (its globals are copies of the menu).
                if (std::string_view(source) == "OSF Settings") {
                    rt::osf::SetEffect(e, false);
                    g_menuForcedOff |= bit;
                    lastEffect[e] = 0;
                    continue;
                }
            }
            if (eon == lastEffect[e]) continue;
            lastEffect[e] = eon;
            g_menuEffectOn[e] = eon != 0;
            const bool allOff = g_masterOff.load() || g_baselineOff.load();
            REX::INFO("Starlight: {}: {} {}{}", source, kMeName[e], eon ? "On" : "Off", allOff ? " (applied when Ray Tracing is back on)" : "");
            rt::soak::SettingsSnapshot(std::format("{}: {} {}", source, kMeName[e], eon ? "On" : "Off"));
            if (!allOff) {
                SetMenuEffect(e, eon != 0);
                ApplyMenuEffectOffs();  // 0.6.124: Glass On does nothing on the Low level
            } else {  // what F8 / the Ray Tracing option restores
                MasterState& m = g_masterSaved;
                switch (e) {
                case kMeRefl: m.refl = eon ? 5 : 0; break;
                case kMeGi: m.gi = eon; break;
                case kMeLamps: m.lamps = eon; break;
                case kMeSun: m.sun = eon ? (g_baseSun.mode ? g_baseSun.mode : 2) : 0; break;
                case kMeGlass:
                    m.glass = eon;
                    if (eon && g_glassTweaks.saved) {
                        m.hideGlassProbe = g_glassTweaks.hide;
                        m.sharpGlass = g_glassTweaks.sharp;
                        m.skipThickGlass = g_glassTweaks.skip;
                        g_glassTweaks.saved = false;
                    }
                    break;
                case kMeRr: m.rrPaused = !eon; break;
                case kMeWater: SetMenuEffect(e, eon != 0); break;  // F8 turns water off through thin glass
                case kMeAo: SetMenuEffect(e, eon != 0); break;     // AO only runs after GI or RT lamps, which F8 has off
                default: break;
                }
            }
        }
        int on = rtValue;
        // 0.115.1 / 0.116.0: bStartAllOff=1 or the menu's "Start With Ray Tracing Off" also wins over a menu saved as On, once, at
        // the first read from either source. The player turns it on in the menu or with the on/off key.
        static bool s_seenOsf = false, s_seenOptions = false;
        const bool fromOsf = std::string_view(source) == "OSF Settings";
        if (on >= 0 && !std::exchange(fromOsf ? s_seenOsf : s_seenOptions, true) && (g_baselineOff.load() || menuStartOff)) {
            if (!g_baselineOff.load() && !g_masterOff.load()) {
                g_baselineOff = true;
                ApplyBaselineOff("start with ray tracing off");
            }
            if (on == 1) {
                if (fromOsf) {
                    rt::osf::SetRayTracing(false);  // the page shows what is running
                    on = last = 0;                  // no On request follows (0.115.1 sent one and switched it back on)
                    REX::INFO("Starlight: ray tracing stays off at start; the menu's switch is set to Off");
                } else {  // Gameplay Options can't be set from here: its switch still reads On
                    last = 1;
                    REX::INFO("Starlight: ray tracing stays off at start (switch the menu Off then On, or press the on/off key)");
                }
            }
        }
        if (on != last) {
            last = on;
            REX::INFO("Starlight: {}: Ray Tracing {}", source, on ? "On" : "Off");
            g_menuRtRequest = on;
        }
    }
    std::string Plain(const wchar_t* w)
    {
        std::string o;
        for (; w && *w; ++w) o.push_back(*w < 128 ? static_cast<char>(*w) : '?');
        return o;
    }

    // 0.51.0: a key setting can be a name ("F9", "Numpad3", "Insert", "A", "None") or a Windows virtual-key number (120, 0x78).
    // 0, "None" and "Off" mean no key. An unreadable value keeps the default and is logged.
    int ReadKey(const wchar_t* section, const wchar_t* name, int def, const std::wstring& ini)
    {
        wchar_t buf[64]{};
        GetPrivateProfileStringW(section, name, L"", buf, 64, ini.c_str());
        std::wstring v(buf);
        while (!v.empty() && iswspace(v.back())) v.pop_back();
        while (!v.empty() && iswspace(v.front())) v.erase(v.begin());
        const auto semi = v.find(L';');
        if (semi != std::wstring::npos) { v.erase(semi); while (!v.empty() && iswspace(v.back())) v.pop_back(); }
        if (v.empty()) return def;
        std::wstring k;
        for (wchar_t c : v) if (c != L' ' && c != L'_' && c != L'-') k.push_back(static_cast<wchar_t>(towlower(c)));
        // 0.52.0: modifiers, "Shift+F8", "Ctrl+Alt+F9": bits 0x100 Shift, 0x200 Ctrl, 0x400 Alt above the key code.
        int mods = 0;
        for (bool again = true; again;) {
            again = false;
            for (const auto& [pre, bit] : { std::pair<const wchar_t*, int>{ L"shift+", 0x100 }, { L"ctrl+", 0x200 }, { L"control+", 0x200 }, { L"alt+", 0x400 } }) {
                const std::size_t n = wcslen(pre);
                if (k.size() > n && k.compare(0, n, pre) == 0) { mods |= bit; k.erase(0, n); again = true; }
            }
        }
        const auto fin = [&](int c) { return c ? (c | mods) : 0; };
        if (k.size() == 1 && k[0] == L'0') return 0;
        if (k.size() > 1 || !iswdigit(k[0])) {
            wchar_t* endp = nullptr;
            const long num = wcstol(k.c_str(), &endp, 0);
            if (endp && endp != k.c_str() && *endp == 0) return fin(static_cast<int>(num));
        }
        if (k == L"none" || k == L"off" || k == L"no" || k == L"disabled") return 0;
        if (k.size() == 1 && ((k[0] >= L'a' && k[0] <= L'z') || (k[0] >= L'0' && k[0] <= L'9'))) return fin(static_cast<int>(towupper(k[0])));
        if ((k[0] == L'f') && k.size() <= 3) {
            const int n = _wtoi(k.c_str() + 1);
            if (n >= 1 && n <= 24) return fin(VK_F1 + n - 1);
        }
        std::wstring np = k;
        if (np.rfind(L"numpad", 0) == 0) np = np.substr(6); else if (np.rfind(L"num", 0) == 0) np = np.substr(3); else np.clear();
        if (np.size() == 1 && np[0] >= L'0' && np[0] <= L'9') return fin(VK_NUMPAD0 + (np[0] - L'0'));
        static const std::pair<const wchar_t*, int> names[] = {
            { L"multiply", VK_MULTIPLY }, { L"add", VK_ADD }, { L"plus", VK_ADD }, { L"subtract", VK_SUBTRACT }, { L"minus", VK_SUBTRACT },
            { L"decimal", VK_DECIMAL }, { L"period", VK_DECIMAL }, { L"divide", VK_DIVIDE },
            { L"insert", VK_INSERT }, { L"ins", VK_INSERT }, { L"delete", VK_DELETE }, { L"del", VK_DELETE }, { L"home", VK_HOME }, { L"end", VK_END },
            { L"pageup", VK_PRIOR }, { L"pgup", VK_PRIOR }, { L"pagedown", VK_NEXT }, { L"pgdn", VK_NEXT },
            { L"up", VK_UP }, { L"down", VK_DOWN }, { L"left", VK_LEFT }, { L"right", VK_RIGHT },
            { L"tab", VK_TAB }, { L"space", VK_SPACE }, { L"backspace", VK_BACK }, { L"enter", VK_RETURN }, { L"return", VK_RETURN },
            { L"escape", VK_ESCAPE }, { L"esc", VK_ESCAPE }, { L"pause", VK_PAUSE }, { L"scrolllock", VK_SCROLL }, { L"capslock", VK_CAPITAL },
            { L"printscreen", VK_SNAPSHOT }, { L"numlock", VK_NUMLOCK },
            { L"semicolon", VK_OEM_1 }, { L"equals", VK_OEM_PLUS }, { L"comma", VK_OEM_COMMA }, { L"dash", VK_OEM_MINUS },
            { L"slash", VK_OEM_2 }, { L"tilde", VK_OEM_3 }, { L"grave", VK_OEM_3 }, { L"backtick", VK_OEM_3 },
            { L"openbracket", VK_OEM_4 }, { L"backslash", VK_OEM_5 }, { L"closebracket", VK_OEM_6 }, { L"quote", VK_OEM_7 },
        };
        for (const auto& [nm, code] : names) if (k == nm) return fin(code);
        REX::WARN("Starlight: [keys] {} = '{}' is not a key name or number; keeping the default ({})", Plain(name), Plain(v.c_str()), def);
        return def;
    }

    void LoadSettingsAndTools()
    {
        const auto ini = (PluginDirectory() / L"Starlight.ini").wstring();
        const bool pix = GetPrivateProfileIntW(L"Debug", L"bLoadPixGpuCapturer", 0, ini.c_str()) != 0;
        g_pixCaptureKey = ReadKey(L"Debug", L"iPixCaptureKey", 0, ini);
        g_maskTestMode = static_cast<int>(GetPrivateProfileIntW(L"Debug", L"iMaskTest", 0, ini.c_str()));
        g_maskTestCell = static_cast<int>(GetPrivateProfileIntW(L"Debug", L"iMaskTestCell", 64, ini.c_str()));
        REX::INFO("Starlight: settings bLoadPixGpuCapturer={} iPixCaptureKey={:#x} iMaskTest={} iMaskTestCell={}",
            pix, g_pixCaptureKey, g_maskTestMode, g_maskTestCell);
        if (pix) {
            LoadPixGpuCapturer();
            ResolvePixExports();
        }
        rt::BlasSettings blas;
        blas.enabled = GetPrivateProfileIntW(L"RT", L"bEnableBLAS", 1, ini.c_str()) != 0;
        blas.buildsPerFrame = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iBlasBuildsPerFrame", 128, ini.c_str()));
        blas.buildsAfterLoad = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iBlasBuildsAfterLoad", 128, ini.c_str()));  // 0.49.2; 0.63.1: 32; 0.64.5: 128
        blas.skinGuard = GetPrivateProfileIntW(L"RT", L"bCharacterShadowGuard", 1, ini.c_str()) != 0;  // 0.5.215
        blas.charBlocks = GetPrivateProfileIntW(L"RT", L"bCharacterMemoryBlocks", 1, ini.c_str()) != 0;  // 0.106.1
        REX::INFO("Starlight: settings [RT] bCharacterMemoryBlocks={}", blas.charBlocks ? 1 : 0);
        blas.refitEvery = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iRefitCharacters", 8, ini.c_str()));  // 0.81.0 (P72); 0.83.3: on by default
        blas.holdScene = GetPrivateProfileIntW(L"RT", L"bHoldSceneChanges", 1, ini.c_str()) != 0;  // 0.5.216
        g_dropLeftovers = GetPrivateProfileIntW(L"RT", L"bDropLeftoversIndoors", 1, ini.c_str()) != 0;  // 0.37.20
        blas.budgetMB = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iBlasBudgetMB", 2048, ini.c_str()));
        blas.compact = GetPrivateProfileIntW(L"RT", L"bCompactBlas", 1, ini.c_str()) != 0;  // 0.25.0
        blas.tlasEnabled = GetPrivateProfileIntW(L"RT", L"bEnableTLAS", 1, ini.c_str()) != 0;
        blas.poolOnly = GetPrivateProfileIntW(L"RT", L"bBlasPoolOnly", 0, ini.c_str()) != 0;  // 0.1.27: default 0
        blas.tlasMaxInstances = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iTlasMaxInstances", 524288, ini.c_str()));
        blas.tlasCullDistance = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iTlasCullDistance", 1500, ini.c_str()));
        blas.scanInterval = (std::max)(1, static_cast<int>(GetPrivateProfileIntW(L"RT", L"iBlasScanInterval", 10, ini.c_str())));  // 0.5.11
        blas.skinRadius = static_cast<float>(GetPrivateProfileIntW(L"RT", L"iSkinnedRadius", 20, ini.c_str()));
        blas.skinSlots = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iSkinnedMax", 32, ini.c_str()));
        // 0.2.34: quality levels. -1 = custom (the individual settings below), 0 off, 1 low, 2 medium, 3 high, 4 ultra, 5 insane (0.6.87).
        const int reflQuality = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iReflectionQuality", 2, ini.c_str())), -1, 5);
        const int shadowQuality = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iShadowQuality", 2, ini.c_str())), -1, 5);
        blas.tlasMaxExtent = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iTlasMaxInstanceSize", 1000, ini.c_str()));
        {  // 0.5.100: -1 = follow the quality level; 0 = off
            wchar_t buf[32]{};
            GetPrivateProfileStringW(L"RT", L"fTlasMinScreenSize", L"-1", buf, 32, ini.c_str());
            g_iniMinAngle = static_cast<float>(_wtof(buf));
            blas.tlasMinAngle = g_iniMinAngle >= 0.0f ? g_iniMinAngle : blas.tlasMinAngle;
        }
        {  // 0.5.106: after-load timing
            wchar_t a[32]{}, b[32]{};
            GetPrivateProfileStringW(L"RT", L"fRtSettleSeconds", L"3", a, 32, ini.c_str());
            GetPrivateProfileStringW(L"RT", L"fRtFadeSeconds", L"1", b, 32, ini.c_str());
            rt::SetLoadTiming(static_cast<float>(_wtof(a)), static_cast<float>(_wtof(b)));
            rt::SetFastReturn(GetPrivateProfileIntW(L"RT", L"bRtFastReturn", 0, ini.c_str()) != 0);  // 0.42.0; 0.48.7: off (load hangs); 0.49.6: on; 0.63.1: off again (load hangs)
            const bool staged = GetPrivateProfileIntW(L"RT", L"bRtStagedReturn", 1, ini.c_str()) != 0;  // 0.62.14
            rt::SetStagedReturn(staged);
            const bool nearFirst = GetPrivateProfileIntW(L"RT", L"bRtNearFirst", 0, ini.c_str()) != 0;  // 0.64.0; 0.64.5: off (load hangs)
            rt::SetNearFirst(nearFirst);
            rt::SetTerrain(GetPrivateProfileIntW(L"RT", L"bTerrain", 1, ini.c_str()) != 0);  // 0.65.0
            rt::SetFastTlasBuild(GetPrivateProfileIntW(L"RT", L"bFastSceneBuild", 0, ini.c_str()) != 0);  // 0.71.0
            REX::INFO("Starlight: after a load: near meshes first {} (only used without fast return)", nearFirst ? "on" : "off");
            REX::INFO("Starlight: after a load: staged return {} (only used without fast return)", staged ? "on" : "off");
            REX::INFO("Starlight: after a load: wait {} s once the scene is ready, then fade in over {} s", static_cast<float>(_wtof(a)), static_cast<float>(_wtof(b)));
        }
        blas.alphaTest = GetPrivateProfileIntW(L"RT", L"bAlphaTest", 1, ini.c_str()) != 0;
        blas.glassSeparate = GetPrivateProfileIntW(L"RT", L"bGlassSeparate", 1, ini.c_str()) != 0;  // 0.2.44
        g_glassSeparateKey = ReadKey(L"RT", L"iGlassSeparateKey", VK_NUMPAD7, ini);
        g_skipThickGlassLayer = GetPrivateProfileIntW(L"RT", L"bHideThickGlassLayer", 1, ini.c_str()) != 0;  // 0.2.48
        g_thickGlassKey = ReadKey(L"RT", L"iThickGlassLayerKey", VK_NUMPAD6, ini);
        g_replaceGameSunShadows = static_cast<int>(GetPrivateProfileIntW(L"RT", L"bReplaceGameSunShadows", 2, ini.c_str()));
        const UINT sunMaps = GetPrivateProfileIntW(L"RT", L"bIndoorGameSunMaps", 1, ini.c_str());
        g_indoorSunMaps = sunMaps != 0;  // 0.6.153
        // 0.37.10: the roof check only with 2. Walking under New Atlantis walkway arches it switched the game's sun maps on
        // and off (owner's recording 2026-12-12: sunlit ground going dark in one frame).
        g_roofSunMaps = sunMaps >= 2;
        rt::SetCoverCheck(g_roofSunMaps);  // 0.24.13
        if (g_replaceGameSunShadows == 1 || g_replaceGameSunShadows == 4) g_replaceGameSunShadows = 2;  // 0.6.98: mode 4 removed (leaked video memory)  // 0.2.21: the SceneShadowData patch is gone
        g_baseBlas = blas;
        rt::SunShadowSettings sun;
        sun.mode = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iSunShadows", 0, ini.c_str()));
        sun.maxDistance = static_cast<float>(GetPrivateProfileIntW(L"RT", L"iSunRayLength", 2000, ini.c_str()));
        sun.biasBase = static_cast<float>(GetPrivateProfileIntW(L"RT", L"iSunBiasCm", 10, ini.c_str())) / 100.0f;
        sun.biasPerUnit = static_cast<float>(GetPrivateProfileIntW(L"RT", L"iSunBiasPerKm", 2, ini.c_str())) / 1000.0f;
        {
            wchar_t dsBuf[32]{};  // 0.6.19
            GetPrivateProfileStringW(L"RT", L"fRTDepthScale", L"0.99", dsBuf, 32, ini.c_str());
            sun.depthScale = (std::clamp)(static_cast<float>(_wtof(dsBuf)), 0.9f, 1.1f);
            GetPrivateProfileStringW(L"RT", L"fSunShadowTemporal", L"0.2", dsBuf, 32, ini.c_str());  // 0.6.25
            sun.temporalBlend = (std::clamp)(static_cast<float>(_wtof(dsBuf)), 0.0f, 1.0f);
        }
        sun.soft = GetPrivateProfileIntW(L"RT", L"bSoftShadows", 1, ini.c_str()) != 0;
        sun.rays = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iSunShadowRays", 4, ini.c_str()));
        sun.maxBlurPx = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iSoftShadowMaxBlur", 4, ini.c_str()));
        sun.softScale = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iSoftShadowScale", 2, ini.c_str()));
        sun.phantomDetect = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"bPhantomDetect", 2, ini.c_str())), 0, 2);  // 0.5.134; 0.5.153: 2 = family 12 only
        {
            wchar_t buf[32]{};
            GetPrivateProfileStringW(L"RT", L"fSunAngularRadiusDeg", L"0.15", buf, 32, ini.c_str());
            sun.sunRadiusDeg = static_cast<float>(_wtof(buf));
        }
        g_hideGlassProbe = GetPrivateProfileIntW(L"RT", L"bHideGameGlassReflections", 1, ini.c_str()) != 0;  // 0.2.39 (G2)
        g_hideGameCubemaps = GetPrivateProfileIntW(L"RT", L"bHideGameCubemaps", 1, ini.c_str()) != 0;  // 0.5.130
        g_glassReflKey = ReadKey(L"RT", L"iGlassReflectionKey", VK_NUMPAD8, ini);
        g_sharpGlass = GetPrivateProfileIntW(L"RT", L"bSharpGlass", 1, ini.c_str()) != 0;  // 0.2.42
        g_sharpGlassKey = ReadKey(L"RT", L"iSharpGlassKey", VK_NUMPAD9, ini);
        REX::INFO("Starlight: settings bHideGameGlassReflections={} iGlassReflectionKey={:#x} bSharpGlass={} iSharpGlassKey={:#x}",
            g_hideGlassProbe.load(), g_glassReflKey, g_sharpGlass.load(), g_sharpGlassKey);
        g_litTestKey = ReadKey(L"Debug", L"iLitTestKey", 0, ini);
        g_skipCycleKey = ReadKey(L"Debug", L"iSkipPassKey", 0, ini);
        rt::EnableDred(GetPrivateProfileIntW(L"Debug", L"bDred", 1, ini.c_str()) != 0);
        rt::timer::SetEnabled(GetPrivateProfileIntW(L"Debug", L"bProfiler", 1, ini.c_str()) != 0);
        REX::INFO("Starlight: settings bSoftShadows={} iSunShadowRays={} fSunAngularRadiusDeg={} iSoftShadowMaxBlur={}",
            sun.soft, sun.rays, sun.sunRadiusDeg, sun.maxBlurPx);
        g_baseSun = sun;
        g_sunToggleKey = ReadKey(L"RT", L"iSunToggleKey", VK_NUMPAD3, ini);
        g_probeKey = ReadKey(L"Debug", L"iProbeKey", VK_DECIMAL, ini);
        g_resetOnLoad = GetPrivateProfileIntW(L"RT", L"bResetOnLoad", 1, ini.c_str()) != 0;  // 0.6.65
        g_verboseLog = GetPrivateProfileIntW(L"Debug", L"bVerboseLog", 0, ini.c_str()) != 0;  // 0.5.156
        g_hitNoGameBuffers = GetPrivateProfileIntW(L"Debug", L"bHitNoGameBuffers", 0, ini.c_str()) != 0;  // 0.48.15
        if (g_hitNoGameBuffers) REX::WARN("Starlight: bHitNoGameBuffers=1: ray hits read no game textures or vertex buffers (test setting)");
        {
            // 0.5.205: soak monitor ([Soak] section): a second log for long test runs, read by tools\soak_report.py
            rt::soak::Settings soak;
            soak.enabled = GetPrivateProfileIntW(L"Soak", L"bSoakMonitor", 1, ini.c_str()) != 0;  // 0.44.6: on by default (no pictures), the last 5 runs are kept
            soak.sweepSeconds = static_cast<int>(GetPrivateProfileIntW(L"Soak", L"iSoakSweepSeconds", 10, ini.c_str()));
            soak.probeGapSeconds = static_cast<int>(GetPrivateProfileIntW(L"Soak", L"iSoakProbeGapSeconds", 3, ini.c_str()));
            wchar_t sbuf[32]{};
            GetPrivateProfileStringW(L"Soak", L"fSoakPopStep", L"0.20", sbuf, 32, ini.c_str());
            soak.popStep = std::clamp(static_cast<float>(_wtof(sbuf)), 0.05f, 0.9f);
            GetPrivateProfileStringW(L"Soak", L"fSoakLightStep", L"1.0", sbuf, 32, ini.c_str());  // 0.5.208
            soak.lightStep = std::clamp(static_cast<float>(_wtof(sbuf)), 0.25f, 4.0f);
            soak.pictureGapSeconds = static_cast<int>(GetPrivateProfileIntW(L"Soak", L"iSoakPictureGapSeconds", -1, ini.c_str()));
            soak.maxPictures = static_cast<int>(GetPrivateProfileIntW(L"Soak", L"iSoakMaxPictures", 400, ini.c_str()));
            soak.thumbnails = GetPrivateProfileIntW(L"Soak", L"bSoakThumbnails", 0, ini.c_str()) != 0;  // 0.5.209; 0.62.12: off unless the ini asks (last pass in several load hangs)
            soak.characterSizes = GetPrivateProfileIntW(L"Soak", L"bSoakCharacterSizes", 1, ini.c_str()) != 0;
            soak.gameState = GetPrivateProfileIntW(L"Soak", L"bSoakGameState", 1, ini.c_str()) != 0;
            REX::INFO("Starlight: settings [Soak] bSoakMonitor={} iSoakSweepSeconds={} iSoakProbeGapSeconds={} fSoakPopStep={:.2f}",
                soak.enabled, soak.sweepSeconds, soak.probeGapSeconds, soak.popStep);
            if (soak.enabled) {
                if (const auto dir = SFSE::log::log_directory()) rt::soak::Init(*dir, soak, ini);
            }
        }
        {
            // 0.5.206: overlay window ([Overlay] section), opened at the first frame
            auto& o = g_overlaySettings;
            // 0.6.67: developers only. The window exists only when an empty file "Starlight.dev" sits next to the ini; released
            // copies don't have it, so no ini setting brings the overlay back for users.
            g_devCopy = GetFileAttributesW((ini.substr(0, ini.find_last_of(L"\\/") + 1) + L"Starlight.dev").c_str()) != INVALID_FILE_ATTRIBUTES;
            g_showcase = GetFileAttributesW((ini.substr(0, ini.find_last_of(L"\\/") + 1) + L"Starlight.showcase").c_str()) != INVALID_FILE_ATTRIBUTES;
            if (g_showcase) REX::INFO("Starlight: Showcase: keys are F8 and the numpad (live comparison), nothing else");
            o.enabled = g_devCopy && GetPrivateProfileIntW(L"Overlay", L"bOverlay", 1, ini.c_str()) != 0;
            o.key = ReadKey(L"Overlay", L"iOverlayKey", VK_F7, ini);
            o.startVisible = GetPrivateProfileIntW(L"Overlay", L"bOverlayStartVisible", 1, ini.c_str()) != 0;
            o.hideWhenGameInactive = GetPrivateProfileIntW(L"Overlay", L"bOverlayHideWhenGameInactive", 1, ini.c_str()) != 0;
            wchar_t obuf[32]{};
            GetPrivateProfileStringW(L"Overlay", L"fOverlayOpacity", L"0.88", obuf, 32, ini.c_str());
            o.opacity = static_cast<float>(_wtof(obuf));
            o.x = static_cast<int>(GetPrivateProfileIntW(L"Overlay", L"iOverlayX", -1, ini.c_str()));
            o.y = static_cast<int>(GetPrivateProfileIntW(L"Overlay", L"iOverlayY", -1, ini.c_str()));
            o.w = static_cast<int>(GetPrivateProfileIntW(L"Overlay", L"iOverlayWidth", 620, ini.c_str()));
            o.h = static_cast<int>(GetPrivateProfileIntW(L"Overlay", L"iOverlayHeight", 820, ini.c_str()));
            o.ini = ini;
            REX::INFO("Starlight: settings [Overlay] bOverlay={} iOverlayKey={:#x} bOverlayStartVisible={} fOverlayOpacity={:.2f}",
                o.enabled, o.key, o.startVisible, o.opacity);
        }
        g_reflectDebugKey = ReadKey(L"Debug", L"iReflectionDebugKey", VK_NUMPAD0, ini);
        {
            rt::ReflectionSettings refl;
            wchar_t buf[32]{};
            GetPrivateProfileStringW(L"Debug", L"fReflectionDebugScale", L"1.0", buf, 32, ini.c_str());
            refl.debugScale = static_cast<float>(_wtof(buf));
            refl.debugViews = GetPrivateProfileIntW(L"Debug", L"bReflectionDebugViews", 0, ini.c_str()) != 0;  // 0.5.231
            refl.maxDistance = static_cast<float>(GetPrivateProfileIntW(L"RT", L"iReflectionRayLength", 3000, ini.c_str()));
            GetPrivateProfileStringW(L"Debug", L"fReflectionSunIntensity", L"1.0", buf, 32, ini.c_str());
            refl.sunIntensity = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"Debug", L"fReflectionAmbient", L"0.15", buf, 32, ini.c_str());
            refl.ambient = static_cast<float>(_wtof(buf));
            // 0.2.27 (R4)
            refl.startOn = GetPrivateProfileIntW(L"RT", L"iReflections", 1, ini.c_str()) != 0;
            GetPrivateProfileStringW(L"RT", L"fReflectionFadeStart", L"0.45", buf, 32, ini.c_str());
            refl.fadeStart = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fReflectionFadeEnd", L"0.7", buf, 32, ini.c_str());
            refl.fadeEnd = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fReflectionBlurPx", L"10", buf, 32, ini.c_str());
            refl.blurPx = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fReflectionGloss", L"0.46", buf, 32, ini.c_str());  // 0.5.24
            refl.glossRoughScale = (std::clamp)(static_cast<float>(_wtof(buf)), 0.2f, 1.0f);
            GetPrivateProfileStringW(L"RT", L"fReflectionStrength", L"1.56", buf, 32, ini.c_str());  // 0.5.133: default 0.5 -> 1
            refl.glossStrength = (std::clamp)(static_cast<float>(_wtof(buf)), 0.5f, 3.0f);
            GetPrivateProfileStringW(L"RT", L"fReflectionLessGloss", L"0.5", buf, 32, ini.c_str());  // 0.6.63: menu Less; 0.43.16: Low
            g_reflLessGloss = (std::clamp)(static_cast<float>(_wtof(buf)), 0.2f, 1.0f);
            GetPrivateProfileStringW(L"RT", L"fReflectionLessStrength", L"1.5", buf, 32, ini.c_str());
            g_reflLessStrength = (std::clamp)(static_cast<float>(_wtof(buf)), 0.5f, 3.0f);
            GetPrivateProfileStringW(L"RT", L"fReflectionNormalGloss", L"0.2", buf, 32, ini.c_str());  // 0.43.16: menu Normal
            g_reflNormalGloss = (std::clamp)(static_cast<float>(_wtof(buf)), 0.2f, 1.0f);
            GetPrivateProfileStringW(L"RT", L"fReflectionNormalStrength", L"3.0", buf, 32, ini.c_str());
            g_reflNormalStrength = (std::clamp)(static_cast<float>(_wtof(buf)), 0.5f, 3.0f);
            GetPrivateProfileStringW(L"RT", L"fReflectionMaxGloss", L"0.06", buf, 32, ini.c_str());  // 0.6.58: menu Maximum; 0.43.16: past the old limits
            g_reflMaxGloss = (std::clamp)(static_cast<float>(_wtof(buf)), 0.03f, 1.0f);
            GetPrivateProfileStringW(L"RT", L"fReflectionMaxStrength", L"8.0", buf, 32, ini.c_str());
            g_reflMaxStrength = (std::clamp)(static_cast<float>(_wtof(buf)), 0.5f, 10.0f);
            refl.replaceAll = GetPrivateProfileIntW(L"RT", L"bReplaceGameReflections", 1, ini.c_str()) != 0;
            GetPrivateProfileStringW(L"RT", L"fReflectionProbeAmbient", L"2.5", buf, 32, ini.c_str());
            refl.probeAmbient = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fReflectionMinWeight", L"0.045", buf, 32, ini.c_str());
            refl.minWeight = static_cast<float>(_wtof(buf));
            refl.traceScale = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iReflectionTraceScale", 2, ini.c_str())), 1, 2);
            g_halfRateRefl = GetPrivateProfileIntW(L"RT", L"bHalfRateReflections", 0, ini.c_str()) != 0;  // 0.70.0
            refl.hitShadows = GetPrivateProfileIntW(L"RT", L"bReflectionHitShadows", 1, ini.c_str()) != 0;
            refl.smoothGlassTypes = static_cast<unsigned>(GetPrivateProfileIntW(L"RT", L"iSmoothGlassTypes", 4, ini.c_str()));  // 0.2.46
            GetPrivateProfileStringW(L"RT", L"fGlassRoughnessScale", L"0.0", buf, 32, ini.c_str());
            refl.glassRoughScale = static_cast<float>(_wtof(buf));
            refl.thinGlass = GetPrivateProfileIntW(L"RT", L"bThinGlassReflections", 1, ini.c_str()) != 0 ? 1 : 0;  // 0.2.51 (G3)
            refl.thinGlassFallback = GetPrivateProfileIntW(L"RT", L"bThinGlassUntaggedFallback", 1, ini.c_str()) != 0;  // 0.4.10, 0.5.61 default 1
            refl.thinGlassScoreGate = GetPrivateProfileIntW(L"RT", L"bThinGlassSmokeFilter", 1, ini.c_str()) != 0;  // 0.5.61
            refl.thinGlassStandoffScore = GetPrivateProfileIntW(L"RT", L"bThinGlassStandoffScore", 1, ini.c_str()) != 0;  // 0.5.96
            GetPrivateProfileStringW(L"RT", L"fThinGlassMinCoverage", L"0.001", buf, 32, ini.c_str());  // 0.2.55: < 0 = no gate
            refl.thinGlassMinCoverage = static_cast<float>(_wtof(buf));
            refl.reflectSmoke = GetPrivateProfileIntW(L"RT", L"bSmokeInReflections", 1, ini.c_str()) != 0;  // 0.5.71
            refl.reflShadeCache = GetPrivateProfileIntW(L"RT", L"bReflectionMatchScreen", 1, ini.c_str()) != 0;  // 0.5.75
            GetPrivateProfileStringW(L"RT", L"fThinGlassBlurPx", L"8.0", buf, 32, ini.c_str());  // 0.5.70
            refl.thinGlassBlurPx = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fThinGlassStrength", L"1.0", buf, 32, ini.c_str());  // 0.5.81: default 3 -> 1.5; 0.5.114: 1.0 (tester: too strong)
            refl.thinGlassStrength = static_cast<float>(_wtof(buf));
            g_thinGlassKey = ReadKey(L"RT", L"iThinGlassKey", VK_NUMPAD4, ini);
            refl.localLights = GetPrivateProfileIntW(L"RT", L"bReflectionLocalLights", 1, ini.c_str()) != 0;  // 0.2.58
            GetPrivateProfileStringW(L"RT", L"fReflectionLocalLightScale", L"0.5", buf, 32, ini.c_str());  // 0.5.194: default 0.5 (0.5.193 had 0.25)
            refl.localLightScale = static_cast<float>(_wtof(buf));
            refl.localShadowRays = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iReflectionLocalShadowRays", 4, ini.c_str()));
            g_localLightKey = ReadKey(L"RT", L"iLocalLightKey", VK_NUMPAD5, ini);
            g_aoKey = ReadKey(L"RT", L"iAOKey", VK_DIVIDE, ini);  // 0.63.0
            // 0.3.0: RT diffuse GI
            refl.giMode = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iGI", 1, ini.c_str())), 0, 2);
            GetPrivateProfileStringW(L"RT", L"fGIStrength", L"0.85", buf, 32, ini.c_str());
            refl.giStrength = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fGIBounce", L"0.5", buf, 32, ini.c_str());
            refl.giBounce = static_cast<float>(_wtof(buf));
            refl.giRayLength = static_cast<float>(GetPrivateProfileIntW(L"RT", L"iGIRayLength", 100, ini.c_str()));
            refl.giHistory = static_cast<float>(GetPrivateProfileIntW(L"RT", L"iGIHistoryFrames", 48, ini.c_str()));
            refl.reflTemporal = GetPrivateProfileIntW(L"RT", L"bReflectionTemporal", 1, ini.c_str()) != 0;  // 0.3.4
            GetPrivateProfileStringW(L"RT", L"fEmissiveScale", L"1.0", buf, 32, ini.c_str());  // 0.3.6
            refl.emissiveScale = static_cast<float>(_wtof(buf));
            refl.emissiveModel = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iEmissiveModel", 1, ini.c_str())  /* 0.5.122: default 1 */), 0, 1);
            GetPrivateProfileStringW(L"RT", L"fGIFilterRadius", L"6.0", buf, 32, ini.c_str());
            refl.giRadius = static_cast<float>(_wtof(buf));
            refl.giTraceScale = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iGITraceScale", 2, ini.c_str())), 1, 4);  // 0.5.92: 4 allowed
            refl.giRays = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iGIRays", 1, ini.c_str())), 1, 8);  // 0.4.8
            g_giKey = ReadKey(L"RT", L"iGIKey", VK_NUMPAD1, ini);
            refl.giCharacters = GetPrivateProfileIntW(L"RT", L"bGICharacters", 1, ini.c_str()) != 0;  // 0.55.0
            refl.giBounceCache = GetPrivateProfileIntW(L"RT", L"bBounceCache", 1, ini.c_str()) != 0;  // 0.83.0 (P76); 0.83.1: on by default
            refl.rtao = GetPrivateProfileIntW(L"RT", L"bRTAO", 1, ini.c_str()) != 0;  // 0.57.0
            {
                wchar_t ao[32]{};
                GetPrivateProfileStringW(L"RT", L"fRTAORadius", L"1.0", ao, 32, ini.c_str());
                refl.aoRadius = (std::clamp)(static_cast<float>(_wtof(ao)), 0.05f, 10.0f);
                GetPrivateProfileStringW(L"RT", L"fRTAOStrength", L"1.6", ao, 32, ini.c_str());
                refl.aoStrength = (std::clamp)(static_cast<float>(_wtof(ao)), 0.0f, 2.0f);
            }
            refl.aoRays = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iRTAORays", 2, ini.c_str())), 1, 8);
            refl.aoTraceScale = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iRTAOTraceScale", 2, ini.c_str())), 1, 4);
            rt::SetScreenLearning(GetPrivateProfileIntW(L"RT", L"bScreenLearning", 1, ini.c_str()) != 0);  // 0.107.2: was only a key
            refl.giSkyLight = GetPrivateProfileIntW(L"RT", L"bGISkyLight", 1, ini.c_str()) != 0;  // 0.6.1
            rt::SetSunShafts(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iRTSunShafts", 2, ini.c_str())));  // 0.110.0; 0.115.0: on
            rt::SetSunShaftStrength(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iRTSunShaftsStrength", 3, ini.c_str())));  // 0.110.1; 0.115.0: 3
            rt::SetFillLamps(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iGameFillLamps", 0, ini.c_str())));  // 0.6.101; 0.6.130: default 0
            refl.giLightCache = GetPrivateProfileIntW(L"RT", L"bGILightCache", 1, ini.c_str()) != 0;  // 0.6.3
            refl.reflLightCache = GetPrivateProfileIntW(L"RT", L"bReflectionLightCache", 1, ini.c_str()) != 0;  // 0.6.5
            refl.giCacheOffscreen = GetPrivateProfileIntW(L"RT", L"bGICacheOffscreen", 1, ini.c_str()) != 0;  // 0.6.8
            refl.giRestir = GetPrivateProfileIntW(L"RT", L"bGIRestir", 1, ini.c_str()) != 0;  // 0.6.13
            refl.giBounces = (std::clamp)(static_cast<int>(GetPrivateProfileIntW(L"RT", L"iGIBounces", 1, ini.c_str())), 1, 3);  // 0.6.142
            refl.giRestirHistory = static_cast<float>(GetPrivateProfileIntW(L"RT", L"iGIRestirHistoryFrames", 16, ini.c_str()));  // 0.6.14
            GetPrivateProfileStringW(L"RT", L"fGIRestirMaxBright", L"16", buf, 32, ini.c_str());  // 0.6.15
            refl.giRestirMaxBright = static_cast<float>(_wtof(buf));
            refl.screenLights = GetPrivateProfileIntW(L"RT", L"bScreenLights", 1, ini.c_str()) != 0;  // 0.6.11; 0.6.151: on again
            refl.screenLightFast = GetPrivateProfileIntW(L"RT", L"bScreenLightFastShadows", 1, ini.c_str()) != 0;  // 0.25.4
            GetPrivateProfileStringW(L"RT", L"fScreenLightStrength", L"2.0", buf, 32, ini.c_str());  // 0.6.151
            refl.screenLightStrength = std::clamp(static_cast<float>(_wtof(buf)), 0.0f, 8.0f);
            g_refractionIni = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iGlassRefraction", 1, ini.c_str()));  // 0.6.137; 0.32.1: thin pane on
            rt::SetGlassRefraction(g_refractionIni);
            g_cockpitRefraction = GetPrivateProfileIntW(L"RT", L"bRTCockpitRefraction", 1, ini.c_str()) != 0;  // 0.110.10; default 1 since 0.115.5
            const UINT glassView = GetPrivateProfileIntW(L"Debug", L"bRTRefractionView", 0, ini.c_str());  // 0.115.0 (P95)
            refl.refractionView = glassView != 0;
            refl.glassReasons = glassView == 2;  // 0.115.3
            g_cockpitRefraction |= refl.refractionView;  // the view is for the cockpit: keep the bend while piloting
            {  // 0.113.0 (P96)
                auto number = [&](const wchar_t* key, const wchar_t* def, float lo, float hi) {
                    wchar_t text[32]{};
                    GetPrivateProfileStringW(L"RT", key, def, text, 32, ini.c_str());
                    return std::clamp(static_cast<float>(_wtof(text)), lo, hi);
                };
                g_neonBloom = number(L"fRTNeonBloom", L"0.4", 0.0f, 8.0f);  // 0.113.1: on by default (owner)
                rt::bloom::SetThreshold(number(L"fRTNeonBloomThreshold", L"5", 1.0f, 100.0f));
            }
            refl.rtLampSkin = GetPrivateProfileIntW(L"RT", L"bRTLampSkin", 1, ini.c_str()) != 0;  // 0.54.0
            refl.rtHairLighting = GetPrivateProfileIntW(L"RT", L"bRTHairLighting", 1, ini.c_str()) != 0;  // 0.96.0
            refl.rtCharacterShadowSide = GetPrivateProfileIntW(L"RT", L"bRTCharacterShadowSide", 1, ini.c_str()) != 0;      // 0.100.0 (P87)
            refl.rtCharacterCloseShadows = GetPrivateProfileIntW(L"RT", L"bRTCharacterCloseShadows", 1, ini.c_str()) != 0;  // 0.100.0 (P87)
            refl.rtHairShadows = GetPrivateProfileIntW(L"RT", L"bRTHairShadows", 1, ini.c_str()) != 0;  // 0.103.0 (P90)
            refl.rtClothingShadows = GetPrivateProfileIntW(L"RT", L"bRTClothingShadows", 1, ini.c_str()) != 0;  // 0.105.0 (P91)
            refl.rtHairShadowDelay = std::min<unsigned>(GetPrivateProfileIntW(L"RT", L"iRTHairShadowDelay", 0, ini.c_str()), 600u);  // 0.104.2
            REX::INFO("Starlight: settings [RT] bRTCharacterShadowSide={} bRTCharacterCloseShadows={} bRTHairShadows={} bRTClothingShadows={} iRTHairShadowDelay={}", refl.rtCharacterShadowSide ? 1 : 0,
                refl.rtCharacterCloseShadows ? 1 : 0, refl.rtHairShadows ? 1 : 0, refl.rtClothingShadows ? 1 : 0, refl.rtHairShadowDelay);
            refl.terminatorFix = GetPrivateProfileIntW(L"RT", L"bRTShadowTerminatorFix", 1, ini.c_str()) != 0;  // 0.6.5
            GetPrivateProfileStringW(L"RT", L"fGIScreenLight", L"1.0", buf, 32, ini.c_str());  // 0.3.3
            refl.giScreenLight = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fScreenGlowBoost", L"2.0", buf, 32, ini.c_str());  // 0.5.144
            refl.screenGlowBoost = static_cast<float>(_wtof(buf));
            g_onScreenMessages = GetPrivateProfileIntW(L"RT", L"bOnScreenMessages", 1, ini.c_str()) != 0;  // 0.3.1
            g_slowFrameGuard = GetPrivateProfileIntW(L"RT", L"bSlowFrameGuard", 1, ini.c_str()) != 0;  // 0.53.6
            g_safeStartNonNvidia = GetPrivateProfileIntW(L"RT", L"bNonNvidiaSafeStart", 1, ini.c_str()) != 0;  // 0.53.5; 0.62.11: default 1
            refl.rtLamps = GetPrivateProfileIntW(L"RT", L"bRTLamps", 1, ini.c_str()) != 0;  // 0.4.0
            refl.lampShapeCull = GetPrivateProfileIntW(L"RT", L"bLampShapeCull", 1, ini.c_str()) != 0;  // 0.77.0
            refl.lampGrid = GetPrivateProfileIntW(L"RT", L"bLampGrid", 0, ini.c_str()) != 0;  // 0.76.0 (P75); 0.76.1: off
            refl.hitLampShadowRays = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iHitLampShadowRays", 2, ini.c_str()));  // 0.4.5; 0.5.191: default 2
            refl.giLampShadowRays = static_cast<int>(GetPrivateProfileIntW(L"RT", L"iGILampShadowRays", 2, ini.c_str()));  // 0.5.136
            GetPrivateProfileStringW(L"RT", L"fRTLampScale", L"1.0", buf, 32, ini.c_str());
            refl.rtLampScale = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fRTLampSoftness", L"0.25", buf, 32, ini.c_str());  // 0.5.79
            refl.rtLampRadius = static_cast<float>(_wtof(buf));
            refl.waterReflections = GetPrivateProfileIntW(L"RT", L"bRTWaterReflections", 1, ini.c_str()) != 0;  // 0.5.236
            g_waterRtPass = refl.waterReflections;
            g_waterRtOnly = GetPrivateProfileIntW(L"RT", L"bRTWaterOnly", 1, ini.c_str()) != 0;  // 0.30.0
            GetPrivateProfileStringW(L"RT", L"fRTWaterStrength", L"1.0", buf, 32, ini.c_str());
            refl.waterStrength = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fRTWaterRoughness", L"0.05", buf, 32, ini.c_str());
            refl.waterRough = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fRTWaterWaves", L"0.05", buf, 32, ini.c_str());  // 0.5.237
            refl.waterWaves = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fRTWaterReflectivity", L"0.35", buf, 32, ini.c_str());  // 0.5.239
            refl.waterBase = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fRTWaterBlurPx", L"2.5", buf, 32, ini.c_str());  // 0.6.82
            refl.waterBlurPx = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fRTWaterReplace", L"0.6", buf, 32, ini.c_str());
            refl.waterReplace = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fRTLampGrateSoftness", L"0.012", buf, 32, ini.c_str());  // 0.5.234
            refl.rtLampAlphaRadius = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fRTCharacterShadowSoftness", L"0.25", buf, 32, ini.c_str());  // 0.91.0
            refl.rtCharacterSoftness = (std::clamp)(static_cast<float>(_wtof(buf)), 0.0f, 1.0f);
            refl.rtSkinGlow = GetPrivateProfileIntW(L"RT", L"bRTSkinGlow", 1, ini.c_str()) != 0;  // 0.115.0 (P93)
            GetPrivateProfileStringW(L"RT", L"fRTSkinSoftness", L"0.5", buf, 32, ini.c_str());  // 0.91.0
            refl.rtSkinSoftness = (std::clamp)(static_cast<float>(_wtof(buf)), 0.0f, 1.0f);
            GetPrivateProfileStringW(L"RT", L"fRTSkinColor", L"0.3", buf, 32, ini.c_str());  // 0.107.0
            refl.rtSkinColor = (std::clamp)(static_cast<float>(_wtof(buf)), 0.0f, 1.0f);
            refl.rtLampSampling = GetPrivateProfileIntW(L"RT", L"bRTLampSampling", 1, ini.c_str()) != 0;  // 0.5.286
            refl.rtLampReuse = GetPrivateProfileIntW(L"RT", L"bRTLampReuse", 1, ini.c_str()) != 0;  // 0.5.287
            GetPrivateProfileStringW(L"RT", L"fFireFlicker", L"0.0", buf, 32, ini.c_str());  // 0.6.60
            refl.fireFlicker = static_cast<float>(_wtof(buf));
            GetPrivateProfileStringW(L"RT", L"fFireBrightness", L"1.6", buf, 32, ini.c_str());  // 0.6.61
            refl.fireBrightness = static_cast<float>(_wtof(buf));
            refl.rtLampSpatial = GetPrivateProfileIntW(L"RT", L"bRTLampSpatialReuse", 1, ini.c_str()) != 0;  // 0.5.289
            refl.rtAllLampShadows = GetPrivateProfileIntW(L"RT", L"bRTAllLampShadows", 1, ini.c_str()) != 0;  // 0.6.74
            g_rtLampKey = ReadKey(L"RT", L"iRTLampKey", VK_NUMPAD2, ini);
            REX::INFO("Starlight: settings iReflections={} fade {}..{} probe ambient {} sun {} ray length {}", refl.startOn,
                refl.fadeStart, refl.fadeEnd, refl.probeAmbient, refl.sunIntensity, refl.maxDistance);
            g_baseRefl = refl;
        }
        g_iniReflQuality = reflQuality;
        g_iniShadowQuality = shadowQuality;
        g_baselineOff = GetPrivateProfileIntW(L"RT", L"bStartAllOff", 0, ini.c_str()) != 0;  // 0.5.28
        g_masterKey = ReadKey(L"RT", L"iMasterToggleKey", VK_F8, ini);  // 0.5.77
        g_benchKey = ReadKey(L"RT", L"iBenchmarkKey", 122, ini);  // 0.6.142
        if (g_showcase)  // 0.109.1 (owner): F8 and the comparison keys only
            for (int* key : { &g_benchKey, &g_giKey, &g_rtLampKey, &g_sunToggleKey, &g_thinGlassKey, &g_localLightKey, &g_thickGlassKey, &g_glassSeparateKey,
                     &g_glassReflKey, &g_sharpGlassKey, &g_reflectDebugKey, &g_probeKey, &g_pixCaptureKey, &g_litTestKey, &g_skipCycleKey, &g_aoKey }) *key = 0;
        g_benchPictures = g_devCopy || GetPrivateProfileIntW(L"RT", L"iBenchmarkPictures", 0, ini.c_str()) != 0;  // 0.44.8
        ApplyQuality(reflQuality, shadowQuality, "ini");
        REX::INFO("Starlight: settings iSunShadows={} iSunRayLength={} bias {} + {}/unit, iTlasMaxInstanceSize={}, bAlphaTest={}",
            sun.mode, sun.maxDistance, sun.biasBase, sun.biasPerUnit, blas.tlasMaxExtent, blas.alphaTest);
        REX::INFO("Starlight: settings bEnableBLAS={} iBlasBuildsPerFrame={} iBlasBudgetMB={} bEnableTLAS={} iTlasMaxInstances={}",
            blas.enabled, blas.buildsPerFrame, blas.budgetMB, blas.tlasEnabled, blas.tlasMaxInstances);
    }

    // ---------------------------------------------------------------- utilities

    std::uintptr_t ModuleBase() { return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)); }

    std::string ModuleNameOf(const void* addr)
    {
        HMODULE mod = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<LPCWSTR>(addr), &mod)) {
            return "?";
        }
        char path[MAX_PATH]{};
        GetModuleFileNameA(mod, path, MAX_PATH);
        std::string name = path;
        if (const auto slash = name.find_last_of("\\/"); slash != std::string::npos) {
            name = name.substr(slash + 1);
        }
        return name;
    }

    bool PatchPointer(void** slot, void* value, void** original)
    {
        DWORD old = 0;
        if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) {
            return false;
        }
        if (original) {
            *original = *slot;
        }
        InterlockedExchangePointer(slot, value);
        VirtualProtect(slot, sizeof(void*), old, &old);
        return true;
    }

    std::string StatesToString(D3D12_RESOURCE_STATES s)
    {
        if (s == D3D12_RESOURCE_STATE_COMMON) return "COMMON";
        std::string out;
        auto add = [&](D3D12_RESOURCE_STATES bit, const char* n) { if ((s & bit) == bit && bit) { out += out.empty() ? "" : "|"; out += n; } };
        add(D3D12_RESOURCE_STATE_RENDER_TARGET, "RT");
        add(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, "UAV");
        add(D3D12_RESOURCE_STATE_DEPTH_WRITE, "DEPTH_W");
        add(D3D12_RESOURCE_STATE_DEPTH_READ, "DEPTH_R");
        add(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, "SRV_NPS");
        add(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, "SRV_PS");
        add(D3D12_RESOURCE_STATE_COPY_DEST, "COPY_D");
        add(D3D12_RESOURCE_STATE_COPY_SOURCE, "COPY_S");
        add(D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, "INDIRECT");
        add(D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, "VB_CB");
        add(D3D12_RESOURCE_STATE_INDEX_BUFFER, "IB");
        add(D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, "RTAS");
        return out.empty() ? std::format("{:#x}", static_cast<unsigned>(s)) : out;
    }

    std::string DescribeResource(ID3D12Resource* r)
    {
        if (!r) return "null";
        const auto d = r->GetDesc();
        if (d.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
            return std::format("buffer {}B", d.Width);
        }
        return std::format("tex{} {}x{}{} fmt{} mips{}", d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? "3D" : "2D",
            d.Width, d.Height, d.DepthOrArraySize > 1 ? std::format("x{}", d.DepthOrArraySize) : "",
            static_cast<int>(d.Format), d.MipLevels);
    }

    // 0.2.43: describe a table entry from the shape recorded when its view was written. Never calls into the texture:
    // unused table slots can hold stale entries for textures the game has freed (calling GetDesc on one crashed F8).
    std::string DescribeView(const rt::BufferView& v)
    {
        return std::format("tex{} {}x{}{} fmt{} mips{}", v.texDim == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? "3D" : "2D", v.texWidth,
            v.texHeight, v.texDepthOrArray > 1 ? std::format("x{}", v.texDepthOrArray) : "", static_cast<int>(v.texFormat), v.texMips);
    }

    // ---------------------------------------------------------------- per-thread observation

    struct BarrierRecord
    {
        ID3D12Resource*       resource = nullptr;
        D3D12_RESOURCE_STATES before{}, after{};
        bool                  uav = false;
    };

    struct PassObservation
    {
        int                        pass = -1;
        ID3D12GraphicsCommandList* list = nullptr;
        std::uint32_t              draws = 0, dispatches = 0;
        bool                       indexed = false;
        UINT                       drawCount = 0, drawInstances = 0;
        UINT                       dispX = 0, dispY = 0, dispZ = 0;
        std::array<BarrierRecord, kMaxBarriersLogged> barriers{};
        std::uint32_t              barrierCount = 0;
    };

    // Render-target/viewport state of the list this thread records, tracked all the time
    // (the render graph binds targets before calling a pass's Execute).
    constexpr std::size_t kTrackedRootParams = 8;
    constexpr std::size_t kTrackedRootConstants = 64;

    struct ListState
    {
        ID3D12GraphicsCommandList*  list = nullptr;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        std::uint32_t               rtvCount = 0;
        bool                        hasDsv = false;
        D3D12_CPU_DESCRIPTOR_HANDLE dsv{};          // 0.2.10: bound depth-stencil view
        D3D12_VIEWPORT              viewport{};
        D3D12_RECT                  scissor{};   // 0.112.0: restored after drawing a comparison's two sides
        std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 8> rtvs{};  // 0.2.22: every bound render target

        // 0.2.22: graphics-side bindings (reflection survey).
        ID3D12RootSignature*        graphicsRootSig = nullptr;
        std::array<D3D12_GPU_DESCRIPTOR_HANDLE, 16> graphicsTables{};
        std::array<D3D12_GPU_VIRTUAL_ADDRESS, 16>   graphicsRootCbv{};

        // Compute-side bindings, so injected work can restore exactly what the engine had set.
        ID3D12RootSignature*        computeRootSig = nullptr;
        ID3D12PipelineState*        pso = nullptr;
        std::array<D3D12_GPU_DESCRIPTOR_HANDLE, kTrackedRootParams> computeTables{};
        std::array<std::array<UINT, kTrackedRootConstants>, kTrackedRootParams> computeConsts{};
        std::array<UINT, kTrackedRootParams> computeConstCount{};
        // 0.4.3: root descriptors (CBV / SRV / UAV by address): kind 0 = unset, 1 CBV, 2 SRV, 3 UAV.
        std::array<D3D12_GPU_VIRTUAL_ADDRESS, kTrackedRootParams> computeRootVa{};
        std::array<std::uint8_t, kTrackedRootParams> computeRootKind{};
        UINT                        lastDispatchX = 0, lastDispatchY = 0, lastDispatchZ = 0;
    };

    // 0.2.10: depth clear values the game uses per DSV (learned from ClearDepthStencilView), and the DSVs the
    // sun shadow pass binds, so the plugin can re-clear the sun cascades after the pass instead of dropping draws.
    std::mutex                                   g_dsvClearLock;
    std::unordered_map<std::size_t, float>       g_dsvClearValue;
    thread_local bool                            t_collectDsvs = false;
    thread_local std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> t_passDsvs;
    thread_local std::vector<D3D12_VIEWPORT>     t_passViewports;  // 0.5.163: viewports set during the sun shadow-map pass
    void NoteDsv(const D3D12_CPU_DESCRIPTOR_HANDLE& h)
    {
        if (!t_collectDsvs || !h.ptr) return;
        for (const auto& d : t_passDsvs) if (d.ptr == h.ptr) return;
        t_passDsvs.push_back(h);
    }

    // 0.5.162 diagnostic: which depth textures each ShadowMapInstance run draws into. Emptying that pass to remove the
    // game's sun cascades also emptied another light's shadow map at the MAST plaza (RT03), whose light then shone
    // through the roof on and off. Logged whenever a frame's set of runs differs from the last logged one, and every
    // 600 frames, so the sun cascades can be told apart from other shadow maps.

    thread_local PassObservation* t_obs = nullptr;  // innermost pass being executed on this thread
    thread_local ListState        t_state;
    thread_local bool             t_injecting = false;  // our own calls: don't track them

    std::atomic<std::uint32_t> g_smLogs{ 0 };
    bool ReadRows(D3D12_GPU_VIRTUAL_ADDRESS va, std::uint32_t firstRow, std::uint32_t rows, float* out);  // defined further down
    void NoteShadowMapRun(std::uint64_t frame, bool emptied)
    {
        // 0.5.164: only runs whose draws were dropped (that is where the other light's shadow map is lost), 40 at most,
        // with every constant buffer bound at the end of the run (first 8 rows), to tell sun cascades (orthographic)
        // from other lights' shadow maps (perspective).
        if (!emptied) return;
        const std::uint32_t n = g_smLogs.fetch_add(1);
        if (n >= 40) return;
        std::string run;
        for (const auto& h : t_passDsvs) {
            rt::DsvInfo d{};
            if (rt::LookupDsv(h.ptr, d)) run += std::format(" tex {:p} {}x{}", static_cast<void*>(d.res), d.width, d.height);
        }
        run += " | viewports:";
        for (const auto& v : t_passViewports) run += std::format(" ({:.0f},{:.0f} {:.0f}x{:.0f})", v.TopLeftX, v.TopLeftY, v.Width, v.Height);
        REX::INFO("Starlight: [shadowmaps] emptied run {} (frame {}, thread {}):{}", n + 1, frame, GetCurrentThreadId(), run);
        auto dump = [&](const char* where, D3D12_GPU_VIRTUAL_ADDRESS va, std::uint64_t size) {
            float rows[32]{};
            const std::uint32_t nRows = static_cast<std::uint32_t>((std::min<std::uint64_t>)(size / 16, 8));
            if (!nRows || !ReadRows(va, 0, nRows, rows)) {
                REX::INFO("Starlight: [shadowmaps]   {} cbv {:#x} ({} B): not CPU-readable", where, va, size);
                return;
            }
            std::string line;
            for (std::uint32_t r = 0; r < nRows; ++r)
                line += std::format(" [{:.4g} {:.4g} {:.4g} {:.4g}]", rows[r * 4], rows[r * 4 + 1], rows[r * 4 + 2], rows[r * 4 + 3]);
            REX::INFO("Starlight: [shadowmaps]   {} cbv {:#x} ({} B):{}", where, va, size, line);
        };
        for (std::size_t i = 0; i < t_state.graphicsRootCbv.size(); ++i) {
            if (t_state.graphicsRootCbv[i]) dump(std::format("root param {}", i).c_str(), t_state.graphicsRootCbv[i], 256);
        }
        for (std::size_t t = 0; t < t_state.graphicsTables.size(); ++t) {
            if (!t_state.graphicsTables[t].ptr) continue;
            for (std::uint32_t k = 0; k < 6; ++k) {
                rt::BufferView v{};
                if (rt::LookupGpuTable(t_state.graphicsTables[t], k, v) && v.cbv) dump(std::format("table {} +{}", t, k).c_str(), v.gpuva, v.sizeBytes);
            }
        }
        for (std::size_t i = 0; i < t_state.computeRootVa.size(); ++i) {
            if (t_state.computeRootKind[i] == 1 && t_state.computeRootVa[i]) dump(std::format("compute root {}", i).c_str(), t_state.computeRootVa[i], 256);
        }
        for (std::size_t t = 0; t < t_state.computeTables.size(); ++t) {
            if (!t_state.computeTables[t].ptr) continue;
            for (std::uint32_t k = 0; k < 6; ++k) {
                rt::BufferView v{};
                if (rt::LookupGpuTable(t_state.computeTables[t], k, v) && v.cbv) dump(std::format("compute table {} +{}", t, k).c_str(), v.gpuva, v.sizeBytes);
            }
        }
    }
    struct ShadowMapRunLog
    {
        bool on = false;
        bool emptied = false;
        ~ShadowMapRunLog()
        {
            if (!on) return;
            t_collectDsvs = false;
            NoteShadowMapRun(g_frameCounterForLog(), emptied);
        }
        static std::uint64_t g_frameCounterForLog();
    };

    ListState& StateFor(ID3D12GraphicsCommandList* list)
    {
        if (t_state.list != list) {
            t_state = {};
            t_state.list = list;
        }
        return t_state;
    }

    PassObservation* Obs(ID3D12GraphicsCommandList* list)
    {
        if (t_obs) {
            t_obs->list = list;
        }
        return t_obs;
    }

    // ---------------------------------------------------------------- command-list hooks

    enum : std::size_t
    {
        kDrawInstanced = 12,
        kDrawIndexedInstanced = 13,
        kDispatch = 14,
        kRSSetViewports = 21,
        kRSSetScissorRects = 22,
        kSetPipelineState = 25,
        kResourceBarrier = 26,
        kSetComputeRootSignature = 29,
        kSetGraphicsRootSignature = 30,
        kSetGraphicsRootDescriptorTable = 32,
        kSetGraphicsRootConstantBufferView = 38,
        kSetComputeRootDescriptorTable = 31,
        kSetComputeRoot32BitConstant = 33,
        kSetComputeRoot32BitConstants = 35,
        kSetComputeRootConstantBufferView = 37,   // 0.4.3
        kSetComputeRootShaderResourceView = 39,
        kSetComputeRootUnorderedAccessView = 41,
        kOMSetRenderTargets = 46,
        kClearDepthStencilView = 47,
        kExecuteIndirect = 59,
        kBeginRenderPass = 68,
        kVtableSlots = 70,
    };

    std::array<void*, kVtableSlots> g_origListFn{};
    template <class Fn>
    Fn Orig(std::size_t index) { return reinterpret_cast<Fn>(g_origListFn[index]); }

    using L = ID3D12GraphicsCommandList;

    // ---------------------------------------------------------------- 0.2.22: R1 reflection survey
    // While GatherIndirect executes, each draw logs its render targets, viewport and every graphics root binding
    // (descriptor tables resolved entry by entry). Runs on the first in-game frame and again on every F8 press.
    int                g_gatherIndirectPass = -1;
    int                g_lightingPass = -1;  // 0.108.0: TiledDeferredLightingProcessLights, the main view's lamp shader
    int                g_waterPass = -1;  // 0.5.228
    int                g_fogPass = -1;    // 0.6.109
    std::int8_t        g_particleLevel[64]{};          // 0.6.113: pass index -> particle lighting level + 1
    thread_local bool  t_particleLighting = false;     // 0.6.113: this thread is inside one of those passes
    struct PlArgs                                       // 0.6.114: that pass's indirect dispatch, to replay
    {
        ID3D12CommandSignature* signature;
        UINT                    maxCount;
        ID3D12Resource*         args;
        UINT64                  argOffset;
        ID3D12Resource*         count;
        UINT64                  countOffset;
    };
    thread_local PlArgs t_plArgs{};
    bool               g_keepProbesPass[64]{};  // 0.5.229: hooked passes that keep the game's reflection probes
    std::atomic<std::uint64_t> g_waterProbeViews{ 0 };  // 0.5.229: probe views written while a water pass ran
    // 0.2.38 (G1): glass survey window. Armed for the next 3 frames; each glass pass logs its first 2 executions
    // in the window, with up to 6 draws each.
    std::atomic<std::uint64_t> g_glassSurveyUntil{ 0 };
    std::atomic<int>           g_glassSurveyId{ 0 };
    std::array<std::atomic<int>, 64> g_glassSurveyCount{};
    std::array<std::atomic<int>, 64> g_glassSurveySeen{};

    // 0.2.39 (G2): hide the game's probe reflection on glass. Glass is drawn by MomentBasedOITRenderTransparency;
    // its root table 4 entry +7 is the prefiltered reflection-probe cube array (the same one GatherIndirect reads).
    // Each pass gets its own table-4 block per frame, so while that pass records, the plugin rewrites +7 of the
    // table it binds with a black cube array of the same shape: only the glass draws lose the probe reflection.
    int               g_oitTransparencyPass = -1;
    int               g_oitCompositePass = -1;     // 0.2.51 (G3): CompositeMomentBasedOIT, thin-glass reflections after it
    thread_local bool t_inOitTransparency = false;
    std::mutex        g_blackCubeLock;
    // 0.2.40: one black texture per (format, cube array or single cube). Some glass materials (the thick doors) bind
    // their own static environment cube (TextureCube) at +7 instead of the probe array.
    struct BlackCube
    {
        ComPtr<ID3D12Resource> res;
        UINT                   slices = 0;
        DXGI_FORMAT            format = DXGI_FORMAT_UNKNOWN;
        bool                   array = false;
    };
    std::vector<BlackCube> g_blackCubes;
    std::atomic<int>  g_glassSwapLogged{ 0 };
    std::atomic<std::uint64_t> g_glassSwaps{ 0 };

    ID3D12Device* GetEngineDevice();  // defined further down

    // 0.5.233: descriptor tables a water pass binds (the water's reflection cubemap is table +7 like glass's), and the
    // original view of every slot HideGlassProbe blackened. The water went black with RT on: the glass swap wrote the black
    // cube into a table the Water pass shares, and the global probe blanking blackened the probe views copied into it.
    std::mutex g_waterTableLock;
    std::unordered_set<std::uint64_t> g_waterTables;
    struct SwapOriginal { ComPtr<ID3D12Resource> res; DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; bool array = false; UINT slices = 6; };
    std::unordered_map<SIZE_T, SwapOriginal> g_swapOriginals;  // under g_blackCubeLock
    std::atomic<std::uint64_t> g_waterRestores{ 0 };
    std::uint64_t CurrentFrame();  // defined after g_frameCounter
    // 0.5.235: the last frame the game's Water pass bound its tables (water on screen). The glass swap pauses while water is
    // on screen: with it on the water flickered (0.5.234; Numpad 8 off stopped it), although the logged water slots (+10, +11)
    // never held our black cube and no glass swap hit them.
    std::atomic<std::uint64_t> g_lastWaterFrame{ 0 };
    std::atomic<bool> g_glassPausedLogged{ false };
    std::atomic<int> g_waterCubeLogged{ 0 };  // 0.5.234: diagnostics (water flicker)
    std::atomic<int> g_glassSlotLogged{ 0 };
    // 0.5.260: heap ranges the water's tables covered, with the frame (the descriptor ring reuses slots after a few frames)
    struct WaterSpan { std::uint32_t first, last; std::uint64_t frame; };
    std::vector<WaterSpan> g_waterSpans;  // under g_waterTableLock
    void NoteWaterSpan(std::uint32_t first, std::uint32_t count)
    {
        const std::uint64_t now = CurrentFrame();
        std::lock_guard lock(g_waterTableLock);
        std::erase_if(g_waterSpans, [&](const WaterSpan& s) { return s.frame + 4 < now; });
        for (auto& s : g_waterSpans)
            if (s.first == first) { s.frame = now; return; }
        if (g_waterSpans.size() < 4096) g_waterSpans.push_back({ first, first + count - 1, now });
    }
    // 0.5.261: same frame only. 0.5.260 looked back 4 frames, but the game's descriptor ring hands a slot the water used
    // two frames ago to the glass now, so the glass kept the game's cubemap for single frames: a blink (owner clip 22:25).
    std::atomic<int> g_waterSkipLogged{ 0 };
    bool WaterSlotRecent(std::uint32_t slot)
    {
        const std::uint64_t now = CurrentFrame();
        std::lock_guard lock(g_waterTableLock);
        bool same = false;
        for (const auto& s : g_waterSpans) {
            if (slot < s.first || slot > s.last || s.frame + 4 < now) continue;
            if (g_waterSkipLogged.fetch_add(1) < 20)
                REX::INFO("Starlight: [G2] glass slot {} is inside water span {}-{} from {} frame(s) ago{}", slot, s.first, s.last,
                    now - s.frame, s.frame == now ? ": left alone" : ": swapped anyway");
            if (s.frame == now) same = true;
        }
        return same;
    }
    bool IsWaterTable(D3D12_GPU_DESCRIPTOR_HANDLE t)
    {
        std::lock_guard lock(g_waterTableLock);
        return g_waterTables.count(t.ptr) != 0;
    }

    void HideGlassProbe(D3D12_GPU_DESCRIPTOR_HANDLE table)
    {
        constexpr std::uint32_t kProbeEntry = 7;
        // 0.5.265: no longer skips every table the water ever bound (kept for the session, while the game reuses table
        // addresses for other draws, the glass among them); WaterSlotRecent below covers a slot shared in the same frame.
        rt::BufferView v{};
        const bool found = rt::LookupGpuTableAny(table, kProbeEntry, v) && v.texture;
        const bool isArray = found && v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
        const bool isCube = found && v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBE;
        if (!isArray && !isCube) {
            if (g_glassSwapLogged.fetch_add(1) < 4) {
                REX::WARN("Starlight: [G2] glass table {:#x} +7 is not a cube (texture {:p}, viewDim {}); left alone",
                    table.ptr, static_cast<void*>(v.texture), v.viewDim);
            }
            return;
        }
        auto* device = GetEngineDevice();
        if (!device) return;
        std::lock_guard lock(g_blackCubeLock);
        for (const auto& b : g_blackCubes) {
            if (b.res.Get() == v.texture) return;  // already swapped (table reused within the frame)
        }
        const UINT slices = isArray ? v.texDepthOrArray : 6u;  // 0.2.43: recorded shape, no call into the texture
        if (slices < 6) return;
        // 0.5.130: the probe array found here is blanked everywhere (DeviceHooks) while RT reflections are on.
        const bool registerProbe = isArray && v.texture != g_cubeBlankProbe;
        BlackCube* black = nullptr;
        for (auto& b : g_blackCubes) {
            if (b.format == v.format && b.array == isArray && b.slices >= slices) { black = &b; break; }
        }
        if (!black) {
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width = 1;
            d.Height = 1;
            d.DepthOrArraySize = static_cast<UINT16>(slices);
            d.MipLevels = 1;
            d.Format = v.format;
            d.SampleDesc.Count = 1;
            d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_DEFAULT };
            BlackCube b;  // committed resources start zeroed: black
            if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&b.res)))) {
                REX::WARN("Starlight: [G2] black cube ({} slices, format {}) could not be created", slices, static_cast<int>(v.format));
                return;
            }
            b.res->SetName(L"Starlight black cube");
            b.slices = slices;
            b.format = v.format;
            b.array = isArray;
            g_blackCubes.push_back(std::move(b));  // kept for the session (a few bytes each)
            black = &g_blackCubes.back();
            REX::INFO("Starlight: [G2] black {} created ({} slices, format {})", isArray ? "cube array" : "cube", slices,
                static_cast<int>(v.format));
        }
        // 0.5.262: a glass material cube is blanked everywhere from now on, not only in the glass's own table: the swap at
        // bind time missed single frames, and the glass blinked its baked reflection back (owner clips 22:25, 22:30).
        // 0.37.4: only once a cube has been bound here for a second, so one drawn just as the star map opens (before the
        // poll has seen it) is never registered for the session. Until then the swap above covers the glass.
        if (isCube && !black->array) {
            static std::unordered_map<ID3D12Resource*, std::pair<ULONGLONG, int>> seen;  // under g_blackCubeLock: first time, binds
            if (seen.size() > 512) seen.clear();
            auto& s = seen[v.texture];
            const ULONGLONG now = GetTickCount64();
            if (!s.second++) s.first = now;
            if (s.second >= 30 && now - s.first >= 1000) rt::AddCubeBlanking(v.texture, black->res.Get(), v.format);
        }
        if (registerProbe && black->array && black->slices == slices) {
            g_cubeBlankProbe = v.texture;
            rt::SetCubemapBlanking(v.texture, black->res.Get(), v.format, slices);
            REX::INFO("Starlight: [cubes] game reflection-probe array {:p} ({} slices, format {}) is blanked everywhere while RT reflections are on",
                static_cast<void*>(v.texture), slices, static_cast<int>(v.format));
        }
        // 0.5.260: the 0.5.235 pause (no glass swap for 2 s after any Water pass bind) came first, before the global blanking
        // above was switched on. The game runs its Water pass whenever the cell has water, seen or not, so in such a cell
        // the swap and the blanking never started: glass showed the game's cubemaps all session (owner probes 22:21, "0
        // blanked"). Now only a slot a water table covered in the last few frames is left alone.
        if (WaterSlotRecent(rt::HeapIndexOf(table) + kProbeEntry)) {
            if (!g_glassPausedLogged.exchange(true))
                REX::INFO("Starlight: [G2] glass cubemap slot shared with a water table: left alone (logged once)");
            return;
        }
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        if (!rt::GpuTableToCpu(table, kProbeEntry, cpu)) return;
        if (g_glassSlotLogged.fetch_add(1) < 40)  // 0.5.234: diagnostics (water flicker)
            REX::INFO("Starlight: [G2] glass swap: table {:#x} +7 = heap slot {} ({})", table.ptr, rt::HeapIndexOf(table) + kProbeEntry,
                isArray ? "probe array" : "material cube");
        if (g_swapOriginals.size() >= 4096) g_swapOriginals.clear();
        g_swapOriginals[cpu.ptr] = SwapOriginal{ ComPtr<ID3D12Resource>(v.texture), v.format, isArray, slices };  // 0.5.233
        D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = v.format;
        sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (isArray) {
            sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
            sd.TextureCubeArray.MipLevels = 1;
            sd.TextureCubeArray.NumCubes = slices / 6;
        } else {
            sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            sd.TextureCube.MipLevels = 1;
        }
        device->CreateShaderResourceView(black->res.Get(), &sd, cpu);
        const auto n = g_glassSwaps.fetch_add(1);
        if (n < 2 || n % 3600 == 0) {
            REX::INFO("Starlight: [G2] glass probe reflection hidden (table {:#x}, heap index {}, {}, {} swaps so far)", table.ptr,
                rt::HeapIndexOf(table), isArray ? "probe array" : "material cube", n + 1);
        }
    }
    // 0.112.0: a comparison started: a glass table that still has our black cube gets the game's cubemap back.
    void RestoreGlassProbe(D3D12_GPU_DESCRIPTOR_HANDLE table)
    {
        constexpr std::uint32_t kProbeEntry = 7;
        auto* device = GetEngineDevice();
        rt::BufferView v{};
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        if (!device || !rt::LookupGpuTableAny(table, kProbeEntry, v) || !v.texture || !rt::GpuTableToCpu(table, kProbeEntry, cpu)) return;
        std::lock_guard lock(g_blackCubeLock);
        bool black = false;
        for (const auto& b : g_blackCubes) black |= b.res.Get() == v.texture;
        const auto it = black ? g_swapOriginals.find(cpu.ptr) : g_swapOriginals.end();
        if (it == g_swapOriginals.end() || !it->second.res) return;
        D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = it->second.format;
        sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (it->second.array) {
            sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
            sd.TextureCubeArray.MipLevels = UINT(-1);
            sd.TextureCubeArray.NumCubes = it->second.slices / 6;
        } else {
            sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            sd.TextureCube.MipLevels = UINT(-1);
        }
        device->CreateShaderResourceView(it->second.res.Get(), &sd, cpu);
    }
    // 0.5.233: a water pass binds `table`: protect its slots from the probe blanking and give back any cubemap we blackened.
    void ProtectWaterTable(D3D12_GPU_DESCRIPTOR_HANDLE table, UINT rootIndex, bool compute, bool mainWater)
    {
        if (mainWater) g_lastWaterFrame.store(CurrentFrame(), std::memory_order_relaxed);  // 0.5.235
        constexpr std::uint32_t kSpan = 32;
        NoteWaterSpan(rt::HeapIndexOf(table), kSpan);  // 0.5.260
        D3D12_CPU_DESCRIPTOR_HANDLE cpu0{};
        if (!rt::GpuTableToCpu(table, 0, cpu0)) return;
        bool fresh = false;
        {
            std::lock_guard lock(g_waterTableLock);
            if (g_waterTables.size() >= 8192) g_waterTables.clear();
            fresh = g_waterTables.insert(table.ptr).second;
        }
        const bool rtOnly = g_waterRtOnlyNow.load(std::memory_order_relaxed);  // 0.30.0
        if (!rtOnly) rt::ProtectFromCubemapBlanking(cpu0.ptr, kSpan);  // 0.5.265: every bind (the protection now expires after 100 ms)
        auto* device = GetEngineDevice();
        if (!device) return;
        std::lock_guard lock(g_blackCubeLock);
        for (std::uint32_t e = 0; e < kSpan; ++e) {
            rt::BufferView v{};
            if (!rt::LookupGpuTableAny(table, e, v) || !v.texture) continue;
            const BlackCube* black = nullptr;
            for (const auto& b : g_blackCubes) if (b.res.Get() == v.texture) { black = &b; break; }
            // 0.5.234: every cube the water's tables hold (first 60): slot, whether it is our black one.
            const bool cubeView = v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBE || v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
            if (cubeView && g_waterCubeLogged.fetch_add(1) < 60) {
                REX::INFO("Starlight: [water] {} root {} table {:#x} (heap {}) +{} = heap slot {}: {} {}x{} x{}, {}",
                    compute ? "compute" : "graphics", rootIndex, table.ptr,
                    rt::HeapIndexOf(table), e, rt::HeapIndexOf(table) + e,
                    v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBEARRAY ? "cube array" : "cube", v.texWidth, v.texHeight, v.texDepthOrArray,
                    black ? "OUR BLACK CUBE" : "real");
            }
            if (!black || (rtOnly && black->array)) continue;  // 0.30.0: RT-only water keeps the probe array black
            D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
            if (!rt::GpuTableToCpu(table, e, cpu)) continue;
            ID3D12Resource* res = nullptr;
            DXGI_FORMAT format = v.format;
            bool array = black->array;
            UINT slices = black->slices;
            if (auto it = g_swapOriginals.find(cpu.ptr); it != g_swapOriginals.end() && it->second.res) {
                res = it->second.res.Get();
                format = it->second.format;
                array = it->second.array;
                slices = it->second.slices;
            } else if (black->array && g_cubeBlankProbe) {
                res = g_cubeBlankProbe;  // the probe array (blanked by the global blanking)
            }
            if (!res) continue;
            D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
            sd.Format = format;
            sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            if (array) {
                sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
                sd.TextureCubeArray.MipLevels = UINT(-1);
                sd.TextureCubeArray.NumCubes = slices / 6;
            } else {
                sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
                sd.TextureCube.MipLevels = UINT(-1);
            }
            device->CreateShaderResourceView(res, &sd, cpu);
            const auto n = g_waterRestores.fetch_add(1);
            if (n < 4 || n % 3600 == 0) {
                REX::INFO("Starlight: [water] gave the water its cubemap back (table {:#x} +{}, {}; {} so far)", table.ptr, e,
                    array ? "probe array" : "material cube", n + 1);
            }
        }
    }

    // 0.5.129: cube survey. The game still draws a cubemap reflection on glossy sign panels with RT reflections on (same
    // image with RT on and off, coverage view all green), so some pass other than GatherIndirect applies probes. For a
    // few frames after a Numpad . probe, every descriptor table bound (graphics or compute) is scanned for cube / cube
    // array views; each (pass, kind, root slot, entry, texture) is logged once.
    thread_local int           t_curPass = -1;  // hooked pass executing on this thread (-1 = none)
    std::atomic<std::uint64_t> g_cubeSurveyUntil{ 0 };
    std::mutex                 g_cubeSurveyLock;
    std::vector<std::tuple<int, bool, UINT, std::uint32_t, void*>> g_cubeSurveySeen;
    std::uint64_t CurrentFrame();
    void CubeSurvey(bool compute, UINT index, D3D12_GPU_DESCRIPTOR_HANDLE h)
    {
        if (!g_verboseLog || !h.ptr || CurrentFrame() > g_cubeSurveyUntil.load(std::memory_order_relaxed)) return;
        for (std::uint32_t e = 0; e < 32; ++e) {
            rt::BufferView v{};
            if (!rt::LookupGpuTableAny(h, e, v) || !v.texture) continue;
            const bool arr = v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBEARRAY, cube = v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBE;
            if (!arr && !cube) continue;
            const auto key = std::make_tuple(t_curPass, compute, index, e, static_cast<void*>(v.texture));
            {
                std::lock_guard lock(g_cubeSurveyLock);
                if (g_cubeSurveySeen.size() >= 300) return;
                bool seen = false;
                for (const auto& k : g_cubeSurveySeen) seen |= k == key;
                if (seen) continue;
                g_cubeSurveySeen.push_back(key);
            }
            REX::INFO("Starlight: [cubes] pass {} | {} root param {} table {:#x} (heap {}) +{}: {} {}x{} x{} slices, {} mips, format {}, texture {:p}",
                t_curPass >= 0 ? g_passes[t_curPass].name : "(not a hooked pass)", compute ? "compute" : "graphics", index, h.ptr,
                rt::HeapIndexOf(h), e, arr ? "cube array" : "cube", v.texWidth, v.texHeight, v.texDepthOrArray, v.texMips,
                static_cast<int>(v.format), static_cast<void*>(v.texture));
        }
    }
    void ArmCubeSurvey()
    {
        {
            std::lock_guard lock(g_cubeSurveyLock);
            g_cubeSurveySeen.clear();
        }
        g_cubeSurveyUntil = CurrentFrame() + 3;
        REX::INFO("Starlight: [cubes] cube survey armed for frames {}..{}", CurrentFrame(), CurrentFrame() + 3);
    }
    std::atomic<bool>  g_indirectSurveyRequest{ false };
    std::atomic<bool>  g_indirectSurveyDone{ false };
    thread_local bool  t_inGatherIndirect = false;
    thread_local int   t_surveyDraws = -1;  // draws left to log in this execution (-1 = not surveying)

    // 0.2.38 (G1): the same per-draw dump for the glass passes, tagged with the pass name.
    thread_local const char* t_glassPassName = nullptr;
    thread_local int         t_glassDraws = -1;

    void SurveyDraw(L* l, const char* kind, UINT count, UINT instances, const char* tag = "[R1] GatherIndirect")
    {
        const auto& s = StateFor(l);
        REX::INFO("Starlight: {} {} {}x{} on list {:p}: {} RT(s), viewport {}x{}, DSV {}, pso {:p}", tag, kind, count, instances,
            static_cast<void*>(l), s.rtvCount, s.viewport.Width, s.viewport.Height, s.hasDsv, static_cast<void*>(s.pso));
        for (std::uint32_t i = 0; i < s.rtvCount && i < s.rtvs.size(); ++i) {
            ID3D12Resource* res = nullptr;
            DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
            if (rt::LookupRtv(s.rtvs[i].ptr, res, fmt)) {
                REX::INFO("Starlight: [R1]   RT{}: resource {:p} view fmt {} ({})", i, static_cast<void*>(res), static_cast<int>(fmt),
                    DescribeResource(res));
            } else {
                REX::INFO("Starlight: [R1]   RT{}: handle {:#x} not tracked", i, s.rtvs[i].ptr);
            }
        }
        REX::INFO("Starlight: [R1]   graphics root signature {:p}", static_cast<void*>(s.graphicsRootSig));
        for (std::size_t p = 0; p < s.graphicsRootCbv.size(); ++p) {
            if (s.graphicsRootCbv[p]) REX::INFO("Starlight: [R1]   root param {}: root CBV {:#x}", p, s.graphicsRootCbv[p]);
        }
        for (std::size_t p = 0; p < s.graphicsTables.size(); ++p) {
            const auto t = s.graphicsTables[p];
            if (!t.ptr) continue;
            REX::INFO("Starlight: [R1]   root param {}: table {:#x} (heap index {})", p, t.ptr, rt::HeapIndexOf(t));
            int blank = 0;
            for (std::uint32_t k = 0; k < 40 && blank < 6; ++k) {
                rt::BufferView v{};
                if (!rt::LookupGpuTableAny(t, k, v)) {
                    ++blank;
                    continue;
                }
                blank = 0;
                if (v.texture) {
                    REX::INFO("Starlight: [R1]     +{}: {} texture {:p} view fmt {} viewDim {} ({})", k, v.uav ? "UAV" : "SRV",
                        static_cast<void*>(v.texture), static_cast<int>(v.format), v.viewDim, DescribeView(v));
                } else if (v.cbv) {
                    REX::INFO("Starlight: [R1]     +{}: CBV {:#x} {} B", k, v.gpuva, v.sizeBytes);
                } else {
                    REX::INFO("Starlight: [R1]     +{}: {} buffer {:p} {} B stride {}{}", k, v.uav ? "UAV" : "SRV",
                        static_cast<void*>(v.resource), v.sizeBytes, v.stride, v.raw ? " raw" : "");
                }
            }
        }
    }

    // 0.2.42: the view through glass. The glass draws read the scene behind them from a mip chain of the scene colour
    // (table 4 +15, Texture2D with 6 mips); rough or frosted glass samples the blurrier mips. Rewriting that entry as
    // a view of mip 0 only makes every glass draw see the sharp image (frosted glass turns clear too).
    std::atomic<int>           g_sharpLogged{ 0 };
    std::atomic<std::uint64_t> g_sharpSwaps{ 0 };

    void SharpenGlassView(D3D12_GPU_DESCRIPTOR_HANDLE table)
    {
        constexpr std::uint32_t kSceneEntry = 15;
        rt::BufferView v{};
        if (!rt::LookupGpuTableAny(table, kSceneEntry, v) || !v.texture || v.viewDim != D3D12_SRV_DIMENSION_TEXTURE2D) {
            if (g_sharpLogged.fetch_add(1) < 4) {
                REX::WARN("Starlight: [glass] table {:#x} +15 is not a 2D texture (texture {:p}, viewDim {}); left alone", table.ptr,
                    static_cast<void*>(v.texture), v.viewDim);
            }
            return;
        }
        if (v.texMips <= 1 || v.texWidth < 640 || v.texDepthOrArray != 1) return;  // not the scene colour mip chain (0.2.43: recorded shape)
        auto* device = GetEngineDevice();
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        if (!device || !rt::GpuTableToCpu(table, kSceneEntry, cpu)) return;
        D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = v.format;
        sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sd.Texture2D.MostDetailedMip = 0;
        sd.Texture2D.MipLevels = 1;  // blurrier mips clamp to the sharp one
        device->CreateShaderResourceView(v.texture, &sd, cpu);
        const auto n = g_sharpSwaps.fetch_add(1);
        if (n < 2 || n % 3600 == 0) {
            REX::INFO("Starlight: [glass] view through glass sharpened ({}x{}, {} mips -> 1; {} so far)", v.texWidth, v.texHeight, v.texMips, n + 1);
        }
    }

    std::uint64_t CurrentFrame();
    void RestoreComputeState(ID3D12GraphicsCommandList* list, const ListState& s);  // defined further down
    thread_local bool t_inSss = false;  // 0.89.0 (P79): inside one of the game's skin blur passes
    thread_local int  t_sssPass = 0;    // 0.102.2: which: 0 = across, 1 = down

    // 0.89.0: the skin blur's two inputs (its space4 t0 and t1: R16G16 direct light luminance, RGBA8 chroma) are found among
    // the draw's tables by format, then MergeSkinLight adds the lamp light on skin into them.
    void MergeSkinAtDraw(L* l)
    {
        const auto& s = StateFor(l);
        rt::BufferView lum{}, chr{};
        std::size_t table = 0;
        UINT offset = 0;
        bool found = false;
        for (table = 0; table < s.graphicsTables.size() && !found; ++table) {
            const auto t = s.graphicsTables[table];
            if (!t.ptr) continue;
            for (offset = 0; offset < 4 && !found; ++offset) {
                found = rt::LookupGpuTableAny(t, offset, lum) && lum.texture && !lum.uav && lum.format == DXGI_FORMAT_R16G16_UNORM &&
                        rt::LookupGpuTableAny(t, offset + 1, chr) && chr.texture && !chr.uav && chr.format == DXGI_FORMAT_R8G8B8A8_UNORM &&
                        lum.texWidth == chr.texWidth && lum.texHeight == chr.texHeight;
                if (found) break;
            }
            if (found) break;
        }
        const char* result = "skipped: the blur's input textures were not found";
        // 0.102.2 (developer, probe key): pictures of what the blur reads. Its other inputs follow the two (space4 t2 the bounce
        // light, t5 the blur's width and strength, t6 the surface type).
        const bool pictures = found && rt::SkinPicturesWanted(t_sssPass);
        if (pictures) {
            static constexpr const char* kName[2][8] = {
                { "1 across in, luminance", "2 across in, chroma", "3 across in, bounce light", "4 across in, width", "4 across in, type",
                  "4 across in, albedo", "4 across in, AO", "4 across in, AO 2" },
                { "7 down in, luminance", "8 down in, chroma", "9 down in, bounce light", "9 down in, width", "9 down in, type",
                  "9 down in, albedo", "9 down in, AO", "9 down in, AO 2" } };
            static constexpr UINT kAt[6] = { 2, 5, 6, 3, 4, 7 };
            if (t_sssPass == 0) rt::NoteSkinPictureTarget(lum.texture);
            t_injecting = true;
            rt::SkinPicture(GetEngineDevice(), l, kName[t_sssPass][0], lum.texture);
            rt::SkinPicture(GetEngineDevice(), l, kName[t_sssPass][1], chr.texture);
            for (int i = 0; i < 6; ++i) {
                rt::BufferView v{};
                if (rt::LookupGpuTableAny(s.graphicsTables[table], offset + kAt[i], v) && v.texture && !v.uav)
                    rt::SkinPicture(GetEngineDevice(), l, kName[t_sssPass][2 + i], v.texture);
            }
            t_injecting = false;
        }
        if (found && rt::SkinBlurOn()) {
            t_injecting = true;
            result = rt::MergeSkinLight(GetEngineDevice(), l, lum.texture, chr.texture);
            if (std::string_view(result) == "applied") RestoreComputeState(l, s);
            t_injecting = false;
        }
        if (pictures) {
            REX::INFO("Starlight: [skinpic] pass {}: lamp light merge: {}", t_sssPass, result);
            if (t_sssPass == 0 && std::string_view(result) == "applied") {
                t_injecting = true;
                rt::SkinPicture(GetEngineDevice(), l, "6 merged, luminance", lum.texture);
                rt::SkinPicture(GetEngineDevice(), l, "6 merged, chroma", chr.texture);
                t_injecting = false;
            }
            rt::SkinPicturesPassDone(t_sssPass);
        }
        static std::atomic<const char*> s_last{ nullptr };
        static std::atomic<int> lines{ 0 };
        // the second blur draw of a frame has nothing waiting: not worth a line (0.89.1: it filled the log)
        if (std::string_view(result) != "no skin light waiting" && s_last.exchange(result) != result && lines.fetch_add(1) < 40)
            REX::INFO("Starlight: [skin] lamp light into the skin blur: {} (table {} +{}, {}x{})", result, table, offset,
                found ? lum.texWidth : 0u, found ? lum.texHeight : 0u);
    }

    // 0.110.2 (developer, probe key): the blur's saved inputs can be clean while the screen is not (another person showing
    // on skin). The next full-screen draw that reads what the blur wrote puts the picture together (Composite): everything
    // it reads is saved, its space4 t0 to t10.
    void FinalPicturesAtDraw(L* l, ID3D12Resource* lum)
    {
        const auto& s = StateFor(l);
        for (const auto t : s.graphicsTables) {
            if (!t.ptr) continue;
            bool reads = false;
            rt::BufferView v{};
            for (UINT i = 0; i <= 10 && !reads; ++i) reads = rt::LookupGpuTableAny(t, i, v) && !v.uav && v.texture == lum;
            if (!reads) continue;
            t_injecting = true;
            for (UINT i = 0; i <= 10; ++i) {
                rt::BufferView in{};
                if (rt::LookupGpuTableAny(t, i, in) && in.texture && !in.uav)
                    rt::SkinPicture(GetEngineDevice(), l, std::format("10 final t{:02}", i).c_str(), in.texture);
            }
            t_injecting = false;
            rt::FinalPicturesTaken();
            return;
        }
    }

    std::uint64_t CurrentFrame();
    // 0.106.2: the game's lamp shader (its table was just bound on this list) has three root constants; the second is how much deeper
    // skin's colour gets in creases. The first few are logged with every set of constants, in case the layout is not as read.
    thread_local L* t_lampList = nullptr;
    void NoteLampConstants(L* l)
    {
        if (t_lampList != l) return;
        t_lampList = nullptr;
        const auto& s = StateFor(l);
        static std::atomic<int> logged{ 0 };
        const bool log = logged.load() < 3 && logged.fetch_add(1) < 3;
        std::string text;
        for (UINT i = 0; i < kTrackedRootParams; ++i) {
            const UINT n = s.computeConstCount[i];
            if (n == 3) rt::NoteSkinDeepen(std::bit_cast<float>(s.computeConsts[i][1]));
            if (log && n) {
                text += std::format(" root {} ({}):", i, n);
                for (UINT k = 0; k < (std::min)(n, 6u); ++k) text += std::format(" {:08X} = {:.4g}", s.computeConsts[i][k], std::bit_cast<float>(s.computeConsts[i][k]));
            }
        }
        if (log) REX::INFO("Starlight: [skin] constants of the game's lamp shader:{}", text.empty() ? " none" : text);
    }
    void NotePass(const void* l) { rt::NoteListPass(l, t_curPass >= 0 ? g_passes[t_curPass].name : nullptr, CurrentFrame()); }  // 0.106.1
    // 0.112.0: glass and water in a live comparison. The game's reflection on them is part of their own draw, so each draw
    // runs twice, scissored to one side each: the "off" side with the game's table, the ray-traced side with a copy of it
    // that has the reflection cubemap black (and the sharper see-through picture), as in normal play.
    constexpr std::uint32_t kCloneEntries = 64, kClones = 1024, kCloneFirst = 256;  // spare slots; 0..255 are Compare's
    std::mutex g_cloneLock;
    std::unordered_map<UINT64, UINT64> g_clones;  // the game's table -> our copy, this frame
    std::uint64_t g_cloneFrame = 0;
    std::uint32_t g_cloneNext = 0;
    std::atomic<std::uint64_t> g_splitGlass{ 0 }, g_splitWater{ 0 };

    void BlackenProbeArrays(D3D12_GPU_DESCRIPTOR_HANDLE table)
    {
        auto* device = GetEngineDevice();
        std::lock_guard lock(g_blackCubeLock);
        for (std::uint32_t e = 0; device && g_cubeBlankProbe && e < 32; ++e) {
            rt::BufferView v{};
            D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
            if (!rt::LookupGpuTableAny(table, e, v) || v.texture != g_cubeBlankProbe || v.viewDim != D3D12_SRV_DIMENSION_TEXTURECUBEARRAY ||
                !rt::GpuTableToCpu(table, e, cpu))
                continue;
            for (const auto& b : g_blackCubes) {
                if (!b.array || b.format != v.format) continue;
                D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
                sd.Format = b.format;
                sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
                sd.TextureCubeArray.MipLevels = 1;
                sd.TextureCubeArray.NumCubes = b.slices / 6;
                device->CreateShaderResourceView(b.res.Get(), &sd, cpu);
                break;
            }
        }
    }

    bool RaySideTable(D3D12_GPU_DESCRIPTOR_HANDLE game, bool glass, D3D12_GPU_DESCRIPTOR_HANDLE& out)
    {
        const std::lock_guard lock(g_cloneLock);
        const std::uint64_t frame = CurrentFrame();
        if (frame != g_cloneFrame) {
            g_cloneFrame = frame;
            g_clones.clear();
        }
        if (const auto it = g_clones.find(game.ptr); it != g_clones.end()) {
            out.ptr = it->second;
            return true;
        }
        if (g_clones.size() >= kClones / 4) return false;  // the ring must outlast the frames still being drawn
        const int exact = rt::CloneTable(GetEngineDevice(), game, kCloneEntries, kCloneFirst + (g_cloneNext++ % kClones) * kCloneEntries, out);
        if (exact < 0) return false;
        if (glass) {
            if (g_hideGlassProbe.load(std::memory_order_relaxed) && !g_starMapOpen.load(std::memory_order_relaxed)) HideGlassProbe(out);
            if (g_sharpGlass.load(std::memory_order_relaxed)) SharpenGlassView(out);
            BlackenProbeArrays(out);
        } else {
            BlackenProbeArrays(out);
        }
        g_clones.emplace(game.ptr, out.ptr);
        static std::atomic<int> said{ 0 };
        if (said.fetch_add(1) < 6)
            REX::INFO("Starlight: [compare] {} table {:#x} copied for the ray-traced side: {} of {} entries exact", glass ? "glass" : "water",
                game.ptr, exact, kCloneEntries);
        return true;
    }

    template <class Draw>
    bool SplitDraw(L* l, Draw draw)
    {
        if (t_injecting || !rt::compare::On()) return false;
        const bool glass = t_inOitTransparency;
        const bool water = !glass && t_curPass >= 0 && t_curPass == g_waterPass && g_waterRtPass && g_waterRtOnly.load() && rt::ThinGlassMode() != 0;
        if (!glass && !water) return false;
        const auto& s = StateFor(l);
        const auto table = s.graphicsTables[4];
        const D3D12_RECT all = s.scissor;
        if (!table.ptr || all.right <= all.left || s.viewport.Width <= 0.0f) return false;
        if (glass) {  // smoke and the like have no cubemap there and look the same on both sides
            rt::BufferView probe{};
            if (!rt::LookupGpuTableAny(table, 7, probe) || !probe.texture ||
                (probe.viewDim != D3D12_SRV_DIMENSION_TEXTURECUBE && probe.viewDim != D3D12_SRV_DIMENSION_TEXTURECUBEARRAY))
                return false;
        }
        UINT side[3];
        rt::compare::SideConstants(side);
        const float edge = std::bit_cast<float>(side[1]), sign = std::bit_cast<float>(side[2]);
        const LONG x = std::clamp(static_cast<LONG>(s.viewport.TopLeftX + edge * s.viewport.Width + 0.5f), all.left, all.right);
        D3D12_RECT off = all, on = all;
        if (sign > 0.0f) off.right = on.left = x;
        else on.right = off.left = x;
        auto scissor = [&](const D3D12_RECT& r) { Orig<void(STDMETHODCALLTYPE*)(L*, UINT, const D3D12_RECT*)>(kRSSetScissorRects)(l, 1, &r); };
        auto bind = [&](D3D12_GPU_DESCRIPTOR_HANDLE h) { Orig<void(STDMETHODCALLTYPE*)(L*, UINT, D3D12_GPU_DESCRIPTOR_HANDLE)>(kSetGraphicsRootDescriptorTable)(l, 4, h); };
        const bool prev = t_injecting;
        t_injecting = true;
        if (off.right > off.left) {
            scissor(off);
            draw();
        }
        if (on.right > on.left) {
            // the thick glass (doors) layer is left out on the ray-traced side, as in normal play (0.2.48)
            rt::BufferView v{};
            const bool thick = glass && g_skipThickGlassLayer.load(std::memory_order_relaxed) && !g_starMapOpen.load(std::memory_order_relaxed) &&
                               rt::LookupGpuTableAny(table, 7, v) && v.texture && v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBE;
            if (!thick) {
                D3D12_GPU_DESCRIPTOR_HANDLE rays{};
                const bool copy = RaySideTable(table, glass, rays);
                scissor(on);
                if (copy) bind(rays);
                draw();
                if (copy) bind(table);
                (glass ? g_splitGlass : g_splitWater).fetch_add(1);
            }
        }
        scissor(all);
        t_injecting = prev;
        static std::atomic<std::uint64_t> draws{ 0 };
        if (draws.fetch_add(1) % 3000 == 100)
            REX::INFO("Starlight: [compare] drawn twice so far: glass {}, water {}", g_splitGlass.load(), g_splitWater.load());
        return true;
    }

    void STDMETHODCALLTYPE H_DrawInstanced(L* l, UINT a, UINT b, UINT c, UINT d)
    {
        if (!t_injecting) NotePass(l);
        if (t_inGatherIndirect && t_surveyDraws > 0) {
            --t_surveyDraws;
            SurveyDraw(l, "DrawInstanced", a, b);
        }
        if (t_glassDraws > 0) {
            --t_glassDraws;
            SurveyDraw(l, "DrawInstanced", a, b, t_glassPassName);
        }
        if (t_suppressDraws) return;  // 0.2.5 skip test
        if (t_inSss && a == 3 && !t_injecting && (rt::SkinBlurOn() || rt::SkinPicturesWanted(t_sssPass))) MergeSkinAtDraw(l);
        if (a == 3 && !t_inSss && !t_injecting)
            if (auto* lum = rt::FinalPictureTarget()) FinalPicturesAtDraw(l, lum);
        if (a == 2 && b != 0 && !t_injecting) {  // 0.65.0: terrain patches are instances of 2 control points
            const auto& s = StateFor(l);
            rt::NoteTerrainDraw(s.graphicsTables[3], s.graphicsTables[4], CurrentFrame());
        }
        if (auto* o = Obs(l); o && o->draws++ == 0) {
            o->indexed = false; o->drawCount = a; o->drawInstances = b;
        }
        auto draw = [&] { Orig<void(STDMETHODCALLTYPE*)(L*, UINT, UINT, UINT, UINT)>(kDrawInstanced)(l, a, b, c, d); };
        if (!SplitDraw(l, draw)) draw();
    }
    void STDMETHODCALLTYPE H_DrawIndexedInstanced(L* l, UINT a, UINT b, UINT c, INT d, UINT e)
    {
        if (!t_injecting) NotePass(l);
        if (t_inGatherIndirect && t_surveyDraws > 0) {
            --t_surveyDraws;
            SurveyDraw(l, "DrawIndexedInstanced", a, b);
        }
        if (t_glassDraws > 0) {
            --t_glassDraws;
            SurveyDraw(l, "DrawIndexedInstanced", a, b, t_glassPassName);
        }
        if (t_suppressDraws) return;  // 0.2.5 skip test
        if (auto* o = Obs(l); o && o->draws++ == 0) {
            o->indexed = true; o->drawCount = a; o->drawInstances = b;
        }
        auto draw = [&] { Orig<void(STDMETHODCALLTYPE*)(L*, UINT, UINT, UINT, INT, UINT)>(kDrawIndexedInstanced)(l, a, b, c, d, e); };
        if (!SplitDraw(l, draw)) draw();
    }
    // 0.2.10: remember the depth value each DSV is cleared with (the sun cascades are re-cleared with it).
    void STDMETHODCALLTYPE H_ClearDepthStencilView(L* l, D3D12_CPU_DESCRIPTOR_HANDLE dsv, D3D12_CLEAR_FLAGS flags, FLOAT depth,
        UINT8 stencil, UINT rects, const D3D12_RECT* r)
    {
        if ((flags & D3D12_CLEAR_FLAG_DEPTH) && rects == 0 && dsv.ptr) {
            std::lock_guard lock(g_dsvClearLock);
            g_dsvClearValue[dsv.ptr] = depth;
        }
        Orig<void(STDMETHODCALLTYPE*)(L*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CLEAR_FLAGS, FLOAT, UINT8, UINT, const D3D12_RECT*)>(
            kClearDepthStencilView)(l, dsv, flags, depth, stencil, rects, r);
    }

    // 0.108.0: live comparison. The game's lamp shader runs twice: as the game has it (its lamps and sun shadow maps), then
    // without what ray tracing replaces; the "off" side keeps the first picture. false = run it once, as always.
    thread_local L*              t_cmpList = nullptr;   // the list with the main view's lighting table bound, and our lamp list copy in it
    thread_local ID3D12Resource* t_cmpSlot = nullptr;
    thread_local bool            t_cmpLampsOff = false;
    std::atomic<std::uint64_t>   g_sunMapsEmptyFrame{ ~0ull };  // 0.110.0: the last frame the game's sun shadow maps were left empty
    std::atomic<bool>            g_cmpDropSun{ false };  // the game's sun shadow maps would be left empty now
    bool CompareLighting(L* l, ID3D12CommandSignature* sig, UINT maxCount, ID3D12Resource* args, UINT64 argOffset, ID3D12Resource* count, UINT64 countOffset)
    {
        if (!rt::compare::On() || t_cmpList != l || !t_cmpSlot || t_curPass != g_lightingPass) return false;
        const ListState s = StateFor(l);
        ID3D12Resource* light[2]{};  // direct light: RGBA8 chroma, R16G16 luminance
        for (std::uint32_t k = 8; k < 28 && !(light[0] && light[1]); ++k) {
            rt::BufferView v{};
            if (!rt::LookupGpuTableAny(s.computeTables[4], k, v) || !v.uav || !v.texture || v.texWidth < 640) continue;
            if (v.format == DXGI_FORMAT_R8G8B8A8_UNORM && !light[0]) light[0] = v.texture;
            if (v.format == DXGI_FORMAT_R16G16_UNORM && !light[1]) light[1] = v.texture;
        }
        if (!light[0] || !light[1]) {
            rt::compare::NoteResult("its two light pictures were not found: no lamps on the off side");
            return false;
        }
        auto* device = GetEngineDevice();
        auto run = [&] {
            Orig<void(STDMETHODCALLTYPE*)(L*, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64)>(kExecuteIndirect)(
                l, sig, maxCount, args, argOffset, count, countOffset);
        };
        constexpr auto kUav = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        const bool prev = t_injecting;
        t_injecting = true;
        if (!rt::compare::FillLampList(device, l, t_cmpSlot, true)) {
            t_injecting = prev;
            return false;
        }
        RestoreComputeState(l, s);
        run();
        rt::compare::Keep(device, l, rt::compare::kDirectA, light[0], kUav);
        rt::compare::Keep(device, l, rt::compare::kDirectB, light[1], kUav);
        rt::compare::FillLampList(device, l, t_cmpSlot, !t_cmpLampsOff);
        D3D12_GPU_DESCRIPTOR_HANDLE sunless{};
        if (g_cmpDropSun.load()) sunless = rt::compare::SunlessTable(device, l, s.computeTables[3]);
        RestoreComputeState(l, s);
        if (sunless.ptr) l->SetComputeRootDescriptorTable(3, sunless);
        run();
        rt::compare::PutBack(device, l, rt::compare::kDirectA, light[0], kUav);
        rt::compare::PutBack(device, l, rt::compare::kDirectB, light[1], kUav);
        RestoreComputeState(l, s);
        t_injecting = prev;
        if (sunless.ptr || !g_cmpDropSun.load()) rt::compare::NoteResult("split");
        return true;
    }

    // 0.2.5: ExecuteIndirect (shadow maps are drawn this way). Counted as a draw in the pass survey.
    void STDMETHODCALLTYPE H_ExecuteIndirect(L* l, ID3D12CommandSignature* sig, UINT maxCount, ID3D12Resource* args, UINT64 argOffset,
        ID3D12Resource* count, UINT64 countOffset)
    {
        if (!t_injecting) { NotePass(l); NoteLampConstants(l); }
        if (t_particleLighting && !t_injecting) t_plArgs = { sig, maxCount, args, argOffset, count, countOffset };  // 0.6.114
        // 0.2.48: thick glass (the doors) is drawn twice: into the G-buffer (where the RT reflection lands) and again in
        // the transparency pass, which refracts a copy of the scene that already shows the door's reflection: a warped
        // second reflection on top. Those transparency draws bind their material's own TextureCube at table 4 +7 (thin
        // glass binds the probe cube array), so they can be told apart and skipped.
        // 0.37.5: not on the star map: its sun is drawn the same way (a cube texture at +7), so this skipped its surface.
        if (t_inOitTransparency && g_skipThickGlassLayer.load(std::memory_order_relaxed) && !g_starMapOpen.load(std::memory_order_relaxed) && !rt::compare::On()) {
            const auto t4 = StateFor(l).graphicsTables[4];
            rt::BufferView v{};
            if (t4.ptr && rt::LookupGpuTableAny(t4, 7, v) && v.texture && v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBE) {
                static std::atomic<std::uint64_t> skipped{ 0 };
                const auto n = skipped.fetch_add(1);
                if (n < 2 || n % 3600 == 0) {
                    REX::INFO("Starlight: thick-glass see-through layer skipped ({} draws in this batch, {} batches so far)", maxCount, n + 1);
                }
                return;
            }
        }
        if (t_glassDraws > 0) {
            --t_glassDraws;
            SurveyDraw(l, "ExecuteIndirect", maxCount, 0, t_glassPassName);
            REX::INFO("Starlight: {}   command signature {:p}, args {:p} +{}, count buffer {:p}", t_glassPassName,
                static_cast<void*>(sig), static_cast<void*>(args), argOffset, static_cast<void*>(count));
        }
        if (t_suppressDraws) return;
        if (!t_injecting && t_cmpSlot && CompareLighting(l, sig, maxCount, args, argOffset, count, countOffset)) return;  // 0.108.0
        if (auto* o = Obs(l); o && o->draws++ == 0) {
            o->indexed = true; o->drawCount = maxCount; o->drawInstances = 0;
        }
        auto draw = [&] { Orig<void(STDMETHODCALLTYPE*)(L*, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64)>(kExecuteIndirect)(
            l, sig, maxCount, args, argOffset, count, countOffset); };
        if (!SplitDraw(l, draw)) draw();  // 0.112.0: only glass and water passes; anything else draws once
    }
    // 0.112.0: the fog in a live comparison. The game's volume lighting runs twice: with its sun shadow maps (kept for the "off"
    // side), then without them; our fog passes work on that second result (the pass hook) and the kept side is put back.
    thread_local L*              t_fogSplit = nullptr;
    thread_local ID3D12Resource* t_fogSplitVolume = nullptr;
    thread_local bool            t_fogSunless = false;  // the second run had no sun shadow maps
    bool SplitFog(L* l, UINT x, UINT y, UINT z)
    {
        if (!rt::compare::On() || t_curPass != g_fogPass || g_fogPass < 0) return false;
        const ListState s = StateFor(l);
        rt::BufferView vol{};
        if (!s.computeTables[3].ptr || !s.computeTables[4].ptr || !rt::LookupGpuTableAny(s.computeTables[4], 1, vol) || !vol.texture ||
            !vol.uav || vol.texWidth != 256 || vol.texHeight != 192 || vol.texDepthOrArray != 96)
            return false;
        auto* device = GetEngineDevice();
        auto run = [&] { Orig<void(STDMETHODCALLTYPE*)(L*, UINT, UINT, UINT)>(kDispatch)(l, x, y, z); };
        D3D12_RESOURCE_BARRIER done{};
        done.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        done.UAV.pResource = vol.texture;
        const bool prev = t_injecting;
        t_injecting = true;
        run();
        l->ResourceBarrier(1, &done);
        constexpr auto kUav = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        if (rt::compare::Keep(device, l, rt::compare::kFog, vol.texture, kUav)) {
            const bool drop = g_cmpDropSun.load();  // indoors the game's maps may be in use on both sides
            const auto sunless = drop ? rt::compare::SunlessTable(device, l, s.computeTables[3], 3) : D3D12_GPU_DESCRIPTOR_HANDLE{};
            if (!drop || sunless.ptr) {
                RestoreComputeState(l, s);
                if (drop) l->SetComputeRootDescriptorTable(3, sunless);
                t_fogSunless = drop;
                run();
                l->ResourceBarrier(1, &done);
                t_fogSplit = l;
                t_fogSplitVolume = vol.texture;
            }
            RestoreComputeState(l, s);
        }
        t_injecting = prev;
        return true;
    }

    void STDMETHODCALLTYPE H_Dispatch(L* l, UINT x, UINT y, UINT z)
    {
        if (!t_injecting && SplitFog(l, x, y, z)) return;
        if (!t_injecting) {
            NotePass(l);
            NoteLampConstants(l);
            if (auto* o = Obs(l); o && o->dispatches++ == 0) {
                o->dispX = x; o->dispY = y; o->dispZ = z;
            }
            auto& s = StateFor(l);
            s.lastDispatchX = x; s.lastDispatchY = y; s.lastDispatchZ = z;
            ++t_dispatchCount;
        }
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, UINT, UINT)>(kDispatch)(l, x, y, z);
    }
    void STDMETHODCALLTYPE H_SetPipelineState(L* l, ID3D12PipelineState* p)
    {
        if (!t_injecting) StateFor(l).pso = p;
        Orig<void(STDMETHODCALLTYPE*)(L*, ID3D12PipelineState*)>(kSetPipelineState)(l, p);
    }
    void STDMETHODCALLTYPE H_SetComputeRootSignature(L* l, ID3D12RootSignature* r)
    {
        if (!t_injecting) {
            auto& s = StateFor(l);
            if (s.computeRootSig != r) {  // a new root signature invalidates all root bindings
                s.computeTables = {};
                s.computeConstCount = {};
                s.computeRootKind = {};
            }
            s.computeRootSig = r;
        }
        Orig<void(STDMETHODCALLTYPE*)(L*, ID3D12RootSignature*)>(kSetComputeRootSignature)(l, r);
    }
    void STDMETHODCALLTYPE H_SetGraphicsRootSignature(L* l, ID3D12RootSignature* r)
    {
        if (!t_injecting) {
            auto& s = StateFor(l);
            if (s.graphicsRootSig != r) {
                s.graphicsTables = {};
                s.graphicsRootCbv = {};
            }
            s.graphicsRootSig = r;
        }
        Orig<void(STDMETHODCALLTYPE*)(L*, ID3D12RootSignature*)>(kSetGraphicsRootSignature)(l, r);
    }
    // 0.2.54: every distinct root-table-1 handle the game binds (compute or graphics), newest last. The scene table moves
    // to a new heap slot every frame, and at some locations the RT build pass binds something else in slot 1, so the
    // build picks the newest handle here that currently holds the scene table.
    constexpr std::uint32_t kTable1Ring = 64;
    std::array<std::atomic<std::uint64_t>, kTable1Ring> g_table1Ring{};
    std::atomic<std::uint32_t> g_table1Pos{ 0 };
    inline void NoteTable1(std::uint64_t h)
    {
        thread_local std::uint64_t last = 0;
        if (!h || h == last) return;
        last = h;
        g_table1Ring[g_table1Pos.fetch_add(1) % kTable1Ring].store(h, std::memory_order_relaxed);
    }

    // 0.101.5 (owner): shown in our own banner at the top of the screen (rt::bench::Message), longer and clear of the game's tips;
    // the game's corner message below is only for when the banner cannot be seen.
    // 0.3.1: hotkey feedback. Logs the line and shows it as a HUD message (the game's own top-left notification), sent
    // from the game's main thread through the SFSE task queue (hotkeys are polled on a render thread).
    std::atomic<bool> g_quietMessages{ false };  // 0.43.2: no messages over the game while the benchmark takes pictures

    void Announce(std::string_view what, std::string_view state, bool always = false)  // 0.5.156: always = even with bOnScreenMessages=0
    {
        REX::INFO("Starlight: {} -> {}", what, state);
        rt::soak::Event("KEY", std::format("{} -> {}", what, state));  // 0.5.205
        rt::overlay::Notify(what == "Warning" ? "WARN" : "KEY", std::format("{}: {}", what, state));  // 0.5.206
        rt::overlay::NoteState(what, state);
        if (g_quietMessages.load() || campath::Playing() || (!g_onScreenMessages && !always)) return;  // 0.59.0: none in takes
        const auto* tasks = SFSE::GetTaskInterface();
        if (!tasks) return;
        std::string text = std::format("Starlight - {}: {}", what, state);  // 0.5.263: the mod's name (owner, 2026-12-02)
        // 0.101.5: long enough to read: 6 s for "Reflections: on", up to 15 s; things the player should act on stay longer
        const unsigned seconds = what == "Tip" ? 20u : what == "Warning" || what == "Safe start" || what == "Slow frames" ? 15u
                                 : (std::min)(5u + static_cast<unsigned>(text.size()) / 15u, 15u);
        tasks->AddTask([text = std::move(text), key = std::string(what), seconds]() {
            std::wstring wide(text.size(), L'\0');
            wide.resize(static_cast<std::size_t>((std::max)(0, MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), wide.data(), static_cast<int>(wide.size())))));
            const bool banner = !wide.empty() && rt::bench::Message(key, wide, seconds);
            static bool s_logged = false;
            if (!std::exchange(s_logged, true)) REX::INFO("Starlight: [message] messages are shown {}", banner ? "in the banner at the top" : "in the game's corner (the banner cannot be seen here)");
            if (banner) return;
            // Same layout as CommonLibSF's RE::ShowHUDMessageEvent (0x18 B); its header doesn't compile on its own here.
            struct HudMessage { RE::BSFixedString text, sound; bool canThrottle, isWarning; };
            static_assert(sizeof(HudMessage) == 0x18);
            using GetSourceFn = RE::BSTEventSource<HudMessage>* (*)();
            static REL::Relocation<GetSourceFn> getSource{ REL::ID(86800) };  // ShowHUDMessageEvent::GetEventSource
            if (auto* source = getSource()) {
                HudMessage ev{ RE::BSFixedString(text.c_str()), RE::BSFixedString(""), false, false };
                source->Notify(ev);
            }
        });
    }

    // 0.46.7 (owner): the release's Numpad keys are the settings of the menu. 0 Reflections, 1 Bounce Lighting, 2 RT Lamps,
    // 3 Sun Shadows, 4 Glass Reflections, 5 Ray Reconstruction, 6 Water Reflections, 7 Glass Refraction (each on / off),
    // 8 Reflection Amount (level 1 to 5, then back to 1), 9 Ray Tracing Quality (Low to Insane, then back to Low).
    bool HotRtIsOff() { return g_masterOff.load() || g_baselineOff.load(); }
    void HotEffect(int e)
    {
        if (HotRtIsOff()) { Announce(kMeName[e], "ray tracing is off (F8 turns it back on)"); return; }
        const bool on = !g_menuEffectOn[e].load();
        g_menuEffectOn[e] = on;
        if (on && (g_menuForcedOff.fetch_and(~(1u << e)) & (1u << e)) != 0) rt::osf::SetEffect(e, true);  // 0.64.3
        g_menuOffPending &= ~(1u << e);
        SetMenuEffect(e, on);
        ApplyMenuEffectOffs();
        rt::soak::SettingsSnapshot(std::format("Numpad: {} {}", kMeName[e], on ? "On" : "Off"));
        Announce(kMeName[e], on ? "on" : "off");
    }
    void HotRefraction()
    {
        if (HotRtIsOff()) { Announce("Glass Refraction", "ray tracing is off (F8 turns it back on)"); return; }
        const int on = g_refractionNow.load() ? 0 : 1;
        g_refractionNow = on;
        rt::SetGlassRefraction(on ? (g_refractionIni > 0 ? g_refractionIni : 1) : 0);
        rt::soak::SettingsSnapshot(std::format("Numpad: Glass Refraction {}", on ? "On" : "Off"));
        Announce("Glass Refraction", on ? "on" : "off");
    }
    void HotAmount()
    {
        const int level = (g_amountNow.load() + 1) % kReflLevels;
        g_amountNow = level;
        float gloss = 0.0f, strength = 0.0f;
        ReflLevelLook(level, gloss, strength);
        rt::SetReflectionLook(gloss, strength);
        rt::soak::SettingsSnapshot(std::format("Numpad: Reflection Amount level {}", level + 1));
        Announce("Reflection Amount", std::format("level {} of {}{}", level + 1, kReflLevels, level == 2 ? " (default)" : ""));
    }
    void HotQuality()
    {
        if (HotRtIsOff()) { Announce("Ray Tracing Quality", "ray tracing is off (F8 turns it back on)"); return; }
        static constexpr const char* kQ[6] = { "Off", "Low", "Medium", "High", "Ultra", "Insane" };
        const int q = g_appliedRefl >= 1 && g_appliedRefl < 5 ? g_appliedRefl + 1 : 1;
        ApplyQuality(q, q, "Numpad");
        Announce("Ray Tracing Quality", kQ[q]);
    }

    // 0.5.237: one-time survey of everything the water passes bind (first 160 distinct entries), to find the game's wave
    // normal / displacement textures for the RT water reflection: pass, root, entry, view kind, size, format.
    std::mutex g_waterSurveyLock;
    std::vector<std::tuple<int, bool, UINT, std::uint32_t, void*>> g_waterSurveySeen;
    void WaterBindSurvey(D3D12_GPU_DESCRIPTOR_HANDLE h, UINT index, bool compute)
    {
        // 0.5.238: the Water pass itself only (0.5.237's 160 lines all went to WaterMV, the motion-vector pass), and only
        // textures and constant buffers (the wave maps and the water constants); 300 lines.
        if (!g_verboseLog || t_curPass != g_waterPass) return;  // 0.46.8: the survey logs only with bVerboseLog
        for (std::uint32_t e = 0; e < 32; ++e) {
            rt::BufferView v{};
            if (!rt::LookupGpuTableAny(h, e, v)) continue;
            void* res = v.texture ? static_cast<void*>(v.texture) : static_cast<void*>(v.resource);
            if (!res && !v.cbv) continue;
            const auto key = std::make_tuple(t_curPass, compute, index, e, res);
            {
                std::lock_guard lock(g_waterSurveyLock);
                if (g_waterSurveySeen.size() >= 300) return;
                bool seen = false;
                for (const auto& k : g_waterSurveySeen) seen |= k == key;
                if (seen) continue;
                g_waterSurveySeen.push_back(key);
            }
            if (v.texture) {
                REX::INFO("Starlight: [water-survey] {} {} root {} +{}: {} texture dim {} view {} {}x{} x{} mips {} format {} ({:p})",
                    g_passes[t_curPass].name, compute ? "compute" : "graphics", index, e, v.uav ? "UAV" : "SRV", v.texDim, v.viewDim,
                    v.texWidth, v.texHeight, v.texDepthOrArray, v.texMips, static_cast<int>(v.format), res);
            } else if (v.cbv) {
                REX::INFO("Starlight: [water-survey] {} {} root {} +{}: CBV {} B at {:#x}", g_passes[t_curPass].name,
                    compute ? "compute" : "graphics", index, e, v.sizeBytes, v.gpuva);
            }
        }
    }

    void STDMETHODCALLTYPE H_SetGraphicsRootDescriptorTable(L* l, UINT index, D3D12_GPU_DESCRIPTOR_HANDLE h)
    {
        if (!t_injecting && h.ptr && t_curPass >= 0 && t_curPass < 64 && g_keepProbesPass[t_curPass] && t_curPass != g_gatherIndirectPass)
            { ProtectWaterTable(h, index, false, t_curPass == g_waterPass); WaterBindSurvey(h, index, false); }  // 0.5.233
        if (!t_injecting && index < 16) StateFor(l).graphicsTables[index] = h;
        if (!t_injecting && index == 1) NoteTable1(h.ptr);  // 0.2.54
        if (!t_injecting) CubeSurvey(false, index, h);  // 0.5.129
        if (t_inOitTransparency && index == 4 && h.ptr) {
            if (rt::compare::On()) RestoreGlassProbe(h);  // 0.112.0: the game's own here; SplitDraw changes a copy for the RT side
            else if (g_hideGlassProbe.load(std::memory_order_relaxed) && !g_starMapOpen.load(std::memory_order_relaxed)) HideGlassProbe(h);  // 0.2.39 (G2); 0.37.4
            if (g_sharpGlass.load(std::memory_order_relaxed) && !rt::compare::On()) SharpenGlassView(h);   // 0.2.42
            // 0.5.23: the same scene-colour texture (table 4 + 15, a mip chain of the lit image before transparencies)
            // goes to DLSS Ray Reconstruction as its colour-before-transparency guide.
            rt::BufferView sv{};
            if (rt::LookupGpuTableAny(h, 15, sv) && sv.texture && sv.viewDim == D3D12_SRV_DIMENSION_TEXTURE2D && sv.texMips > 1 &&
                sv.texWidth >= 640 && sv.texDepthOrArray == 1) {
                rt::NoteColorBeforeTransparency(sv.texture);
            }
        }
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, D3D12_GPU_DESCRIPTOR_HANDLE)>(kSetGraphicsRootDescriptorTable)(l, index, h);
    }
    void STDMETHODCALLTYPE H_SetGraphicsRootConstantBufferView(L* l, UINT index, D3D12_GPU_VIRTUAL_ADDRESS va)
    {
        if (!t_injecting && index < 16) StateFor(l).graphicsRootCbv[index] = va;
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, D3D12_GPU_VIRTUAL_ADDRESS)>(kSetGraphicsRootConstantBufferView)(l, index, va);
    }
    // 0.2.58: the main view's tiled lighting (TiledDeferredLight, PSO 11798/11809) binds a compute root table 4 holding its
    // local-light constant buffers (cb0/cb1/cb2 space4 = 64 KB shadow data, 40 KB, 64 KB light records) and the light
    // index ranges (t0 space4, one 48-byte struct). Recognised by the 40 KB CBV; the light records are the 64 KB CBV right
    // after it. A render-resolution UAV texture in the same table rules out the probe (cubemap) lighting views.
    ID3D12Device* GetEngineDevice();
    void RestoreComputeState(ID3D12GraphicsCommandList* list, const ListState& s);  // defined further down
    std::uint64_t CurrentFrame();  // 0.5.36: defined after g_frameCounter
    void NoteLightTable(L* list, D3D12_GPU_DESCRIPTOR_HANDLE h)
    {
        t_lampList = nullptr;
        t_cmpList = nullptr;  // 0.108.0
        t_cmpSlot = nullptr;
        if (!h.ptr) return;
        // 0.2.60: fast path with the layout seen in 0.2.58's log: +0 ranges (48 B), +1 64 KB, +2 40 KB, +3 64 KB light
        // records, +15 the render-resolution UAV. Checked on every bind (a thread can bind the same table handle again in a
        // later frame with new contents, which 0.2.58 skipped: the lights then blinked off).
        {
            rt::BufferView c0{}, c2{}, c3{}, u{};
            if (rt::LookupGpuTableAny(h, 2, c2) && c2.cbv && c2.sizeBytes == 40960) {
                if (rt::LookupGpuTableAny(h, 3, c3) && c3.cbv && c3.sizeBytes == 65536 && rt::LookupGpuTableAny(h, 0, c0) &&
                    !c0.cbv && c0.resource && c0.stride == 48 && rt::LookupGpuTableAny(h, 15, u) && u.uav && u.texture &&
                    u.texWidth >= 640) {
                    t_lampList = list;
                    rt::NoteStrandSource(h, CurrentFrame());  // 0.94.0 (P83): where the hair strand direction is; 0.105.1: also when the capture is skipped
                    // 0.49.8: entry 0 can still hold our own emptied lamp ranges (written below) if the game binds the
                    // table again without filling it. That is not the game's data: keep the copy we already have.
                    if (rt::IsLightCopySlot(c0.resource)) {
                        t_cmpList = list;
                        t_cmpSlot = c0.resource;
                        t_cmpLampsOff = true;
                        static std::atomic<std::uint64_t> own{ 0 };
                        const std::uint64_t n = own.fetch_add(1) + 1;
                        if ((n & (n - 1)) == 0) REX::INFO("Starlight: [lamps] lamp table still holds our own entry: capture skipped ({} so far)", n);
                        return;
                    }
                    const bool prev = t_injecting;
                    t_injecting = true;
                    bool switchOff = false;
                    auto* device = GetEngineDevice();
                    ID3D12Resource* slot = rt::CaptureLocalLights(device, list, c3.gpuva, c0.gpuva, h, switchOff);
                    {
                        // 0.5.36: lamp flicker outdoors (Jemison) with RT lamps on. Log every lamp-list capture for a while
                        // after RT lamps are switched on: how many per frame, from which source, and whether the game's
                        // lamps were switched off for that table.
                        static std::atomic<int> logged{ 0 };
                        static std::atomic<std::uint64_t> lastFrame{ 0 };
                        static std::atomic<int> perFrame{ 0 };
                        const std::uint64_t f = CurrentFrame();
                        if (lastFrame.exchange(f) != f) perFrame = 0;
                        const int nth = perFrame.fetch_add(1) + 1;
                        if (g_verboseLog && rt::DirectLightsMode() != 0 && logged.fetch_add(1) < 120) {  // 0.46.8: verbose log only
                            REX::INFO("Starlight: [lamps] capture frame {} #{}: records {:#x}, ranges {:#x}, table {:#x}, list {:p}, thread {}, game lamps {}",
                                f, nth, c3.gpuva, c0.gpuva, h.ptr, static_cast<void*>(list), GetCurrentThreadId(),
                                slot && switchOff ? "switched off" : "left on");
                        }
                    }
                    RestoreComputeState(list, StateFor(list));  // 0.4.3: the GPU copy changed the compute state
                    t_cmpList = list;  // 0.108.0
                    t_cmpSlot = slot;
                    t_cmpLampsOff = switchOff;
                    if (slot && switchOff && device) {
                        // 0.4.3: the game's lighting reads its lamp ranges through this table: point that entry at our
                        // copy with the point/box/spot ranges emptied, so its tiled lighting skips the lamps we draw.
                        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
                        if (rt::GpuTableToCpu(h, 0, cpu)) {
                            D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
                            sd.Format = DXGI_FORMAT_UNKNOWN;
                            sd.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
                            sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                            sd.Buffer.FirstElement = 65760 / 48;
                            sd.Buffer.NumElements = 1;
                            sd.Buffer.StructureByteStride = 48;
                            device->CreateShaderResourceView(slot, &sd, cpu);
                        }
                    }
                    t_injecting = prev;
                    return;
                }
            } else {
                return;  // not the lighting table (most binds end here after one lookup)
            }
        }
        thread_local std::uint64_t last = 0;  // only the diagnostic scan below is deduplicated
        if (h.ptr == last) return;
        last = h.ptr;
        constexpr std::uint32_t kScan = 24;
        rt::BufferView v[kScan]{};
        bool have[kScan]{};
        int k40 = -1, counts = -1;
        std::uint32_t uavWidth = 0;
        for (std::uint32_t k = 0; k < kScan; ++k) {
            have[k] = rt::LookupGpuTableAny(h, k, v[k]);
            if (!have[k]) continue;
            if (v[k].cbv && v[k].sizeBytes == 40960 && k40 < 0) k40 = static_cast<int>(k);
            if (!v[k].cbv && v[k].resource && v[k].stride == 48 && v[k].sizeBytes <= 48 * 4 && counts < 0) counts = static_cast<int>(k);
            if (v[k].uav && v[k].texture) uavWidth = (std::max)(uavWidth, v[k].texWidth);
        }
        if (k40 < 0) return;
        int lightsAt = -1;
        if (k40 + 1 < static_cast<int>(kScan) && have[k40 + 1] && v[k40 + 1].cbv && v[k40 + 1].sizeBytes == 65536) lightsAt = k40 + 1;
        static std::atomic<int> logged{ 0 };
        if (logged.fetch_add(1) < 2) {
            std::string s;
            for (std::uint32_t k = 0; k < kScan; ++k) {
                if (!have[k]) continue;
                s += std::format(" +{}:{}{}", k, v[k].cbv ? "CBV" : v[k].uav ? "UAV" : "SRV",
                    v[k].texture ? std::format("(tex {}x{})", v[k].texWidth, v[k].texHeight)
                                 : std::format("({} B, stride {})", v[k].sizeBytes, v[k].stride));
            }
            REX::INFO("Starlight: [L] light table seen (lights at +{}, ranges at +{}, UAV width {}):{}", lightsAt, counts, uavWidth, s);
        }
    }

    void STDMETHODCALLTYPE H_SetComputeRootDescriptorTable(L* l, UINT index, D3D12_GPU_DESCRIPTOR_HANDLE h)
    {
        if (!t_injecting && h.ptr && t_curPass >= 0 && t_curPass < 64 && g_keepProbesPass[t_curPass] && t_curPass != g_gatherIndirectPass)
            { ProtectWaterTable(h, index, true, t_curPass == g_waterPass); WaterBindSurvey(h, index, true); }  // 0.5.233
        if (!t_injecting && index < kTrackedRootParams) StateFor(l).computeTables[index] = h;
        if (!t_injecting && index == 1) NoteTable1(h.ptr);
        if (!t_injecting && index == 4) NoteLightTable(l, h);  // 0.2.58
        if (!t_injecting) CubeSurvey(true, index, h);  // 0.5.129
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, D3D12_GPU_DESCRIPTOR_HANDLE)>(kSetComputeRootDescriptorTable)(l, index, h);
    }
    // 0.4.3: compute root descriptors, tracked so injected work can restore them.
    void NoteComputeRootVa(L* l, UINT index, D3D12_GPU_VIRTUAL_ADDRESS va, std::uint8_t kind)
    {
        if (t_injecting || index >= kTrackedRootParams) return;
        auto& s = StateFor(l);
        s.computeRootVa[index] = va;
        s.computeRootKind[index] = kind;
    }
    void STDMETHODCALLTYPE H_SetComputeRootCbv(L* l, UINT index, D3D12_GPU_VIRTUAL_ADDRESS va)
    {
        NoteComputeRootVa(l, index, va, 1);
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, D3D12_GPU_VIRTUAL_ADDRESS)>(kSetComputeRootConstantBufferView)(l, index, va);
    }
    void STDMETHODCALLTYPE H_SetComputeRootSrv(L* l, UINT index, D3D12_GPU_VIRTUAL_ADDRESS va)
    {
        NoteComputeRootVa(l, index, va, 2);
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, D3D12_GPU_VIRTUAL_ADDRESS)>(kSetComputeRootShaderResourceView)(l, index, va);
    }
    void STDMETHODCALLTYPE H_SetComputeRootUav(L* l, UINT index, D3D12_GPU_VIRTUAL_ADDRESS va)
    {
        NoteComputeRootVa(l, index, va, 3);
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, D3D12_GPU_VIRTUAL_ADDRESS)>(kSetComputeRootUnorderedAccessView)(l, index, va);
    }
    void STDMETHODCALLTYPE H_SetComputeRoot32BitConstant(L* l, UINT index, UINT value, UINT offset)
    {
        if (!t_injecting && index < kTrackedRootParams && offset < kTrackedRootConstants) {
            auto& s = StateFor(l);
            s.computeConsts[index][offset] = value;
            s.computeConstCount[index] = (std::max)(s.computeConstCount[index], offset + 1);
        }
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, UINT, UINT)>(kSetComputeRoot32BitConstant)(l, index, value, offset);
    }
    void STDMETHODCALLTYPE H_SetComputeRoot32BitConstants(L* l, UINT index, UINT count, const void* data, UINT offset)
    {
        if (!t_injecting && index < kTrackedRootParams && data && offset + count <= kTrackedRootConstants) {
            auto& s = StateFor(l);
            std::memcpy(&s.computeConsts[index][offset], data, count * sizeof(UINT));
            s.computeConstCount[index] = (std::max)(s.computeConstCount[index], offset + count);
        }
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, UINT, const void*, UINT)>(kSetComputeRoot32BitConstants)(l, index, count, data, offset);
    }
    void STDMETHODCALLTYPE H_RSSetViewports(L* l, UINT n, const D3D12_VIEWPORT* v)
    {
        // 0.6.19: log each new viewport depth range once (up to 16): is the world drawn into 0..0.99 (see fRTDepthScale)?
        if (n > 0 && v && (v[0].MinDepth != 0.0f || v[0].MaxDepth != 1.0f)) {
            static std::atomic<int> s_ranges{ 0 };
            static std::mutex s_rangeMutex;
            static std::vector<std::pair<float, float>> s_seen;
            thread_local std::pair<float, float> t_last{ -1.0f, -1.0f };
            const std::pair<float, float> r{ v[0].MinDepth, v[0].MaxDepth };
            if (r != t_last && s_ranges.load(std::memory_order_relaxed) < 16) {
                t_last = r;
                std::lock_guard lk(s_rangeMutex);
                if (std::find(s_seen.begin(), s_seen.end(), r) == s_seen.end() && s_seen.size() < 16) {
                    s_seen.push_back(r);
                    s_ranges = static_cast<int>(s_seen.size());
                    REX::INFO("Starlight: [depth] the game set a viewport with depth range {:.6f}..{:.6f} ({:.0f}x{:.0f})",
                        r.first, r.second, v[0].Width, v[0].Height);
                }
            }
        }
        if (t_collectDsvs && n > 0 && v && t_passViewports.size() < 16) t_passViewports.push_back(v[0]);  // 0.5.163
        if (n > 0 && v) StateFor(l).viewport = v[0];
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, const D3D12_VIEWPORT*)>(kRSSetViewports)(l, n, v);
    }
    void STDMETHODCALLTYPE H_RSSetScissorRects(L* l, UINT n, const D3D12_RECT* r)
    {
        if (!t_injecting && n > 0 && r) StateFor(l).scissor = r[0];
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, const D3D12_RECT*)>(kRSSetScissorRects)(l, n, r);
    }
    void STDMETHODCALLTYPE H_ResourceBarrier(L* l, UINT n, const D3D12_RESOURCE_BARRIER* b)
    {
        if (auto* o = Obs(l); o && b) {
            for (UINT i = 0; i < n && o->barrierCount < kMaxBarriersLogged; ++i) {
                auto& rec = o->barriers[o->barrierCount];
                if (b[i].Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) {
                    rec = { b[i].Transition.pResource, b[i].Transition.StateBefore, b[i].Transition.StateAfter, false };
                    ++o->barrierCount;
                } else if (b[i].Type == D3D12_RESOURCE_BARRIER_TYPE_UAV) {
                    rec = { b[i].UAV.pResource, {}, {}, true };
                    ++o->barrierCount;
                }
            }
        }
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, const D3D12_RESOURCE_BARRIER*)>(kResourceBarrier)(l, n, b);
    }
    void STDMETHODCALLTYPE H_OMSetRenderTargets(L* l, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* rts, BOOL single,
        const D3D12_CPU_DESCRIPTOR_HANDLE* dsv)
    {
        auto& s = StateFor(l);
        s.rtvCount = n;
        s.rtv = (n > 0 && rts) ? rts[0] : D3D12_CPU_DESCRIPTOR_HANDLE{};
        s.rtvs = {};
        for (UINT i = 0; rts && i < n && i < s.rtvs.size(); ++i) {
            s.rtvs[i] = single ? D3D12_CPU_DESCRIPTOR_HANDLE{ rts[0].ptr + SIZE_T(i) * rt::RtvIncrement() } : rts[i];
        }
        s.hasDsv = dsv != nullptr;
        s.dsv = dsv ? *dsv : D3D12_CPU_DESCRIPTOR_HANDLE{};
        if (dsv) NoteDsv(*dsv);
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*)>(
            kOMSetRenderTargets)(l, n, rts, single, dsv);
    }
    void STDMETHODCALLTYPE H_BeginRenderPass(L* l, UINT n, const D3D12_RENDER_PASS_RENDER_TARGET_DESC* rts,
        const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC* ds, D3D12_RENDER_PASS_FLAGS f)
    {
        auto& s = StateFor(l);
        s.rtvCount = n;
        s.rtv = (n > 0 && rts) ? rts[0].cpuDescriptor : D3D12_CPU_DESCRIPTOR_HANDLE{};
        s.rtvs = {};
        for (UINT i = 0; rts && i < n && i < s.rtvs.size(); ++i) s.rtvs[i] = rts[i].cpuDescriptor;
        s.hasDsv = ds != nullptr;
        s.dsv = ds ? ds->cpuDescriptor : D3D12_CPU_DESCRIPTOR_HANDLE{};
        if (ds) NoteDsv(ds->cpuDescriptor);
        Orig<void(STDMETHODCALLTYPE*)(L*, UINT, const D3D12_RENDER_PASS_RENDER_TARGET_DESC*,
            const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC*, D3D12_RENDER_PASS_FLAGS)>(kBeginRenderPass)(l, n, rts, ds, f);
    }

    bool InstallCommandListHooks(ID3D12Device* device)
    {
        ID3D12CommandAllocator*    alloc = nullptr;
        ID3D12GraphicsCommandList* list = nullptr;
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)))) {
            REX::WARN("Starlight: CreateCommandAllocator failed");
            return false;
        }
        if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr, IID_PPV_ARGS(&list)))) {
            REX::WARN("Starlight: CreateCommandList failed");
            alloc->Release();
            return false;
        }
        auto** vtable = *reinterpret_cast<void***>(list);
        ID3D12GraphicsCommandList4* list4 = nullptr;
        const bool hasList4 = SUCCEEDED(list->QueryInterface(IID_PPV_ARGS(&list4))) && list4 &&
                              *reinterpret_cast<void***>(list4) == vtable;
        if (list4) list4->Release();
        REX::INFO("Starlight: command list vtable {:p} in {} (List4 on same vtable: {})",
            static_cast<void*>(vtable), ModuleNameOf(vtable[0]), hasList4);

        rt::AuditVtable("command list", vtable, 100);  // 0.50.3

        struct Hook { std::size_t index; void* fn; bool needsList4; };
        const std::array<Hook, 21> hooks{ {
            { kSetComputeRootConstantBufferView, reinterpret_cast<void*>(&H_SetComputeRootCbv), false },   // 0.4.3
            { kSetComputeRootShaderResourceView, reinterpret_cast<void*>(&H_SetComputeRootSrv), false },
            { kSetComputeRootUnorderedAccessView, reinterpret_cast<void*>(&H_SetComputeRootUav), false },
            { kSetGraphicsRootSignature, reinterpret_cast<void*>(&H_SetGraphicsRootSignature), false },
            { kSetGraphicsRootDescriptorTable, reinterpret_cast<void*>(&H_SetGraphicsRootDescriptorTable), false },
            { kSetGraphicsRootConstantBufferView, reinterpret_cast<void*>(&H_SetGraphicsRootConstantBufferView), false },
            { kClearDepthStencilView, reinterpret_cast<void*>(&H_ClearDepthStencilView), false },
            { kExecuteIndirect, reinterpret_cast<void*>(&H_ExecuteIndirect), false },
            { kDrawInstanced, reinterpret_cast<void*>(&H_DrawInstanced), false },
            { kDrawIndexedInstanced, reinterpret_cast<void*>(&H_DrawIndexedInstanced), false },
            { kDispatch, reinterpret_cast<void*>(&H_Dispatch), false },
            { kSetPipelineState, reinterpret_cast<void*>(&H_SetPipelineState), false },
            { kSetComputeRootSignature, reinterpret_cast<void*>(&H_SetComputeRootSignature), false },
            { kSetComputeRootDescriptorTable, reinterpret_cast<void*>(&H_SetComputeRootDescriptorTable), false },
            { kSetComputeRoot32BitConstant, reinterpret_cast<void*>(&H_SetComputeRoot32BitConstant), false },
            { kSetComputeRoot32BitConstants, reinterpret_cast<void*>(&H_SetComputeRoot32BitConstants), false },
            { kRSSetViewports, reinterpret_cast<void*>(&H_RSSetViewports), false },
            { kRSSetScissorRects, reinterpret_cast<void*>(&H_RSSetScissorRects), false },
            { kResourceBarrier, reinterpret_cast<void*>(&H_ResourceBarrier), false },
            { kOMSetRenderTargets, reinterpret_cast<void*>(&H_OMSetRenderTargets), false },
            { kBeginRenderPass, reinterpret_cast<void*>(&H_BeginRenderPass), true },
        } };
        bool ok = true;
        for (const auto& h : hooks) {
            if (h.needsList4 && !hasList4) continue;
            g_origListFn[h.index] = vtable[h.index];  // store first so concurrent callers can forward
            ok &= PatchPointer(&vtable[h.index], h.fn, nullptr);
        }
        list->Close();
        list->Release();
        alloc->Release();
        REX::INFO("Starlight: command list hooks {}", ok ? "installed" : "partially failed");
        return ok;
    }

    // ---------------------------------------------------------------- device report

    ID3D12Device* GetEngineDevice()
    {
        auto* renderer = RE::CreationRendererPrivate::Renderer::GetSingleton();
        return renderer ? reinterpret_cast<ID3D12Device*>(renderer->GetDevice()) : nullptr;
    }

    bool g_noDxr = false;  // 0.5.156: the GPU/driver has no DXR 1.1; every RT effect stays off

    // Logs the device; returns true when it supports DXR 1.1 (inline ray queries), which every RT pass needs.
    bool ReportDevice(ID3D12Device* device)
    {
        ID3D12Device5* device5 = nullptr;
        if (FAILED(device->QueryInterface(IID_PPV_ARGS(&device5))) || !device5) {
            REX::WARN("Starlight: ID3D12Device5 unavailable - DXR unsupported");
            return false;
        }
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 opt5{};
        bool ok = false;
        if (SUCCEEDED(device5->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &opt5, sizeof(opt5)))) {
            ok = opt5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1;
            REX::INFO("Starlight: device {:p} ({}), raytracing tier {}.{}", static_cast<void*>(device),
                ModuleNameOf(*reinterpret_cast<void**>(device)), static_cast<int>(opt5.RaytracingTier) / 10,
                static_cast<int>(opt5.RaytracingTier) % 10);
            static std::once_flag s_system;
            std::call_once(s_system, [device] { rt::report::LogSystem(device); });  // 0.6.68
        }
        device5->Release();
        if (!ok) REX::WARN("Starlight: this GPU or driver has no DXR 1.1 ray tracing; every RT effect stays off");
        return ok;
    }

    // ---------------------------------------------------------------- 0.1.8: contact-shadow mask test
    // TiledDeferredContactShadowsBlurY writes the final R8_UNORM contact shadow mask that
    // TiledDeferredLight reads (t4 space4). Its root table 4 is [SRV depth, SRV src, UAV dst, CBV],
    // so the destination UAV descriptor is table4 + 2. Right after BlurY's Execute we dispatch our
    // own checker pattern into that same descriptor, then restore the engine's compute state.

    constexpr UINT kMaskTableParam = 4;
    constexpr UINT kMaskUavOffset = 2;
    constexpr UINT kBlurThreadsPerGroup = 8;  // 0.1.18: BlurY runs 8x8 groups: 430x180 groups = 3440x1440 (output res, not the 1720x720 DLSS viewport)

    struct MaskTestPipeline
    {
        ID3D12RootSignature* rootSig = nullptr;
        ID3D12PipelineState* pso = nullptr;
        UINT                 descriptorSize = 0;
        bool                 ready = false;
    } g_maskTest;
    std::once_flag g_maskTestOnce;
    std::atomic<int> g_maskTestLogged{ 0 };

    bool CreateMaskTestPipeline(ID3D12Device* device)
    {
        D3D12_DESCRIPTOR_RANGE range{ D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 0 };
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = { 0, 0, 4 };
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = { 1, &range };
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        const D3D12_ROOT_SIGNATURE_DESC desc{ 2, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
        ID3DBlob* blob = nullptr;
        ID3DBlob* error = nullptr;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error))) {
            REX::WARN("Starlight: mask test root signature serialize failed: {}",
                error ? static_cast<const char*>(error->GetBufferPointer()) : "?");
            if (error) error->Release();
            return false;
        }
        const HRESULT hrSig = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_maskTest.rootSig));
        blob->Release();
        if (FAILED(hrSig)) {
            REX::WARN("Starlight: mask test CreateRootSignature failed ({:#x})", static_cast<unsigned>(hrSig));
            return false;
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = g_maskTest.rootSig;
        pd.CS = { g_MaskTestPatternCS, sizeof(g_MaskTestPatternCS) };
        const HRESULT hrPso = device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g_maskTest.pso));
        if (FAILED(hrPso)) {
            REX::WARN("Starlight: mask test CreateComputePipelineState failed ({:#x})", static_cast<unsigned>(hrPso));
            return false;
        }
        g_maskTest.descriptorSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        REX::INFO("Starlight: mask test pipeline created (descriptor size {})", g_maskTest.descriptorSize);
        return true;
    }

    // Records the pattern into `list` right after BlurY. Returns a reason string for the log.
    const char* InjectMaskPattern(ID3D12GraphicsCommandList* list, bool blurDispatched)
    {
        if (g_maskTestMode == 0) return "off";
        ListState& s = t_state;
        if (!list || s.list != list) return "skipped: no tracked state for this list";
        if (!blurDispatched) return "skipped: BlurY recorded no dispatch";
        if (s.computeTables[kMaskTableParam].ptr == 0) return "skipped: BlurY bound no table 4";
        std::call_once(g_maskTestOnce, [] {
            if (auto* device = GetEngineDevice()) {
                g_maskTest.ready = CreateMaskTestPipeline(device);
            }
        });
        if (!g_maskTest.ready) return "skipped: pipeline unavailable";

        const D3D12_GPU_DESCRIPTOR_HANDLE uav{ s.computeTables[kMaskTableParam].ptr + kMaskUavOffset * g_maskTest.descriptorSize };
        const UINT extentX = s.lastDispatchX * kBlurThreadsPerGroup;
        const UINT extentY = s.lastDispatchY * kBlurThreadsPerGroup;
        const UINT consts[4]{ static_cast<UINT>(g_maskTestMode), static_cast<UINT>((std::max)(g_maskTestCell, 4)), extentX, extentY };
        D3D12_RESOURCE_BARRIER uavBarrier{};
        uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;  // null resource = all UAV writes

        t_injecting = true;
        list->ResourceBarrier(1, &uavBarrier);  // wait for BlurY's writes
        list->SetComputeRootSignature(g_maskTest.rootSig);
        list->SetPipelineState(g_maskTest.pso);
        list->SetComputeRoot32BitConstants(0, 4, consts, 0);
        list->SetComputeRootDescriptorTable(1, uav);
        rt::DredMark(list, L"SFRT main maskTest #1");
        list->Dispatch((extentX + 7) / 8, (extentY + 7) / 8, 1);
        list->ResourceBarrier(1, &uavBarrier);  // make our writes visible to the next pass
        // Restore exactly what the engine had bound.
        if (s.computeRootSig) {
            list->SetComputeRootSignature(s.computeRootSig);
            for (UINT i = 0; i < kTrackedRootParams; ++i) {
                if (s.computeTables[i].ptr) list->SetComputeRootDescriptorTable(i, s.computeTables[i]);
                if (s.computeConstCount[i]) list->SetComputeRoot32BitConstants(i, s.computeConstCount[i], s.computeConsts[i].data(), 0);
            }
        }
        if (s.pso) list->SetPipelineState(s.pso);
        t_injecting = false;
        return "applied";
    }

    // ---------------------------------------------------------------- 0.1.9: scene buffer resolution
    // The global root table (compute/graphics root parameter 1, space 2) holds the scene records.
    // Offsets inside the table (from the PIX capture): t0 +2 instances (96 B), t2 +4 LOD entries (20 B),
    // t3 +5 mesh records (52 B), t5 +7 geometry pool (raw), t7 +9 transforms (48 B), t24 +26 meshlets (32 B).

    struct SceneTable { const char* name; std::uint32_t offset; std::uint32_t expectStride; };
    constexpr SceneTable kSceneTables[] = {
        { "instances", 2, 96 }, { "LOD entries", 4, 20 }, { "mesh records", 5, 52 },
        { "geometry pool", 7, 0 }, { "transforms", 9, 48 }, { "materials", 11, 288 }, { "veg materials", 13, 368 },
        { "meshlets", 26, 32 },
        { "alpha params", 28, 32 },
    };
    constexpr std::uint32_t kBindlessFirst = 32768;
    constexpr std::uint32_t kBindlessCount = 16384;
    constexpr std::uint32_t kPoolFirstSlot = 14;
    constexpr std::uint64_t kPoolWindow = 16ull * 1024 * 1024;

    const char* HeapTypeName(ID3D12Resource* r)
    {
        D3D12_HEAP_PROPERTIES props{};
        D3D12_HEAP_FLAGS flags{};
        if (FAILED(r->GetHeapProperties(&props, &flags))) return "reserved/unknown";
        switch (props.Type) {
        case D3D12_HEAP_TYPE_DEFAULT: return "DEFAULT";
        case D3D12_HEAP_TYPE_UPLOAD: return "UPLOAD";
        case D3D12_HEAP_TYPE_READBACK: return "READBACK";
        case D3D12_HEAP_TYPE_CUSTOM: return props.CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE ? "CUSTOM(no CPU)" : "CUSTOM(CPU)";
        default: return "?";
        }
    }

    bool CpuReadable(ID3D12Resource* r)
    {
        D3D12_HEAP_PROPERTIES props{};
        D3D12_HEAP_FLAGS flags{};
        if (FAILED(r->GetHeapProperties(&props, &flags))) return false;
        return props.Type == D3D12_HEAP_TYPE_UPLOAD || props.Type == D3D12_HEAP_TYPE_READBACK ||
               (props.Type == D3D12_HEAP_TYPE_CUSTOM && props.CPUPageProperty != D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE);
    }

    void ReadMeshRecords(const rt::BufferView& v)
    {
        if (!CpuReadable(v.resource)) {
            REX::INFO("Starlight: mesh records are not CPU-readable ({}); a GPU readback will be needed", HeapTypeName(v.resource));
            return;
        }
        void* base = nullptr;
        const D3D12_RANGE readRange{ 0, static_cast<SIZE_T>(v.gpuva - v.resource->GetGPUVirtualAddress() + v.sizeBytes) };
        if (FAILED(v.resource->Map(0, &readRange, &base)) || !base) {
            REX::WARN("Starlight: Map of mesh records failed");
            return;
        }
        const auto* recs = static_cast<const std::uint8_t*>(base) + (v.gpuva - v.resource->GetGPUVirtualAddress());
        const std::size_t n = static_cast<std::size_t>(v.sizeBytes / 52);
        std::vector<std::uint8_t> copy(recs, recs + n * 52);  // one bulk read from write-combined memory
        const D3D12_RANGE noWrite{ 0, 0 };
        v.resource->Unmap(0, &noWrite);

        std::size_t used = 0, inPool = 0, skinned = 0;
        std::uint64_t verts = 0, indices = 0;
        std::uint32_t maxVerts = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const auto* r = copy.data() + i * 52;
            std::uint32_t handle, icount, vcount, bones;
            std::memcpy(&handle, r + 0, 4);
            std::memcpy(&bones, r + 28, 4);
            std::memcpy(&icount, r + 32, 4);
            std::memcpy(&vcount, r + 44, 4);
            if (!icount || !vcount) continue;
            ++used;
            const std::uint32_t slot = handle & 0x3FFF;
            inPool += slot >= kPoolFirstSlot && (slot - kPoolFirstSlot) * kPoolWindow < 4278190080ull;
            skinned += bones != 0;
            verts += vcount;
            indices += icount;
            maxVerts = (std::max)(maxVerts, vcount);
        }
        REX::INFO("Starlight: mesh records: {} slots, {} in use ({} with positions in the pool, {} skinned), "
                  "{} vertices / {} triangles total, largest mesh {} vertices",
            n, used, inPool, skinned, verts, indices / 3, maxVerts);
    }

    // 0.5.159: the RT build culls the scene around the camera position in the BlurY pass's PerSceneConstants. At some
    // places (the MAST plaza, RT03) that position was sometimes about 1 km from the player, so the roof overhead was culled
    // and sunlight flooded in for seconds at a time. The reflection pass's camera (the main view) is read on the CPU each
    // frame; when the build's camera is more than 30 m away from it (or unreadable), the build gets that camera instead,
    // through a small buffer of our own (the build's shaders only read row 0, the camera position).
    std::mutex                       g_camLock;
    float                            g_viewCam[3]{};
    std::uint64_t                    g_viewCamFrame = ~0ull;
    Microsoft::WRL::ComPtr<ID3D12Resource> g_camBuf;
    std::uint8_t*                    g_camMapped = nullptr;
    std::atomic<std::uint64_t>       g_camReplaced{ 0 };

    bool ReadCameraRow(D3D12_GPU_VIRTUAL_ADDRESS va, float (&out)[3])
    {
        if (!va) return false;
        std::uint64_t off = 0;
        ID3D12Resource* r = rt::FindUploadBuffer(va, off);
        if (!r || off + 16 > r->GetDesc().Width) return false;
        void* base = nullptr;
        const D3D12_RANGE readRange{ static_cast<SIZE_T>(off), static_cast<SIZE_T>(off + 16) };
        if (FAILED(r->Map(0, &readRange, &base)) || !base) return false;
        std::memcpy(out, static_cast<const std::uint8_t*>(base) + off, 12);
        const D3D12_RANGE noWrite{ 0, 0 };
        r->Unmap(0, &noWrite);
        return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
    }

    void NoteViewCamera(D3D12_GPU_VIRTUAL_ADDRESS va, std::uint64_t frame)
    {
        float c[3];
        if (!ReadCameraRow(va, c)) return;
        if (rt::soak::Enabled()) {  // 0.5.205: + the view direction (row 16) for the soak monitor
            float f[3], r[3], u[3];  // 0.5.208: + rows 13 and 14 (screen x and y), to line frames up for camera turns
            if (ReadCameraRow(va + 16 * 16, f) && ReadCameraRow(va + 13 * 16, r) && ReadCameraRow(va + 14 * 16, u))
                rt::soak::NoteCamera(frame, c, r, u, f);
        }
        std::lock_guard lock(g_camLock);
        std::memcpy(g_viewCam, c, sizeof(c));
        g_viewCamFrame = frame;
    }

    // Returns the PerScene address the RT build should use this frame.
    D3D12_GPU_VIRTUAL_ADDRESS BuildCamera(D3D12_GPU_VIRTUAL_ADDRESS sceneVa, std::uint64_t frame)
    {
        float view[3];
        {
            std::lock_guard lock(g_camLock);
            if (g_viewCamFrame == ~0ull || g_viewCamFrame + 3 < frame) return sceneVa;  // no recent main-view camera
            std::memcpy(view, g_viewCam, sizeof(view));
        }
        float build[3];
        const bool readable = ReadCameraRow(sceneVa, build);
        const float dx = build[0] - view[0], dy = build[1] - view[1], dz = build[2] - view[2];
        const float dist = readable ? std::sqrt(dx * dx + dy * dy + dz * dz) : -1.0f;
        if (readable && dist <= 30.0f) return sceneVa;
        if (!g_camBuf) {
            ID3D12Device* device = GetEngineDevice();
            if (!device) return sceneVa;
            D3D12_HEAP_PROPERTIES heap{ D3D12_HEAP_TYPE_UPLOAD };
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            d.Width = 16 * 256;  // 16 frames of one 256 B constant buffer each
            d.Height = d.DepthOrArraySize = d.MipLevels = 1;
            d.SampleDesc.Count = 1;
            d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            void* mapped = nullptr;
            if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                    IID_PPV_ARGS(&g_camBuf))) ||
                FAILED(g_camBuf->Map(0, nullptr, &mapped))) {
                g_camBuf.Reset();
                return sceneVa;
            }
            g_camBuf->SetName(L"Starlight build camera");
            g_camMapped = static_cast<std::uint8_t*>(mapped);
        }
        const std::uint64_t slot = frame % 16;
        const float row[4] = { view[0], view[1], view[2], 1.0f };
        std::memcpy(g_camMapped + slot * 256, row, sizeof(row));
        const auto n = g_camReplaced.fetch_add(1);
        if (n < 5 || n % 600 == 0) {
            REX::INFO("Starlight: [camera] RT build camera {} the player's view{} (main view ({:.1f}, {:.1f}, {:.1f}); "
                      "{} replacement(s) so far): using the main view's camera",
                readable ? std::format("{:.0f} m away from", dist) : std::string("unreadable, so it can't be checked against"),
                readable ? std::format(" (at ({:.1f}, {:.1f}, {:.1f}))", build[0], build[1], build[2]) : std::string(),
                view[0], view[1], view[2], n + 1);
        }
        return g_camBuf->GetGPUVirtualAddress() + slot * 256;
    }

    // 0.2.53: the global scene table (instances at +2, 96 B records). The RT build reads it from the contact-shadow blur
    // pass's compute root table 1, but at some locations that slot holds something else (an address in no tracked
    // heap), and nothing was built. Every valid sighting is remembered; a pass whose table 1 isn't valid uses it.
    std::atomic<std::uint64_t> g_sceneTable{ 0 };
    bool SceneTableValid(D3D12_GPU_DESCRIPTOR_HANDLE t)
    {
        if (!t.ptr || rt::HeapIndexOf(t) == UINT32_MAX) return false;
        rt::BufferView rec{};
        return rt::LookupGpuTable(t, 2, rec) && rec.stride == 96;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE SceneTableFor(D3D12_GPU_DESCRIPTOR_HANDLE bound, const char* where)
    {
        if (SceneTableValid(bound)) {
            g_sceneTable = bound.ptr;
            return bound;
        }
        // 0.2.54: newest recently bound table 1 that holds the scene table right now (same frame), else the last valid one.
        const std::uint32_t pos = g_table1Pos.load();
        for (std::uint32_t k = 1; k <= kTable1Ring && k <= pos; ++k) {
            const D3D12_GPU_DESCRIPTOR_HANDLE c{ g_table1Ring[(pos - k) % kTable1Ring].load(std::memory_order_relaxed) };
            if (c.ptr && c.ptr != bound.ptr && SceneTableValid(c)) {
                g_sceneTable = c.ptr;
                static std::atomic<std::uint64_t> used{ 0 };
                if (used.fetch_add(1) % 3600 == 0) {
                    REX::INFO("Starlight: {}: using the scene table recently bound by another pass (heap index {})", where, rt::HeapIndexOf(c));
                }
                return c;
            }
        }
        D3D12_GPU_DESCRIPTOR_HANDLE cached{ g_sceneTable.load() };
        if (cached.ptr && !SceneTableValid(cached)) cached.ptr = 0;  // 0.48.12 (audit S5): the heap slot may hold something else now
        static std::atomic<std::uint64_t> fallbacks{ 0 };
        const auto n = fallbacks.fetch_add(1);
        if (n < 3 || n % 3600 == 0) {
            REX::INFO("Starlight: {}: root table 1 ({:#x}, heap index {}) is not the scene table; using the last valid one (heap index {}){}",
                where, bound.ptr, rt::HeapIndexOf(bound), cached.ptr ? rt::HeapIndexOf(cached) : UINT32_MAX, cached.ptr ? "" : ": none seen yet");
            if (n == 0) rt::LogHeaps(bound.ptr);
        }
        return cached;
    }

    void ResolveScene(D3D12_GPU_DESCRIPTOR_HANDLE table1)
    {
        rt::LogDeviceHookStats();
        if (!rt::DeviceHooksReady()) {
            REX::WARN("Starlight: scene resolution skipped: device hooks not installed");
            return;
        }
        const std::uint32_t tableIndex = rt::HeapIndexOf(table1);
        REX::INFO("Starlight: global scene table at heap index {}", tableIndex);
        rt::BufferView pool{}, meshes{};
        for (const auto& t : kSceneTables) {
            rt::BufferView v{};
            if (!rt::LookupGpuTable(table1, t.offset, v) || !v.resource) {
                REX::WARN("Starlight:   {:14s} (+{}): no buffer view tracked", t.name, t.offset);
                continue;
            }
            REX::INFO("Starlight:   {:14s} (+{}): resource {:p} gpuva {:#x} size {} stride {}{} heap {}{}", t.name, t.offset,
                static_cast<void*>(v.resource), v.gpuva, v.sizeBytes, v.stride, v.raw ? " raw" : "", HeapTypeName(v.resource),
                (t.expectStride && v.stride != t.expectStride) ? " (UNEXPECTED STRIDE)" : "");
            if (t.offset == 7) pool = v;
            if (t.offset == 5) meshes = v;
        }
        const std::uint32_t bindless = rt::CountBufferViews(table1, kBindlessFirst, kBindlessCount);
        REX::INFO("Starlight: bindless geometry slots: {} of {} have buffer views", bindless, kBindlessCount);
        rt::BufferView slot14{};
        if (rt::LookupHeapIndex(table1, kBindlessFirst + kPoolFirstSlot, slot14) && pool.resource) {
            REX::INFO("Starlight: slot 14 -> resource {:p} gpuva {:#x} size {} ({} the pool, pool gpuva {:#x})",
                static_cast<void*>(slot14.resource), slot14.gpuva, slot14.sizeBytes,
                slot14.resource == pool.resource ? "matches" : "does NOT match", pool.gpuva);
        }
        if (meshes.resource) {
            ReadMeshRecords(meshes);
        }
    }

    std::atomic<int> g_blurYCount{ 0 };
    std::atomic<std::uint64_t> g_frameCounter{ 0 };       // incremented at DeferredComposite

    // 0.43.0: what a benchmark needs from the game: HUD gone and weapon holstered. Both run on the game's main thread,
    // SEH-guarded (raw pointers only).
    bool HudMessageGuarded(const RE::BSFixedString* name, RE::UI_MESSAGE_TYPE type)
    {
        __try {
            auto* queue = RE::UIMessageQueue::GetSingleton();
            if (!queue) return false;
            queue->AddMessage(*name, type);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    bool HolsterGuarded(RE::PlayerCharacter* player)
    {
        __try {
            player->DrawWeaponMagicHands(false);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    // 0.6.120: settings benchmark (Alt+Numpad 4 with Starlight.dev, or iBenchmarkKey). 0.43.0: only the settings a
    // player has, each with a full-size picture. 0.43.1: about 4 minutes (owner: 80 s was too little, under 5). The
    // pictures are named like the settings page's (tools/make_previews.py), so this also replaced the preview shot run.
    // Always from Ultra, everything on, Maximum reflections; the player's settings come back afterwards. Results go to
    // "Starlight Logs\Bench <date time>\".
    namespace bench {
        struct Step {
            const char* shot;
            const char* label;
            int  off = -1;    // a MenuEffect switched off
            int  level = 4;   // quality level
            int  amount = kBenchReflLevel;  // 0.46.1: reflection level index 0..4 (baseline = level 3, the default)
            bool allOff = false;
            bool noRefraction = false;  // 0.44.2: Glass Refraction off
            bool brief = false;         // 0.46.0: short step (picture + quick fps): nothing is rebuilt, only the look changes
            bool devOnly = false;       // 0.47.0: a performance test, development copy only
            bool farEveryFrame = false; // 0.48.2: far character copies updated every frame (as before 0.48.0)
            unsigned old = 0;           // 0.50.0: rt::kOld* paths run as before their change
            bool halfRate = false;      // 0.70.0: reflections traced once per 2x2 pixels
            bool fastScene = false;     // 0.71.0: the TLAS built with PREFER_FAST_BUILD
            int  card = 0;              // 0.73.0: 1 = run on NVIDIA only, 2 = on other cards only
            int  test = 0;              // 0.73.0: a BenchTest change on top of the level
        };
        constexpr Step Nv(Step s) { s.card = 1; return s; }
        constexpr Step Amd(Step s, int test = 0) { s.card = 2; s.test = test; return s; }
        constexpr Step Dev(Step s) { s.devOnly = true; return s; }  // 0.81.0
        constexpr Step Any(Step s, int test) { s.test = test; return s; }  // 0.75.0: a BenchTest change on every card
        // 0.74.0: RT Lamps at Low with Bounce Lighting off, one kind of ray removed at a time. Last in the list: a card
        // that cannot take the lamp pass loses only these rows.
        constexpr Step Lamp(const char* shot, const char* label, int test)
        {
            Step s{ shot, label };
            s.off = kMeGi;
            s.level = 1;
            return Amd(s, test);
        }
        // 0.73.0: where the AMD time goes, so those parts can be made cheaper. Each takes Low's value for one thing.
        void BenchTest(int test, rt::BlasSettings& blas, rt::SunShadowSettings& sun, rt::ReflectionSettings& refl)
        {
            switch (test) {
            case 1: refl.hitShadows = false; break;
            case 2: refl.localLights = false; break;
            case 3: refl.maxDistance = 1000.0f; break;
            case 4: sun.rays = 2; break;
            case 5: blas.skinSlots = 32; blas.skinRadius = 10.0f; break;
            case 6: blas.tlasMinAngle = 0.004f; blas.tlasCullDistance = 1000; break;
            case 12: refl.hitLampShadowRays = 0; break;  // 0.75.0 (P75): lamp light in reflections, no shadow rays for it
            case 13: refl.lampGrid = true; break;  // 0.76.0 (P75); 0.76.1: off by default, so the step switches it on
            case 14: refl.lampShapeCull = false; break;  // 0.77.0
            case 18: blas.alphaTest = false; break;  // 0.79.0 (P8): leaves and fences solid = the most micromaps could save
            case 22: refl.giHitsUnlit = true; break;    // 0.82.0 (P76): what lighting the bounce hits costs
            case 23: refl.giLampShadowRays = 0; break;
            case 26: refl.giBounceCache = false; break;  // 0.83.1 (P76): the cache is on; this step is without it
            case 27: refl.rrMirrorRay = false; break;    // 0.88.0 (P80): what the guides' extra mirror ray costs
            case 28: break;                              // the same as "everything on", between two runs of 27
            case 29: refl.rtCharacterSoftness = 0.0f; break;  // 0.91.0: what soft character shadows cost
            case 30: refl.rtSkinSoftness = 0.0f; break;       // 0.91.0: what the skin blur path costs
            case 31: break;                                   // both on, between the "off" runs
            case 32: refl.lampShadowsSampled = 1; break;  // 0.92.0 (P42): what the Ultra lamp pass is made of
            case 33: refl.lampCut = 1; break;
            case 34: refl.lampCut = 2; break;
            case 35: refl.lampCut = 4; break;
            case 36: break;
            case 37: refl.rtHairLighting = false; break;  // 0.96.0 (P83): what hair lighting costs
            case 38: break;
            case 39: refl.rtCharacterShadowSide = refl.rtCharacterCloseShadows = false; break;  // 0.100.0 (P87): what darker shadows on people cost
            case 40: break;                                                                      // both on, between the "off" runs
            case 41: refl.rtHairShadows = false; break;  // 0.103.0 (P90): what hair shadows on skin cost
            case 42: break;
            case 24: refl.giBounces = 2; break;
            case 25: refl.giBounces = 3; break;
            case 20: blas.refitEvery = 0; break;   // 0.83.3 (P72): refit is on; this step is without it
            case 21: blas.refitEvery = 32; break;
            case 19: refl.lampShadowsSampled = 4; break;  // 0.84.1 (P42): the old Ultra count, to compare with 2
            case 15: refl.lampCut = 4; break;  // 0.78.0: what the Ultra lamp pass is made of (shadows / screen light / lamps)
            case 16: refl.screenLights = false; break;
            case 17: refl.lampCut = 4; refl.screenLights = false; break;
            case 8: refl.lampCut = 1; break;  // 0.74.0: 7 is the lamps on with nothing removed
            case 9: refl.lampCut = 2; break;
            case 10: refl.rtLampSampling = false; break;
            case 11: refl.lampCut = 4; break;
            }
        }
        bool g_amdList = false;  // 0.73.0: this run uses the list for cards that are not NVIDIA
        // 0.80.1 (owner): the development copy runs only what the current test needs, between the first and last "everything
        // on" steps. kRound = the BenchTest numbers under test. A real benchmark, when the owner asks: std::array<int, 0>{}.
        // 0.87.6 (owner): on NVIDIA, players and testers no longer run the test rows. Other cards still run theirs.
        constexpr std::array<int, 2> kRound{ 41, 42 };  // 0.103.0: hair shadows on skin
        bool ShortRun() { return g_devCopy && !kRound.empty(); }
        // 0.87.2 (owner): the development copy leaves out the test rows too, so a run is just what the chart shows: ray
        // tracing on and off, every menu setting, every level. Not marked as a short list: docs/BENCHMARKS.md takes it.
        constexpr bool kChartRun = false;  // 0.103.0: a test round (kRound)
        // 0.101.0 (P89): no Insane step when the first row (Ultra) ran under this. A player's GPU was reset in that step (RTX 5070 Ti,
        // 4K DLAA, 8.8 fps at Ultra): bounce light at every pixel can take longer than Windows lets a frame run.
        constexpr double kInsaneMinFps = 15.0;
        bool g_skipInsane = false;
        bool Runs(const Step& s)
        {
            if (g_skipInsane && s.level == 5)
                return false;
            if (g_devCopy && kChartRun && s.test != 0)
                return false;
            // 0.87.6: NVIDIA runs are the menu settings and levels; test rows only on a developer's full run (kChartRun off)
            if (!g_amdList && (s.test != 0 || s.halfRate) && !(g_devCopy && !kChartRun))
                return false;
            if (ShortRun()) {
                const std::string_view shot = s.shot;
                if (shot != "Ray tracing on" && shot != "Ray tracing on (end)" && std::ranges::find(kRound, s.test) == kRound.end())
                    return false;
            }
            return (!s.devOnly || g_devCopy) && (s.card == 0 || (s.card == 2) == g_amdList);
        }
        constexpr Step kSteps[] = {
            { "Ray tracing on", "everything on (Ultra, Default reflections)" },
            // 0.103.0 (P90): what hair shadows on skin cost, each step twice.
            Dev(Any({ "Hair shadows off", "no hair shadows on skin" }, 41)),
            Dev(Any({ "Hair shadows on", "soft hair and clothing shadows on skin" }, 42)),
            Dev(Any({ "Hair shadows off 2", "off, second time" }, 41)),
            Dev(Any({ "Hair shadows on 2", "on, second time" }, 42)),
            // 0.100.0 (P87): what darker shadows on people cost, each step twice.
            Dev(Any({ "Dark shadows off", "people: no darker shadow side, no close shadows" }, 39)),
            Dev(Any({ "Dark shadows on", "people: darker shadow side and close shadows" }, 40)),
            Dev(Any({ "Dark shadows off 2", "off, second time" }, 39)),
            Dev(Any({ "Dark shadows on 2", "on, second time" }, 40)),
            // 0.96.0 (P83): what the game's hair lighting costs, each step twice.
            Dev(Any({ "Hair lighting off", "hair lit like any surface" }, 37)),
            Dev(Any({ "Hair lighting on", "the game's hair lighting" }, 38)),
            Dev(Any({ "Hair lighting off 2", "off, second time" }, 37)),
            Dev(Any({ "Hair lighting on 2", "on, second time" }, 38)),
            { "Ray tracing off", "ray tracing off", -1, 4, 1, true },
            { "Reflections off", "Reflections off", kMeRefl },
            Amd({ "Fast scene build", "fast scene build", -1, 4, kBenchReflLevel, false, false, false, false, false, 0, false, true }),  // 0.71.0
            { "Reflections half rate", "Reflections 1 ray per 2x2 pixels", -1, 4, kBenchReflLevel, false, false, false, false, false, 0, true },  // 0.70.0
                        Amd({ "Reflections no hit shadows", "reflections without sun shadows in them" }, 1),
            Any({ "Lamp shape cull off", "lamp beam test off (as before 0.77.0)" }, 14),
            Any({ "Alpha test off", "alpha test off (leaves and fences solid)" }, 18),  // 0.79.0
            Dev(Any({ "No refit", "characters rebuilt every update (iRefitCharacters=0)" }, 20)),  // 0.83.3
            Dev(Any({ "Refit 32", "characters refitted, rebuilt every 32" }, 21)),
            // 0.82.0 (P76): NVIDIA only, as the benchmark leaves Bounce Lighting off on other cards
            Dev(Nv(Any({ "Bounce no cache", "bounce light: without the bounce cache (bBounceCache=0)" }, 26))),
            Dev(Nv(Any({ "Bounce hits unlit", "bounce light: hits not lit (most a cache could save)" }, 22))),
            Dev(Nv(Any({ "Bounce no lamp shadows", "bounce light: hits without lamp shadow rays" }, 23))),
            Dev(Nv(Any({ "Bounce 2", "bounce light: 2 bounces (Ultra has 1)" }, 24))),
            Dev(Nv(Any({ "Bounce 3", "bounce light: 3 bounces" }, 25))),
            Nv({ "Lamp four exact rays", "lamp shadows: 4 exact rays (Ultra has 2)", -1, 4, kBenchReflLevel, false, false, false, false, false, 0, false, false, 0, 19 }),
            Nv({ "Lamp pass no shadows", "lamp pass: no shadow rays", -1, 4, kBenchReflLevel, false, false, false, false, false, 0, false, false, 0, 15 }),
            Nv({ "Lamp pass no screens", "lamp pass: no screen and sign light", -1, 4, kBenchReflLevel, false, false, false, false, false, 0, false, false, 0, 16 }),
            Nv({ "Lamp pass lamps only", "lamp pass: lamps only (neither of those)", -1, 4, kBenchReflLevel, false, false, false, false, false, 0, false, false, 0, 17 }),
            Amd({ "Lamp grid on", "lamp grid on (off by default)" }, 13),
            Amd({ "Reflections no lamps", "reflections without lamp light in them" }, 2),
            Amd({ "Reflections short rays", "reflections reach 1000 (as Low)" }, 3),
            Nv({ "Bounce lighting off", "Bounce Lighting off", kMeGi }),
            Nv({ "RT lamps off", "RT Lamps off", kMeLamps }),
            { "Sun shadows off", "Sun Shadows off", kMeSun },
            { "Glass reflections off", "Glass Reflections off", kMeGlass },
            Amd({ "Sun shadows 2 rays", "sun shadows with 2 rays (as Low)" }, 4),
            Amd({ "Fewer characters", "32 characters within 10 (as Low)" }, 5),
            Amd({ "Fewer small objects", "fewer small and far objects (as Low)" }, 6),
            { "Water reflections off", "Water Reflections off", kMeWater },
            Nv({ "Glass refraction off", "Glass Refraction off", -1, 4, 1, false, true }),  // 0.44.2
            Nv({ "Ray Reconstruction off", "Ray Reconstruction off", kMeRr }),
            Nv({ "RT ambient occlusion off", "RT Ambient Occlusion off", kMeAo }),  // 0.62.0
            { "Quality Low", "quality Low", -1, 1 },
            Amd({ "Quality Low fast scene build", "quality Low, fast scene build", -1, 1, kBenchReflLevel, false, false, false, false, false, 0, false, true }),
            { "Quality Low half rate", "quality Low, reflections 1 ray per 2x2", -1, 1, kBenchReflLevel, false, false, false, false, false, 0, true },
            { "Quality Medium", "quality Medium", -1, 2 },
            { "Quality High", "quality High", -1, 3 },
            Nv({ "Quality Insane", "quality Insane", -1, 5 }),
            { "Ray tracing on (end)", "everything on again (compare with step 1)" },  // how much the scene itself changed
            Lamp("Lamps test all", "lamps at Low: nothing removed", 7),
            Lamp("Lamps test soft", "lamps at Low: no second soft-edge ray", 8),
            Lamp("Lamps test grate", "lamps at Low: no grate and fence ray", 9),
            Lamp("Lamps test sampled", "lamps at Low: no extra sampled lamp", 10),
            Lamp("Lamps test rays", "lamps at Low: no shadow rays at all", 11),
        };
        // The first picture also stands for these: the same settings, so no second wait.
        constexpr int kCount = static_cast<int>(std::size(kSteps));
        // The first wait covers the holster animation and the HUD leaving.
        constexpr std::uint64_t kFirstMs = 8000, kSettleMs = 5000, kInsaneMs = 10000, kMeasureMs = 10000;
        constexpr std::uint64_t kBriefSettleMs = 2500, kBriefMeasureMs = 3000;  // 0.46.0: the level steps
        constexpr std::uint64_t kNudgeEveryMs = 5000;
        // 0.46.9 (a reddit comment: the before and after shots were not at the same angle): the "ray tracing off" picture is taken
        // this long after the switch, right after the "on" picture, instead of at the end of its 15 s step. Same view, same people.
        constexpr std::uint64_t kEarlyShotMs = 1500;
        bool          g_earlyShot = false;           // the early picture of this step is done
        std::uint64_t g_onShotAt = 0;                // when the "on" picture was taken
        // 0.43.4: the first step also waits until the game has run calmly: no frame over 60 ms and no scene loading for 4 s
        // (a run started a minute after a load measured 8% low: the bounce light was still building up). At most 45 s.
        constexpr std::uint64_t kCalmMs = 4000, kCalmMaxMs = 30000;  // 0.44.7: 30 s at most (was 45), so a run stays under 5 minutes
        constexpr double kCalmFrameMs = 60.0;
        std::uint64_t g_calmSince = 0;
        constexpr const char* kHud[] = { "HUDMenu", "HUDMessagesMenu" };
        using Clock = std::chrono::steady_clock;

        int           g_step = -1;  // -1 = not running
        int           g_refl = 4, g_shadow = 4;
        std::uint64_t g_since = 0, g_measureFrom = 0, g_measureFrame = 0;
        Clock::time_point g_lastTick;
        double        g_worstMs = 0.0;
        float         g_gloss = 0.2f, g_strength = 3.0f;
        int           g_refrWas = 1;  // 0.44.2: the player's glass refraction mode, back after the benchmark
        bool          g_rrWas = false, g_probeWas = false, g_sharpWas = false, g_skipWas = false;
        bool          g_effects[kMeCount]{};
        std::vector<std::string> g_rows;
        std::vector<double>      g_frameMs;  // 0.49.0 (P44): every frame time of the step being measured
        // 0.49.10: the graphics card's state over the step being measured, sampled twice a second
        struct CardStats { double core = 0, mem = 0, watts = 0, load = 0; unsigned lowCore = 0, temp = 0, n = 0; };
        CardStats     g_card;
        std::uint64_t g_cardAt = 0;
        std::filesystem::path    g_dir;
        std::FILE*    g_csv = nullptr;
        int           g_pictures = 0, g_width = 0, g_height = 0;
        std::atomic<unsigned> g_hudHidden{ 0 };  // which of kHud were open and got hidden
        std::mutex  g_placeLock;
        std::string g_placeName;  // 0.43.3: the start of every picture's file name

        // "<place> - <setting>.jpg". The game's names are UTF-8.
        std::filesystem::path PictureFile(const char* setting)
        {
            std::string name;
            {
                std::lock_guard lock(g_placeLock);
                name = g_placeName.empty() ? std::string("Unknown place") : g_placeName;
            }
            for (char& c : name)
                if (static_cast<unsigned char>(c) < 32 || std::strchr("\\/:*?\"<>|", c)) c = '_';
            name += std::string(" - ") + setting + ".jpg";
            return g_dir / std::filesystem::path(std::u8string(name.begin(), name.end()));
        }

        void PrepareScene()
        {
            const auto* tasks = SFSE::GetTaskInterface();
            if (!tasks) {
                REX::WARN("Starlight: [bench] no task interface: the HUD and weapon are left as they are");
                return;
            }
            tasks->AddTask([] {
                if (auto* player = RE::PlayerCharacter::GetSingleton())
                    REX::INFO("Starlight: [bench] weapon holster {}", HolsterGuarded(player) ? "asked" : "FAILED");
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    const char *loc = nullptr, *cell = nullptr, *world = nullptr;
                    bool interior = false;
                    if (PlaceGuarded(player, &loc, &cell, &world, &interior)) {
                        std::lock_guard lock(g_placeLock);
                        g_placeName = loc && *loc ? loc : cell && *cell ? cell : world && *world ? world : "";
                        REX::INFO("Starlight: [bench] place for the picture names: \"{}\"", g_placeName);
                    }
                }
            });
        }

        void HideHud()
        {
            const auto* tasks = SFSE::GetTaskInterface();
            if (!tasks) return;
            tasks->AddTask([] {
                const auto* ui = RE::UI::GetSingleton();
                unsigned hidden = 0;
                for (unsigned i = 0; ui && i < std::size(kHud); ++i) {
                    const RE::BSFixedString name(kHud[i]);
                    bool open = false;
                    if (MenuOpenGuarded(ui, &name, open) && open && HudMessageGuarded(&name, RE::UI_MESSAGE_TYPE::kHide))
                        hidden |= 1u << i;
                }
                if (!hidden) return;
                g_hudHidden |= hidden;
                REX::INFO("Starlight: [bench] HUD hide asked (bits {})", hidden);
            });
        }

        void RestoreHud()
        {
            const auto* tasks = SFSE::GetTaskInterface();
            if (!tasks) return;
            tasks->AddTask([] {
                const unsigned hidden = g_hudHidden.exchange(0);
                for (unsigned i = 0; i < std::size(kHud); ++i) {
                    if (!(hidden & (1u << i))) continue;
                    const RE::BSFixedString name(kHud[i]);
                    HudMessageGuarded(&name, RE::UI_MESSAGE_TYPE::kShow);
                }
            });
        }

        void LogHudState()  // proof in the log that the hide took
        {
            const auto* tasks = SFSE::GetTaskInterface();
            if (!tasks) return;
            tasks->AddTask([] {
                const auto* ui = RE::UI::GetSingleton();
                const RE::BSFixedString name(kHud[0]);
                bool open = false;
                if (ui && MenuOpenGuarded(ui, &name, open))
                    REX::INFO("Starlight: [bench] HUD menu {} at the first picture", open ? "STILL OPEN" : "closed");
            });
        }

        // The game's idle camera (it circles the player after a while without input) would spoil a run, so it is switched
        // off while the benchmark runs: [Camera] bDisableAutoVanityMode, in memory only.
        RE::Setting* g_vanity = nullptr;
        bool         g_vanityWas = false;

        void HoldIdleCamera(bool hold)
        {
            constexpr std::string_view kName = "bDisableAutoVanityMode:Camera";
            if (hold) {
                g_vanity = nullptr;
                if (auto* ini = RE::INISettingCollection::GetSingleton()) g_vanity = ini->GetSetting(kName);
                if (!g_vanity)
                    if (auto* prefs = RE::INIPrefSettingCollection::GetSingleton()) g_vanity = prefs->GetSetting(kName);
                if (!g_vanity) {
                    REX::WARN("Starlight: [bench] the idle camera setting was not found: it may start during the run");
                    return;
                }
                g_vanityWas = g_vanity->GetBool();
                g_vanity->SetBool(true);
                REX::INFO("Starlight: [bench] idle camera held off (was {})", g_vanityWas ? "already off" : "on");
            } else if (g_vanity) {
                g_vanity->SetBool(g_vanityWas);
                g_vanity = nullptr;
            }
        }

        // 0.43.3: pictures only compare from one spot and one view, so moving or looking around cancels the run. The
        // reference is taken at the first measurement (after the holster); the mouse nudges stay far below the limit.
        float g_refPos[3]{}, g_refFwd[3]{};
        bool  g_haveRef = false;
        float g_maxTurn = 0.0f;  // degrees, for the log
        constexpr float kMoveLimit = 0.3f, kTurnLimit = 3.0f;

        // 0.6.143: the setting alone did not stop the idle camera, so the run also looks "not idle": the mouse moves a
        // few counts right and, a moment later, back. Net zero, at the start of every step (not measured or pictured),
        // and only while the game itself has the focus.
        constexpr long kNudge = 6;
        bool g_nudged = false;
        long g_nudgeDir = 1;  // 0.43.7: flips each cycle so a one-sided error in the back-move cancels instead of adding up
        std::uint64_t g_nudgeAt = 0;

        void Nudge(long dx)
        {
            DWORD pid = 0;
            const HWND front = GetForegroundWindow();
            if (front) GetWindowThreadProcessId(front, &pid);
            if (pid != GetCurrentProcessId()) return;
            INPUT in{};
            in.type = INPUT_MOUSE;
            in.mi.dx = dx;
            in.mi.dwFlags = MOUSEEVENTF_MOVE;
            SendInput(1, &in, sizeof(in));
        }

        void NudgeBack()
        {
            if (!g_nudged) return;
            Nudge(-kNudge * g_nudgeDir);
            g_nudged = false;
            g_nudgeDir = -g_nudgeDir;
        }

        // The log into the run's folder, so that folder is all a tester has to send. The Windows user name is taken out of
        // file paths.
        void CopyLog()
        {
            const auto logs = SFSE::log::log_directory();
            if (!logs) return;
            std::ifstream in(*logs / L"Starlight.log", std::ios::binary);
            if (!in) return;
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            text = rt::report::NoUser(std::move(text));
            std::ofstream out(g_dir / L"Starlight.log", std::ios::binary);
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
        }

        // 0.6.143: what a results.csv from someone else's PC needs to be read: written next to it as info.txt.
        void WriteInfo(const std::string& place, const std::string& where)
        {
            std::FILE* f = _wfopen((g_dir / L"info.txt").c_str(), L"w");
            if (!f) return;
            const auto line = [f](const std::string& text) { std::fprintf(f, "%s\n", text.c_str()); };
            SYSTEMTIME st{};
            GetLocalTime(&st);
            line(std::format("Starlight {}", SFSE::GetPluginVersion().string()));
            line(std::format("date: {:04}-{:02}-{:02} {:02}:{:02}", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute));
            for (const auto& s : rt::report::SystemLines(GetEngineDevice())) line(s);
            const rt::DlssInfo d = rt::GetDlssInfo();
            static constexpr const char* kMode[7] = { "off", "Performance", "Balanced", "Quality", "Ultra Performance", "Ultra Quality", "DLAA" };
            if (d.mode > 0 && d.mode < 7 && rt::DlssRunning())
                line(std::format("DLSS: {}, render {}x{}, output {}x{}", kMode[d.mode], d.inWidth, d.inHeight, d.outWidth, d.outHeight));
            else
                line("DLSS: not running (FSR, XeSS or no upscaler)");
            const int fg = rt::FrameGenMode();
            line(std::format("Frame Generation: {}", fg == 1 ? "on" : fg == 2 ? "auto" : fg == 0 ? "off" : "not set by the game"));
            line(std::format("Ray Reconstruction: {}", rt::RayReconstructionRunning() ? "running" : "not running"));
            line(std::format("place: {} {}", place.empty() ? "(unknown)" : place, where));
            std::fclose(f);
        }

        void UndoAllOff()
        {
            g_hideGlassProbe = g_probeWas;
            g_sharpGlass = g_sharpWas;
            g_skipThickGlassLayer = g_skipWas;
        }

        // 0.72.0: what the banner says, and the results kept for the panel shown after the run
        struct Result { std::string label; double fps, rtMs; };
        std::vector<Result> g_results;
        bool          g_resultsShown = false;
        std::uint64_t g_noticeAt = 0, g_noticeFrame = 0;
        double        g_noticeFps = 0.0;

        // 0.77.1: pictures only where they are compared: the first and last rows, and rows whose change should look identical
        // (lamp beam test, lamp grid, fast scene build).
        bool Pictured(int i)
        {
            const Step& s = kSteps[i];
            return i == 0 || s.test == 13 || s.test == 14 || s.test == 19 || s.test == 20 || s.test == 21 || s.test == 26 || (s.fastScene && s.level == 4) ||
                std::string_view(s.shot) == "Ray tracing on (end)";
        }

        std::uint64_t StepMs(int i, bool measureOnly)
        {
            const Step& s = kSteps[i];
            const std::uint64_t measure = s.brief ? kBriefMeasureMs : kMeasureMs;
            if (measureOnly) return measure;
            return measure + (i == 0 ? kFirstMs : s.level == 5 ? kInsaneMs : s.brief ? kBriefSettleMs : kSettleMs);
        }

        void UpdateNotice(std::uint64_t now)
        {
            int total = 0;
            for (int i = 0; i < kCount; ++i) total += Runs(kSteps[i]) ? 1 : 0;
            std::uint64_t left = 0;
            const std::uint64_t whole = StepMs(g_step, g_measureFrom != 0), gone = now - (g_measureFrom ? g_measureFrom : g_since);
            left = whole > gone ? whole - gone : 0;
            for (int i = g_step + 1; i < kCount; ++i)
                if (Runs(kSteps[i])) left += StepMs(i, false);
            const unsigned seconds = static_cast<unsigned>((left + 999) / 1000);
            const std::string_view label = kSteps[g_step].label;
            const std::string second = std::format("Testing {} of {}: {}    {}    {}:{:02} left", g_rows.size() + 1, total, label,
                g_noticeFps > 0.0 ? std::format("{:.0f} fps", g_noticeFps) : std::string("- fps"), seconds / 60, seconds % 60);
            rt::bench::Notice(L"Starlight benchmark running: don't touch the mouse, keyboard or controller\n" +
                                  std::wstring(second.begin(), second.end()), g_benchPictures);  // the labels are ASCII
        }

        void ShowResults()
        {
            const std::string key = g_benchKey >= VK_F1 && g_benchKey <= VK_F24 ? std::format("F{}", g_benchKey - VK_F1 + 1) : std::string("the benchmark key");
            const std::string close = std::format(">>> To close this: press Alt+{} <<<", key);
            std::string text = std::format("Starlight benchmark finished\n{}\n\n{:<44} {:>6} {:>7} {:>6}\n", close, "test", "fps", "change", "RT ms");
            const double first = g_results.empty() ? 0.0 : g_results.front().fps;
            for (std::size_t i = 0; i < g_results.size(); ++i) {
                const Result& r = g_results[i];
                text += std::format("{:<44.44} {:>6.1f} {:>7} {:>6.2f}\n", r.label, r.fps,
                    i ? std::format("{:+.1f}", r.fps - first) : std::string(), r.rtMs);
            }
            if (g_skipInsane) text += "\nInsane was left out: too heavy here (Ultra ran under 15 fps)\n";  // 0.101.0
            text += "\nchange = against the first row. Saved in SFSE\\Logs\\Starlight Logs\n" + close;
            rt::bench::Results(std::wstring(text.begin(), text.end()));
            g_resultsShown = true;
        }

        void Finish()
        {
            NudgeBack();
            if (kSteps[g_step].allOff) UndoAllOff();
            g_step = -1;
            rt::SetFarCharacterSkip(true);  // 0.48.2
            rt::SetTestOld(0);              // 0.50.0
            g_quietMessages = false;
            rt::bench::Notice({}, false);  // 0.68.0
            g_benchHalfRate = false;      // 0.70.0: before the quality is put back
            rt::SetBenchFastTlas(false);  // 0.71.0
            g_benchTweak = nullptr;       // 0.73.0
            for (int e = 0; e < kMeCount; ++e) g_menuEffectOn[e] = g_effects[e];
            for (int e = 0; e < kMeCount; ++e)
                if (e != kMeGlass || g_refl != 1) SetMenuEffect(e, true);
            rt::SetRrPaused(g_rrWas);
            rt::SetGlassRefraction(g_refrWas);  // 0.44.2
            ApplyQuality(g_refl, g_shadow, "benchmark done");  // switches the menu's Off effects off again
            rt::SetReflectionLook(g_gloss, g_strength);
            if (g_csv) std::fclose(g_csv);
            g_csv = nullptr;
            HoldIdleCamera(false);
            rt::overlay::HoldHidden(false);
            RestoreHud();
        }

        // 0.62.11: the benchmark leaves Bounce Lighting and RT Lamps off on a card that is not NVIDIA: it forced them on at
        // Ultra and an RX 7700 XT's GPU hung within half a second, twice, taking the PC with it (0.53.7).
        static bool TooHeavyForCard(int e) { return (e == kMeGi || e == kMeLamps) && rt::report::NotNvidia(); }

        void Begin(int step)
        {
            if (g_step >= 0 && kSteps[g_step].allOff) UndoAllOff();
            const Step& s = kSteps[step];
            g_step = step;
            // Back to everything on at this step's level, then the one thing it changes.
            g_benchHalfRate = s.halfRate;  // 0.70.0: read by ApplyQuality
            rt::SetBenchFastTlas(s.fastScene);  // 0.71.0
            if (const int t = s.test)  // 0.73.0: read by ApplyQuality
                g_benchTweak = [t](rt::BlasSettings& b, rt::SunShadowSettings& sh, rt::ReflectionSettings& r) { BenchTest(t, b, sh, r); };
            else
                g_benchTweak = nullptr;
            ApplyQuality(s.level, s.level, "benchmark");
            for (int e = 0; e < kMeCount; ++e)
                if (e != kMeGlass || s.level != 1) SetMenuEffect(e, !TooHeavyForCard(e));
            float gloss = 0.0f, strength = 0.0f;
            ReflLevelLook(s.amount, gloss, strength);  // 0.45.0: 10 levels
            rt::SetReflectionLook(gloss, strength);
            rt::SetGlassRefraction(s.noRefraction ? 0 : (g_refractionIni > 0 ? g_refractionIni : 1));  // 0.44.2: on, except in its own step
            if (s.off >= 0) SetMenuEffect(s.off, false);
            if (s.test >= 7 && s.test <= 11) {  // 0.74.0: the lamp tests switch RT Lamps on, which TooHeavyForCard leaves off
                SetMenuEffect(kMeLamps, true);
                REX::INFO("Starlight: [bench] lamp test: {}", s.label);
            }
            rt::SetFarCharacterSkip(!s.farEveryFrame);  // 0.48.2
            rt::SetTestOld(s.old);                      // 0.50.0
            if (s.allOff) {
                g_probeWas = g_hideGlassProbe.load();
                g_sharpWas = g_sharpGlass.load();
                g_skipWas = g_skipThickGlassLayer.load();
                ApplyBaselineOff("benchmark");
            }
            g_since = GetTickCount64();
            g_measureFrom = 0;
            g_earlyShot = false;
            UpdateNotice(g_since);  // 0.68.0 banner; 0.72.0: what is tested, fps, time left
            if (step == 0) { g_calmSince = g_since; g_lastTick = Clock::now(); }
            HideHud();
            NudgeBack();
            Nudge(kNudge * g_nudgeDir);
            g_nudged = true;
            g_nudgeAt = g_since;
        }

        void Toggle()
        {
            if (g_step >= 0) {
                Finish();
                Announce("Benchmark", "cancelled, settings restored", true);
                return;
            }
            if (g_resultsShown) {  // 0.72.0: the key closes the results
                g_resultsShown = false;
                rt::bench::Results({});
                return;
            }
            if (g_appliedRefl < 0 || g_appliedShadow < 0 || g_masterOff.load() || g_baselineOff.load()) {
                Announce("Benchmark", "needs a quality level (not custom) and RT on", true);
                return;
            }
            g_refl = g_appliedRefl;
            g_shadow = g_appliedShadow;
            g_gloss = rt::AdjustReflectionGloss(0.0f);
            g_strength = rt::AdjustReflectionStrength(0.0f);
            g_rrWas = rt::RrPaused();
            g_refrWas = rt::GlassRefractionMode();  // 0.44.2
            // 0.73.0: a development copy can rehearse the other list by holding Shift as well
            g_amdList = rt::report::NotNvidia() || (g_devCopy && (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
            REX::INFO("Starlight: [bench] test list for {}", g_amdList ? "cards that are not NVIDIA" : "NVIDIA");
            g_rows.clear();
            g_results.clear();  // 0.72.0
            g_skipInsane = false;  // 0.101.0
            g_noticeAt = 0;
            g_noticeFps = 0.0;
            g_pictures = g_width = g_height = 0;
            const std::string place = rt::soak::Enabled() ? rt::soak::GetSummary().place : std::string();
            float cam[3]{};
            const bool haveCam = rt::soak::CameraPosition(cam);
            g_haveRef = false;
            g_maxTurn = 0.0f;
            {
                std::lock_guard lock(g_placeLock);
                g_placeName.clear();
            }
            rt::ClearGiBouncesKey();  // the quality steps must not be overruled by the test keys
            rt::ClearScreenLightsKey();
            const std::string where = haveCam ? std::format("({:.0f} {:.0f} {:.0f})", cam[0], cam[1], cam[2]) : std::string("(position unknown)");
            if (const auto logs = SFSE::log::log_directory()) {
                SYSTEMTIME st{};
                GetLocalTime(&st);
                g_dir = *logs / L"Starlight Logs" / std::format(L"Bench {:04}-{:02}-{:02} {:02}.{:02}.{:02}", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
                std::error_code ec;
                std::filesystem::create_directories(g_dir, ec);
                g_csv = _wfopen((g_dir / L"results.csv").c_str(), L"w");
                if (g_csv)
                    std::fprintf(g_csv, "step,setting,picture,fps,frame ms,worst frame ms,RT ms,bounce ms,reflections ms,lamps ms,sun ms,glass ms,scene ms,"
                                        "video memory MB,place,position,p50 ms,p95 ms,p99 ms,frames,"
                                        "core MHz,lowest core MHz,memory MHz,watts,GPU temp C,GPU load %%,AO ms,skinning ms,character BLAS ms,instance list ms,TLAS build ms,RR guides ms\n");
            }
            REX::INFO("Starlight: [bench] start: quality was {} / {} at \"{}\" {}, {} steps, results in {}", g_refl, g_shadow, place, where,
                kCount, rt::report::NoUser(g_dir.string()));
            WriteInfo(place, where);
            if (ShortRun())  // 0.80.1: tools/bench_table.py leaves these runs out of docs/BENCHMARKS.md
                if (std::FILE* f = _wfopen((g_dir / L"info.txt").c_str(), L"a")) {
                    std::fprintf(f, "test round only (short list)\n");
                    std::fclose(f);
                }
            // The one message, before the HUD goes; nothing is shown again until the run ends.
            std::uint64_t runMs = 30000;  // 0.80.1: from the steps that run
            for (int i = 0; i < kCount; ++i) runMs += Runs(kSteps[i]) ? StepMs(i, false) : 0;
            Announce("Benchmark", std::format("about {} minutes: hands off", (runMs + 30000) / 60000), true);
            for (int e = 0; e < kMeCount; ++e) {
                g_effects[e] = g_menuEffectOn[e].load();
                g_menuEffectOn[e] = !TooHeavyForCard(e);
            }
            if (rt::report::NotNvidia())
                REX::INFO("Starlight: [bench] not an NVIDIA card: Bounce Lighting and RT Lamps stay off for the whole run");
            HoldIdleCamera(true);
            rt::overlay::HoldHidden(true);
            g_quietMessages = true;
            PrepareScene();
            Begin(0);
        }

        void Report(std::uint64_t now, std::uint64_t frame)
        {
            const Step& s = kSteps[g_step];
            double ms[rt::soak::kGpuChannels];
            rt::soak::BenchRead(ms);
            double total = 0.0;
            for (double v : ms) total += v;
            const double seconds = static_cast<double>(now - g_measureFrom) / 1000.0;
            const double frameMs = seconds * 1000.0 / static_cast<double>(frame - g_measureFrame);
            const double bounce = ms[rt::soak::kGpuGi], refl = ms[rt::soak::kGpuReflections], lamps = ms[rt::soak::kGpuLamps];
            const double sun = ms[rt::soak::kGpuSun] + ms[rt::soak::kGpuSoft], glass = ms[rt::soak::kGpuGlass];
            const double scene = ms[rt::soak::kGpuBlas] + ms[rt::soak::kGpuTlas];
            std::uint64_t used = 0, budget = 0;
            rt::VramInfo(GetEngineDevice(), used, budget);
            const std::uint64_t mb = used >> 20;
            std::string label = s.label;
            if (rt::report::NotNvidia() && label.starts_with("everything on"))  // 0.73.0: TooHeavyForCard leaves two off
                label = g_step == 0 ? "all on but Bounce Lighting and RT Lamps" : "all on but Bounce and Lamps, again";
            // 0.49.0 (P44): stutter, which the average hides: the frame time 50, 95 and 99 % of frames stay under
            std::vector<double> sorted = g_frameMs;
            std::sort(sorted.begin(), sorted.end());
            const auto percentile = [&](int pc) { return sorted.empty() ? 0.0 : sorted[(sorted.size() - 1) * pc / 100]; };
            const double p50 = percentile(50), p95 = percentile(95), p99 = percentile(99);
            double part[rt::soak::kSceneParts];  // 0.69.0
            rt::soak::BenchReadScene(part);
            g_rows.push_back(std::format("{:<44} fps {:5.1f} frame {:6.2f} worst {:6.1f} | RT {:6.2f} = bounce {:5.2f} refl {:5.2f} lamps {:5.2f} sun {:5.2f} glass {:5.2f} scene {:5.2f} | VRAM {} MB | p50 {:.2f} p95 {:.2f} p99 {:.2f} over {} frames",
                label, 1000.0 / frameMs, frameMs, g_worstMs, total, bounce, refl, lamps, sun, glass, scene, mb, p50, p95, p99, sorted.size()));
            REX::INFO("Starlight: [bench] {}", g_rows.back());
            g_results.push_back({ label, 1000.0 / frameMs, total });  // 0.72.0
            REX::INFO("Starlight: [bench]   RR guide images {:.3f} ms", ms[rt::soak::kGpuGuides]);  // 0.88.0 (P80)
            REX::INFO("Starlight: [bench]   scene parts: skinning {:.2f}, character BLAS {:.2f}, instance list {:.2f}, TLAS build {:.2f} ms",
                part[0], part[1], part[2], part[3]);
            const double samples = g_card.n ? static_cast<double>(g_card.n) : 1.0;  // zeros: not an NVIDIA card
            REX::INFO("Starlight: [bench]   card: core {:.0f} MHz (lowest {}), memory {:.0f} MHz, {:.0f} W, {} C, load {:.0f}%",
                g_card.core / samples, g_card.lowCore, g_card.mem / samples, g_card.watts / samples, g_card.temp, g_card.load / samples);
            if (g_csv) {
                const std::string place = rt::soak::Enabled() ? rt::soak::GetSummary().place : std::string();
                float cam[3]{};
                rt::soak::CameraPosition(cam);
                const std::string line = std::format("{},\"{}\",{},{:.2f},{:.2f},{:.1f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{},\"{}\",{:.0f} {:.0f} {:.0f},{:.2f},{:.2f},{:.2f},{},{:.0f},{},{:.0f},{:.1f},{},{:.0f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{:.3f}\n",
                    g_rows.size(), label, s.shot, 1000.0 / frameMs, frameMs, g_worstMs, total, bounce, refl, lamps, sun, glass, scene,
                    mb, place, cam[0], cam[1], cam[2], p50, p95, p99, sorted.size(),
                    g_card.core / samples, g_card.lowCore, g_card.mem / samples, g_card.watts / samples, g_card.temp, g_card.load / samples, ms[rt::soak::kGpuAo], part[0], part[1], part[2], part[3], ms[rt::soak::kGpuGuides]);
                std::fputs(line.c_str(), g_csv);
                std::fflush(g_csv);
            }
            // The picture is taken after the numbers, so its cost is in no measurement.
            if (g_step == 0) LogHudState();
            if (!g_benchPictures || !Pictured(g_step)) {}  // 0.44.8: players get the numbers only; 0.77.1: few rows
            else if (s.allOff && g_earlyShot) {}  // 0.46.9: taken early, see Tick
            else if (rt::bench::SaveWindowPicture(PictureFile(s.shot), g_width, g_height)) {
                ++g_pictures;
                if (g_step == 0) g_onShotAt = GetTickCount64();
            }
            else REX::WARN("Starlight: [bench] no picture for {} (is the game in front?)", s.shot);
        }

        void Tick(std::uint64_t frame)
        {
            if (g_step < 0) return;
            if (const std::uint64_t at = GetTickCount64(); at - g_noticeAt >= 500) {  // 0.72.0
                g_noticeFps = g_noticeAt && frame > g_noticeFrame ? (frame - g_noticeFrame) * 1000.0 / static_cast<double>(at - g_noticeAt) : 0.0;
                g_noticeAt = at;
                g_noticeFrame = frame;
                UpdateNotice(at);
            }
            if (g_nudged && GetTickCount64() - g_nudgeAt > 300) NudgeBack();
            // Also during long steps, but never in the last second: the picture is taken then.
            if (!g_nudged && GetTickCount64() - g_nudgeAt > kNudgeEveryMs &&
                (g_measureFrom == 0 || GetTickCount64() - g_measureFrom + 1000 < (kSteps[g_step].brief ? kBriefMeasureMs : kMeasureMs))) {
                Nudge(kNudge * g_nudgeDir);
                g_nudged = true;
                g_nudgeAt = GetTickCount64();
            }
            if (rt::SceneLoading()) { Toggle(); return; }
            float pos[3]{}, fwd[3]{};
            if (g_haveRef && rt::soak::CameraView(pos, fwd)) {
                const float moved = std::hypot(pos[0] - g_refPos[0], pos[1] - g_refPos[1], pos[2] - g_refPos[2]);
                const float dot = fwd[0] * g_refFwd[0] + fwd[1] * g_refFwd[1] + fwd[2] * g_refFwd[2];
                const float turn = std::acos(std::clamp(dot, -1.0f, 1.0f)) * 57.2958f;
                g_maxTurn = (std::max)(g_maxTurn, turn);
                if (moved > kMoveLimit || turn > kTurnLimit) {
                    REX::INFO("Starlight: [bench] cancelled: the view moved {:.2f} and turned {:.1f} degrees", moved, turn);
                    Finish();
                    Announce("Benchmark", "cancelled because you moved, settings restored", true);
                    return;
                }
            }
            const std::uint64_t now = GetTickCount64();
            const auto tick = Clock::now();
            if (g_benchPictures && Pictured(g_step) && kSteps[g_step].allOff && !g_earlyShot && g_measureFrom == 0 && now - g_since >= kEarlyShotMs) {
                g_earlyShot = true;  // 0.46.9: the "off" picture right after the "on" one
                if (rt::bench::SaveWindowPicture(PictureFile(kSteps[g_step].shot), g_width, g_height)) {
                    ++g_pictures;
                    REX::INFO("Starlight: [bench] before/after pair: the off picture was taken {:.1f} s after the on picture", static_cast<double>(now - g_onShotAt) / 1000.0);
                } else {
                    g_earlyShot = false;
                }
            }
            if (g_measureFrom == 0) {
                const std::uint64_t settle = g_step == 0 ? kFirstMs : kSteps[g_step].level == 5 ? kInsaneMs : kSteps[g_step].brief ? kBriefSettleMs : kSettleMs;
                if (now - g_since < settle) {
                    if (g_step == 0) g_lastTick = tick;
                    return;
                }
                if (g_step == 0) {
                    const double dt = std::chrono::duration<double, std::milli>(tick - g_lastTick).count();
                    g_lastTick = tick;
                    if (dt > kCalmFrameMs || rt::SceneSettling()) g_calmSince = now;
                    const bool timedOut = now - g_since > kCalmMaxMs;
                    if (now - g_calmSince < kCalmMs && !timedOut) return;
                    if (timedOut) REX::WARN("Starlight: [bench] the game never ran calmly for {} s: measuring anyway (the first numbers may be low)", kCalmMaxMs / 1000);
                    else REX::INFO("Starlight: [bench] the game ran calmly after {:.1f} s: measuring", static_cast<double>(now - g_since) / 1000.0);
                }
                if (!g_haveRef) g_haveRef = rt::soak::CameraView(g_refPos, g_refFwd);
                g_measureFrom = now;
                g_measureFrame = frame;
                g_lastTick = tick;
                g_worstMs = 0.0;
                g_frameMs.clear();
                g_card = {};
                g_cardAt = 0;
                rt::soak::BenchReset();
                HideHud();
                return;
            }
            g_frameMs.push_back(std::chrono::duration<double, std::milli>(tick - g_lastTick).count());
            g_worstMs = (std::max)(g_worstMs, g_frameMs.back());
            g_lastTick = tick;
            if (now - g_cardAt >= 500) {  // 0.49.10
                g_cardAt = now;
                if (rt::gpustats::Sample c; rt::gpustats::Read(c)) {
                    g_card.core += c.coreMHz;
                    g_card.mem += c.memMHz;
                    g_card.watts += c.watts;
                    g_card.load += c.loadPct;
                    g_card.lowCore = g_card.n ? (std::min)(g_card.lowCore, c.coreMHz) : c.coreMHz;
                    g_card.temp = (std::max)(g_card.temp, c.tempC);
                    ++g_card.n;
                }
            }
            if (now - g_measureFrom < (kSteps[g_step].brief ? kBriefMeasureMs : kMeasureMs) || frame == g_measureFrame) return;
            std::uint64_t refits = 0, fulls = 0;  // 0.81.0: shows the refit path ran
            rt::RefitCounts(refits, fulls);
            REX::INFO("Starlight: [bench] {}: {} alpha-tested instances in the ray scene; character structures since start: {} refits, {} full builds",
                kSteps[g_step].label, rt::AlphaTestedInstances(), refits, fulls);  // 0.79.0
            if (refits) REX::INFO("Starlight: [bench] {}: {}", kSteps[g_step].label, rt::RefitReasons());  // 0.81.1
            Report(now, frame);
            if (g_step == 0 && !g_results.empty() && g_results.front().fps < kInsaneMinFps) {  // 0.101.0 (P89)
                g_skipInsane = true;
                const std::string why = std::format("Insane left out: Ultra ran at {:.1f} fps (under {:.0f})", g_results.front().fps, kInsaneMinFps);
                REX::INFO("Starlight: [bench] {}", why);
                if (std::FILE* f = _wfopen((g_dir / L"info.txt").c_str(), L"a")) {
                    std::fprintf(f, "%s\n", why.c_str());
                    std::fclose(f);
                }
            }
            int next = g_step + 1;
            while (next < kCount && !Runs(kSteps[next])) ++next;  // 0.47.0, 0.73.0
            if (next < kCount) { Begin(next); return; }
            Finish();
            // Long since written (the first picture is over a minute old by now).
            REX::INFO("Starlight: [bench] ---- results (ms of graphics card time per frame) ----");
            for (const auto& row : g_rows) {
                REX::INFO("Starlight: [bench] {}", row);
                rt::soak::Event("BENCH", row);
            }
            REX::INFO("Starlight: [bench] {} pictures ({}x{}) and results.csv in {}", g_pictures, g_width, g_height, rt::report::NoUser(g_dir.string()));
            if (std::FILE* f = _wfopen((g_dir / L"info.txt").c_str(), L"a")) {  // 0.6.143
                if (g_haveRef) std::fprintf(f, "finished; the view stayed still (largest turn %.1f degrees)\n", g_maxTurn);
                else std::fprintf(f, "finished; the camera was not watched (soak monitor off)\n");
                std::fclose(f);
            }
            Announce("Benchmark", "finished. Results are in the newest Bench folder in SFSE\\Logs\\Starlight Logs", true);
            CopyLog();  // last, so the finish lines are in it
            ShowResults();  // 0.72.0
        }
    }
    // 0.33.0: the automatic slowdown test (soak monitor on). The 22.58.26 soak had stretches of 100-550 ms of ray time
    // in simple scenes, 3-42 s long. When one starts, this leaves things out of the RT scene one step at a time and times
    // each step: first whole groups, then halves of the object list until the objects that cost the time are found.
    // Every step and verdict is a SLOWTEST line in the soak log; the suspect objects are SUSPECT lines.
    namespace slowtest {
        constexpr int kDiscard = 6, kMeasure = 3;  // frames: timings arrive a few frames late
        struct Step { const char* name; std::uint32_t from, to, kinds, leaveOut; };
        constexpr Step kGroups[] = {
            { "everything in", 0, 0, 0, 0 },
            { "big objects near you left out", 0, 0, 1, 0 },  // 0.34.3: second: it was the culprit in tests 3 and 5 (22.00 and 22.02)
            { "empty scene", 0, ~0u, 0, 0 },
            { "characters left out", 0, 0, 0, 1 },
            { "alpha-tested objects left out", 0, 0, 2, 0 },
            { "kinds the main rays skip left out", 0, 0, 4, 0 },
            { "screens left out", 0, 0, 0, 4 },
        };
        constexpr int kGroupCount = static_cast<int>(std::size(kGroups));
        enum Phase { kIdle, kGroup, kLower, kUpper, kCheck, kList };

        Phase         g_phase = kIdle;
        int           g_group = 0, g_frames = 0, g_halvings = 0, g_runs = 0;
        double        g_control = 0, g_typical = 0, g_groupMs[kGroupCount]{};
        std::uint32_t g_lo = 0, g_hi = 0, g_leftOutWas = 0;
        std::uint64_t g_slowSince = 0, g_endedAt = 0, g_startedAt = 0;
        std::string   g_step;
        bool          g_forced = false;  // 0.34.0: started with F6
        // 0.34.1: what an interrupted test keeps. A step that is still slow proves the slowdown was still on, so everything
        // measured before it can be trusted.
        double        g_first = 0;                          // the first control's time
        int           g_provenGroups = 0;                   // groups measured before the last proof
        std::uint32_t g_goodLo = 0, g_goodHi = 0;           // the narrowest record range proven while slow
        bool          g_listed = false;
        bool          g_bigOnly = false;  // 0.34.3: the search only leaves out big objects near the camera

        double RecentTotal()
        {
            double t = 0;
            for (std::uint32_t c = 0; c < rt::soak::kGpuChannels; ++c) t += rt::soak::GpuMsRecent(static_cast<rt::soak::GpuChannel>(c));
            return t;
        }

        void Begin(const std::string& name, std::uint32_t from, std::uint32_t to, std::uint32_t kinds, std::uint32_t leaveOut)
        {
            g_step = name;
            rt::SetSceneTest(from, to, kinds);
            rt::SetSceneLeaveOut(g_leftOutWas | leaveOut);
            g_frames = 0;
        }

        void Keep()
        {
            if (g_group > 1 && g_first >= (std::max)(40.0, g_typical * 1.8)) {
                std::string line;
                for (int g = 1; g < g_group; ++g) {
                    const bool fast = g_groupMs[g] < g_first * 0.45;
                    line += std::format("{}{}: {:.0f} ms ({})", line.empty() ? "" : "; ", kGroups[g].name, g_groupMs[g],
                        !fast ? "did not help" : g < g_provenGroups ? "restored the speed" : "fast, but the slowdown may have ended by then");
                }
                rt::soak::Event("SLOWTEST", std::format("test {} kept (slow at {:.0f} ms): {}", g_runs, g_first, line));
            }
            if (g_hi > g_lo)
                rt::soak::Event("SLOWTEST", std::format("test {} kept: cost proven in records {} to {}; last range tried {} to {}",
                    g_runs, g_goodLo, g_goodHi - 1, g_lo, g_hi - 1));
        }

        void End(const std::string& verdict)
        {
            Keep();
            rt::SetSceneTest(0, 0, 0);
            rt::SetSceneLeaveOut(g_leftOutWas);
            g_phase = kIdle;
            g_slowSince = 0;
            g_endedAt = GetTickCount64();
            rt::soak::Event("SLOWTEST", std::format("end of test {} after {:.0f} s: {}", g_runs, (g_endedAt - g_startedAt) / 1000.0, verdict));
            REX::INFO("Starlight: [slowtest] test {}: {}", g_runs, verdict);
            Announce("Slowdown test", "done, result in the log", true);
        }

        void Halve()
        {
            if (g_hi - g_lo <= 4 || g_halvings >= 22) {
                rt::SetSceneTest(g_lo, g_hi, g_bigOnly ? 48u : 16u);  // list them, leave them in
                rt::RequestSuspectList(false, std::format("test {}: the records that cost the time, {} to {}", g_runs, g_lo, g_hi - 1));
                g_phase = kCheck;
                g_step = "listing the culprits";
                g_frames = 0;
                return;
            }
            std::uint32_t bigCount = 0, bigLo = 0, bigHi = 0;
            rt::SceneBigObjects(bigCount, bigLo, bigHi);
            if (!g_listed && (g_hi - g_lo <= 192 || (g_bigOnly && bigCount <= 150))) {  // 0.34.1: list them now, while it is still slow
                g_listed = true;
                rt::SetSceneTest(g_lo, g_hi, g_bigOnly ? 48u : 16u);
                rt::RequestSuspectList(false, std::format("test {}: the narrowed range while still slow, records {} to {}", g_runs, g_lo, g_hi - 1));
                g_phase = kList;
                g_frames = 0;
                return;
            }
            const std::uint32_t mid = g_lo + (g_hi - g_lo) / 2;
            ++g_halvings;
            g_phase = kLower;
            Begin(std::format("records {} to {} left out{}", g_lo, mid - 1, g_bigOnly ? " (big objects only)" : ""), g_lo, mid, g_bigOnly ? 32u : 0u, 0);
        }

        void Start(double recent, bool forced)
        {
            ++g_runs;
            g_forced = forced;
            g_startedAt = GetTickCount64();
            g_leftOutWas = rt::SceneLeaveOut();
            g_halvings = 0;
            g_group = 0;
            g_first = 0;
            g_provenGroups = 0;
            g_lo = g_hi = g_goodLo = g_goodHi = 0;
            g_listed = false;
            g_bigOnly = false;
            g_phase = kGroup;
            rt::soak::Event("SLOWTEST", std::format("start of test {} ({}): ray tracing at {:.0f} ms on the graphics card (usually {:.0f} ms), {} records",
                g_runs, forced ? "F6" : "automatic", recent, g_typical, rt::SceneRecordCount()));
            rt::RequestSuspectList(true, std::format("test {}: big objects near the camera as the test starts", g_runs));
            Announce("Slowdown test", "started. Stay where you are if you can (a minute or two); the picture will flash. Shift+F6 stops it", true);
            Begin(kGroups[0].name, 0, 0, 0, 0);
        }

        bool IsSlow(double ms) { return ms >= (std::max)(40.0, g_typical * 1.8); }

        void Tick()
        {
            // 0.48.10 (audit S8): developers only. The automatic start was armed for every player with the soak monitor on.
            if (!rt::soak::Enabled() || !g_devCopy) return;
            const std::uint64_t now = GetTickCount64();
            const bool blocked = rt::SceneLoading() || rt::SceneSettling() || bench::g_step >= 0;
            const double recent = RecentTotal();
            // 0.34.0: F6 starts the test. 0.35.2: a small thread watches the key every 10 ms, because in a 0.5 s-per-frame lag
            // the per-frame check missed most taps (owner: "I have to hit F6 a lot"). It remembers the tap and whether Shift was down.
            static std::atomic<int> s_tap{ 0 };  // 0 none, 1 F6, 2 Shift+F6
            static const bool s_thread = [] {
                std::thread([] {
                    bool was = false;
                    for (;;) {
                        const bool down = g_devCopy && (KeyState(VK_F6) & 0x8000) != 0;  // 0.46.7: developers only
                        if (down && !was) s_tap = (KeyState(VK_SHIFT) & 0x8000) != 0 ? 2 : 1;
                        was = down;
                        Sleep(10);
                    }
                }).detach();
                return true;
            }();
            (void)s_thread;
            const int tap = s_tap.exchange(0);
            const bool pressed = tap != 0;
            if (pressed) {
                if (g_phase != kIdle) {  // 0.34.4: plain F6 no longer stops a running test (it cancelled two of the five in the 21.35.05 run)
                    if (tap == 2) End("stopped with Shift+F6");
                    else Announce("Slowdown test", "already running. Shift+F6 stops it", true);
                } else if (blocked) Announce("Slowdown test", "not now: loading or another test is running", true);
                else Start(recent, true);
                return;
            }
            if (g_phase == kIdle) {
                if (blocked || recent <= 3.0) { g_slowSince = 0; return; }
                const bool slow = recent > (std::max)(55.0, g_typical * 2.5);
                if (!slow) {
                    g_typical = g_typical <= 0.0 ? recent : g_typical * 0.995 + (std::min)(recent, 80.0) * 0.005;
                    g_slowSince = 0;
                    return;
                }
                if (!g_slowSince) g_slowSince = now;
                if (now - g_slowSince < 2000 || (g_endedAt && now - g_endedAt < 45000) || g_runs >= 40) return;
                Start(recent, false);
                return;
            }
            if (blocked) { End("stopped: loading or another test"); return; }
            if (g_phase == kList) {
                if (++g_frames >= kDiscard) Halve();
                return;
            }
            if (++g_frames == kDiscard) rt::soak::BenchReset();
            if (g_frames < kDiscard + kMeasure) return;
            double ch[rt::soak::kGpuChannels]{};
            rt::soak::BenchRead(ch);
            double ms = 0;
            for (double v : ch) ms += v;
            std::uint32_t bigCount = 0, bigLo = 0, bigHi = 0;
            rt::SceneBigObjects(bigCount, bigLo, bigHi);
            rt::soak::Event("SLOWTEST", std::format("test {}: {}: {:.1f} ms; {} records in the RT scene, {} big objects within 60 m (records {} to {}) (sun {:.1f}, reflections {:.1f}, GI {:.1f}, lamps {:.1f}, glass {:.1f}, guides {:.1f}, TLAS {:.1f})",
                g_runs, g_step, ms, rt::SceneActiveCount(), bigCount, bigLo, bigHi, ch[rt::soak::kGpuSun], ch[rt::soak::kGpuReflections], ch[rt::soak::kGpuGi], ch[rt::soak::kGpuLamps],
                ch[rt::soak::kGpuGlass], ch[rt::soak::kGpuGuides], ch[rt::soak::kGpuTlas]));
            if (ms - ch[rt::soak::kGpuTlas] - ch[rt::soak::kGpuBlas] < 0.05) { End("stopped: ray tracing was switched off"); return; }
            const bool restored = ms < g_control * 0.45;
            switch (g_phase) {
            case kGroup:
                g_groupMs[g_group] = ms;
                if (g_group > 0 && ms >= g_first * 0.6) g_provenGroups = g_group + 1;
                if (g_group == 0) {
                    g_control = g_first = ms;
                    if (!g_forced && !IsSlow(ms)) { End("it ended by itself before the test began"); return; }
                }
                if (g_group == 1 && restored && IsSlow(g_first)) {  // 0.34.3: found it: search inside this group at once
                    ++g_group;
                    g_phase = kCheck;
                    Begin("everything in again", 0, 0, 0, 0);
                    return;
                }
                if (++g_group < kGroupCount) {
                    Begin(kGroups[g_group].name, kGroups[g_group].from, kGroups[g_group].to, kGroups[g_group].kinds, kGroups[g_group].leaveOut);
                    return;
                }
                g_phase = kCheck;
                Begin("everything in again", 0, 0, 0, 0);
                return;
            case kCheck:
                if (g_step == "listing the culprits") {
                    rt::SetSceneTest(0, 0, 0);
                    End(std::format("narrowed to records {} to {} in {} halvings (SUSPECT lines)", g_lo, g_hi - 1, g_halvings));
                    return;
                }
                if (ms < g_control * 0.6) { End(std::format("it ended by itself during the test (control {:.0f} ms, then {:.0f} ms): see the 'kept' lines", g_control, ms)); return; }
                g_goodLo = g_lo;
                g_goodHi = g_hi;
                g_provenGroups = g_group;
                if (g_halvings == 0) {  // after the groups
                    g_control = ms;
                    if (!IsSlow(ms)) { End(std::format("the speed is normal ({:.0f} ms): the step times above show what each group costs; nothing to narrow down", ms)); return; }
                    std::string good;
                    for (int g = 1; g < g_group; ++g)
                        if (g_groupMs[g] < g_control * 0.45) good += std::format("{}{} ({:.0f} ms)", good.empty() ? "" : ", ", kGroups[g].name, g_groupMs[g]);
                    rt::soak::Event("SLOWTEST", std::format("test {}: steps that restored the speed: {}", g_runs, good.empty() ? "none" : good));
                    if (g_group > 2 && !(g_groupMs[2] < g_control * 0.45)) { End("an empty scene did NOT restore the speed: the time is not spent in the scene's geometry"); return; }
                    g_bigOnly = g_groupMs[1] < g_control * 0.45;
                    std::uint32_t bc = 0, bl = 0, bh = 0;
                    rt::SceneBigObjects(bc, bl, bh);
                    if (g_bigOnly && bc > 0 && bh >= bl) {
                        g_lo = g_goodLo = bl;
                        g_hi = g_goodHi = bh + 1;
                        rt::soak::Event("SLOWTEST", std::format("test {}: the big objects near you carry the cost: {} of them, records {} to {}; searching among them", g_runs, bc, bl, bh));
                    } else {
                        g_bigOnly = false;
                        g_lo = g_goodLo = 0;
                        g_hi = g_goodHi = rt::SceneRecordCount();
                    }
                } else {
                    g_control = ms;
                }
                Halve();
                return;
            case kLower:
            case kUpper: {
                const std::uint32_t mid = g_lo + (g_hi - g_lo) / 2;
                if (ms >= g_control * 0.6) { g_goodLo = g_lo; g_goodHi = g_hi; }
                if (restored) {
                    if (g_phase == kLower) g_hi = mid;
                    else g_lo = mid;
                } else if (g_phase == kLower) {
                    g_phase = kUpper;
                    Begin(std::format("records {} to {} left out{}", mid, g_hi - 1, g_bigOnly ? " (big objects only)" : ""), mid, g_hi, g_bigOnly ? 32u : 0u, 0);
                    return;
                } else {
                    rt::soak::Event("SLOWTEST", std::format("test {}: neither half alone restores the speed: the cost is spread over records {} to {}", g_runs, g_lo, g_hi - 1));
                    g_halvings = 100;  // list what is there
                }
                if (g_halvings < 100 && g_halvings % 4 == 0) {  // make sure it is still slow
                    g_phase = kCheck;
                    Begin("everything in (check)", 0, 0, 0, 0);
                    return;
                }
                Halve();
                return;
            }
            default:
                return;
            }
        }
    }

    std::uint64_t ShadowMapRunLog::g_frameCounterForLog() { return g_frameCounter.load(); }  // 0.5.162
    std::uint64_t CurrentFrame() { return g_frameCounter.load(); }  // 0.5.36
    std::atomic<std::uint64_t> g_lastRtFrame{ ~0ull };   // frame of the last RT update
    // 0.2.25: the command list this frame's TLAS was built on (reflections only trace on that list).
    std::atomic<ID3D12GraphicsCommandList*> g_tlasList{ nullptr };
    std::atomic<std::uint64_t>              g_tlasListFrame{ ~0ull };
    // 0.5.8: flicker hunt. A one-frame dark flash in Neon (GI, lamps and reflections all missing at once) points at
    // frames where the GatherIndirect RT passes do not run. These count every such frame and its reason.
    std::atomic<std::uint64_t> g_rtRanFrame{ ~0ull };   // last frame the GI / lamps / reflections passes were recorded
    std::atomic<std::uint64_t> g_giExecFrame{ ~0ull };  // last frame GatherIndirect executed at all
    std::atomic<std::uint32_t> g_rtMissedFrames{ 0 }, g_rtStaleRuns{ 0 }, g_rtSkipLogs{ 0 };
    // 0.5.9: what this frame's RT build did. 0.5.8's log showed every dark frame as "TLAS built at frame N-1, last RT build
    // frame N": the build for this frame had started but never marked a TLAS. 1 = recording, 2 = recorded GPU work,
    // 3 = finished without recording anything (then nothing writes the BLAS/TLAS this frame and any list may trace).
    std::atomic<std::uint64_t>              g_buildFrame{ ~0ull };
    std::atomic<int>                        g_buildState{ 0 };
    std::atomic<ID3D12GraphicsCommandList*> g_buildList{ nullptr };
    std::atomic<std::uint32_t>              g_rtIdleRuns{ 0 }, g_buildEmptyLogs{ 0 };

    void RestoreComputeState(ID3D12GraphicsCommandList* list, const ListState& s)
    {
        if (s.computeRootSig) {
            list->SetComputeRootSignature(s.computeRootSig);
            for (UINT i = 0; i < kTrackedRootParams; ++i) {
                if (s.computeTables[i].ptr) list->SetComputeRootDescriptorTable(i, s.computeTables[i]);
                if (s.computeConstCount[i]) list->SetComputeRoot32BitConstants(i, s.computeConstCount[i], s.computeConsts[i].data(), 0);
                switch (s.computeRootKind[i]) {  // 0.4.3
                case 1: list->SetComputeRootConstantBufferView(i, s.computeRootVa[i]); break;
                case 2: list->SetComputeRootShaderResourceView(i, s.computeRootVa[i]); break;
                case 3: list->SetComputeRootUnorderedAccessView(i, s.computeRootVa[i]); break;
                default: break;
                }
            }
        }
        if (s.pso) list->SetPipelineState(s.pso);
    }
    constexpr int kResolveAfterBlurs = 900;  // a few seconds after the first lit frame

    // ---------------------------------------------------------------- generic pass hook

    std::once_flag      g_setupOnce;
    int                 g_frameTickPass = -1;  // index of DeferredComposite in g_passes
    int                 g_maskInjectPass = -1; // index of TiledDeferredContactShadowsBlurY
    int                 g_contactPass = -1;    // index of ScreenSpaceShadows (ContactShadows#0)
    thread_local D3D12_GPU_VIRTUAL_ADDRESS t_contactDataVa = 0;
    thread_local ID3D12GraphicsCommandList* t_contactList = nullptr;
    // 0.5.160: the contact-shadow constants (sun direction) were only used when ContactShadows had run on the same
    // thread and command list as BlurY. The engine spreads passes over worker threads, so at some places (the MAST plaza,
    // RT03) the RT sun pass was skipped on many frames. With the game's sun cascades emptied, those frames were fully
    // sunlit: the "sunlight going crazy" flipping. Now the newest constants from any thread are used (this or last frame).
    std::atomic<D3D12_GPU_VIRTUAL_ADDRESS> g_contactDataVa{ 0 };
    std::atomic<std::uint64_t>     g_contactDataFrame{ ~0ull };
    // 0.5.160: the game's sun cascades are only emptied while the RT sun pass actually applied recently. If it stops
    // applying for any reason, the game's own shadows come back instead of full sunlight.
    std::atomic<std::uint64_t>     g_sunAppliedFrame{ ~0ull };
    std::atomic<std::uint32_t>     g_sunSkipped{ 0 };
    std::atomic<std::uint32_t>     g_sunSceneCopy{ 0 };  // 0.6.20: frames the scene table's camera copy stood in for the sun pass
    std::atomic<const char*>       g_sunSkipReason{ nullptr };
    std::atomic<int>    g_sunLogged{ 0 };
    D3D12_GPU_VIRTUAL_ADDRESS ContactDataFor(ID3D12GraphicsCommandList* list, std::uint64_t frame)  // 0.5.160
    {
        if (t_contactList == list && t_contactDataVa) return t_contactDataVa;
        const std::uint64_t f = g_contactDataFrame.load();
        return (f != ~0ull && f + 2 >= frame) ? g_contactDataVa.load() : 0;
    }

    // 0.5.161 diagnostic: the world-space sun direction the RT sun pass will use (same maths as SunDirectionWorld in
    // RtSunShadow.hlsl), read on the CPU. Logs jumps of more than 2 degrees between frames, and how often the game's
    // contact-shadow pass runs per frame, to test whether the sun pass is sometimes handed another light's direction.
    bool ReadRows(D3D12_GPU_VIRTUAL_ADDRESS va, std::uint32_t firstRow, std::uint32_t rows, float* out)
    {
        if (!va) return false;
        std::uint64_t off = 0;
        ID3D12Resource* r = rt::FindUploadBuffer(va, off);
        const std::uint64_t begin = off + firstRow * 16ull, end = begin + rows * 16ull;
        if (!r || end > r->GetDesc().Width) return false;
        void* base = nullptr;
        const D3D12_RANGE readRange{ static_cast<SIZE_T>(begin), static_cast<SIZE_T>(end) };
        if (FAILED(r->Map(0, &readRange, &base)) || !base) return false;
        std::memcpy(out, static_cast<const std::uint8_t*>(base) + begin, rows * 16ull);
        const D3D12_RANGE noWrite{ 0, 0 };
        r->Unmap(0, &noWrite);
        return true;
    }
    std::atomic<std::uint32_t> g_contactRunsThisFrame{ 0 }, g_contactRunsMax{ 0 };
    std::atomic<std::uint64_t> g_contactRunsFrame{ ~0ull };
    std::atomic<std::uint32_t> g_sunJumps{ 0 }, g_sunJumpsLogged{ 0 }, g_sunShared{ 0 };
    float g_lastSun[3]{};
    bool  g_haveLastSun = false;
    void CheckSunDirection(D3D12_GPU_VIRTUAL_ADDRESS contact, D3D12_GPU_VIRTUAL_ADDRESS perScene, bool shared, std::uint64_t frame)
    {
        float c[4], r13[4], r16[4];
        if (!ReadRows(contact, 5, 1, c) || !ReadRows(perScene, 13, 1, r13) || !ReadRows(perScene, 16, 1, r16)) return;
        auto norm = [](float* v) {
            const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; }
        };
        float f[3] = { r16[0], r16[1], r16[2] };
        norm(f);
        const float d = r13[0] * f[0] + r13[1] * f[1] + r13[2] * f[2];
        float rr[3] = { r13[0] - d * f[0], r13[1] - d * f[1], r13[2] - d * f[2] };
        norm(rr);
        const float u[3] = { rr[1] * f[2] - rr[2] * f[1], rr[2] * f[0] - rr[0] * f[2], rr[0] * f[1] - rr[1] * f[0] };
        float w[3] = { rr[0] * c[0] + u[0] * c[1] + f[0] * c[2], rr[1] * c[0] + u[1] * c[1] + f[1] * c[2], rr[2] * c[0] + u[2] * c[1] + f[2] * c[2] };
        norm(w);
        if (!std::isfinite(w[0]) || !std::isfinite(w[1]) || !std::isfinite(w[2])) return;
        if (shared) g_sunShared.fetch_add(1);
        if (g_haveLastSun) {
            const float dot = (std::clamp)(w[0] * g_lastSun[0] + w[1] * g_lastSun[1] + w[2] * g_lastSun[2], -1.0f, 1.0f);
            const float deg = std::acos(dot) * 57.29578f;
            if (deg > 2.0f) {
                g_sunJumps.fetch_add(1);
                if (g_sunJumpsLogged.fetch_add(1) < 20) {
                    REX::INFO("Starlight: [sun] frame {}: sun direction jumped {:.1f} deg: ({:.3f}, {:.3f}, {:.3f}) -> ({:.3f}, {:.3f}, {:.3f}), "
                              "elevation {:.1f} -> {:.1f} deg; camera-space light ({:.3f}, {:.3f}, {:.3f}); constants from {}",
                        frame, deg, g_lastSun[0], g_lastSun[1], g_lastSun[2], w[0], w[1], w[2], std::asin(g_lastSun[2]) * 57.29578f,
                        std::asin(w[2]) * 57.29578f, c[0], c[1], c[2], shared ? "another thread" : "this thread");
                }
            }
        }
        std::memcpy(g_lastSun, w, sizeof(w));
        g_haveLastSun = true;
        if (frame % 600 == 0) {
            REX::INFO("Starlight: [sun] last 600 frames: {} jump(s) over 2 deg, sun constants from another thread {} time(s), "
                      "contact-shadow pass ran up to {} time(s) in one frame; sun now ({:.3f}, {:.3f}, {:.3f}), elevation {:.1f} deg",
                g_sunJumps.exchange(0), g_sunShared.exchange(0), g_contactRunsMax.exchange(0), w[0], w[1], w[2], std::asin(w[2]) * 57.29578f);
        }
    }
    bool                g_listHooksReady = false;
    std::atomic<std::uint32_t> g_sequence{ 0 };  // global order of logged executes

    void LogPass(std::size_t index, const PassObservation& o, const ListState& s, std::uint32_t seq)
    {
        std::string line = std::format("Starlight: [{}] {} thread {}", seq, g_passes[index].name, GetCurrentThreadId());
        if (o.draws) {
            line += std::format(" | {} draw(s), first {} {}x{}", o.draws, o.indexed ? "indexed" : "non-indexed", o.drawCount, o.drawInstances);
        }
        if (o.dispatches) {
            line += std::format(" | {} dispatch(es), first {}x{}x{}", o.dispatches, o.dispX, o.dispY, o.dispZ);
        }
        if (!o.draws && !o.dispatches) {
            line += " | no draws/dispatches";
        }
        if (s.list && s.list == o.list) {
            line += std::format(" | RTs {} dsv {} viewport {}x{}", s.rtvCount, s.hasDsv, s.viewport.Width, s.viewport.Height);
        }
        REX::INFO("{}", line);
        for (std::uint32_t i = 0; i < o.barrierCount; ++i) {
            const auto& b = o.barriers[i];
            if (b.uav) {
                REX::INFO("Starlight:     UAV barrier  {:p} {}", static_cast<void*>(b.resource), DescribeResource(b.resource));
            } else {
                REX::INFO("Starlight:     transition   {:p} {} : {} -> {}", static_cast<void*>(b.resource),
                    DescribeResource(b.resource), StatesToString(b.before), StatesToString(b.after));
            }
        }
    }

    using ExecuteFn = std::uintptr_t (*)(void*, void*, void*);

    void ArmGlassSurvey(const char* why)
    {
        for (auto& c : g_glassSurveyCount) c = 0;
        const int id = g_glassSurveyId.fetch_add(1) + 1;
        g_glassSurveyUntil = g_frameCounter.load() + 3;
        REX::INFO("Starlight: [G1] glass survey #{} armed ({}) for frames {}..{}", id, why, g_frameCounter.load(), g_frameCounter.load() + 3);
    }

    // 0.5.156: start-up problems (no DXR 1.1, wrong Streamline files for Ray Reconstruction) are shown on screen once
    // the player is in the world, so nobody has to find them in the log. Checked on the main thread every ~5 s.
    std::atomic<bool> g_startupWarned{ false };
    std::atomic<bool> g_startupCheckQueued{ false };

    void ShowStartupWarnings(std::uint64_t frame)
    {
        if (g_startupWarned.load() || frame < 600 || frame % 300 != 0) return;
        std::string msg;
        if (g_noDxr) {
            msg = "this GPU or driver has no DXR 1.1 ray tracing, so every RT effect is off";
        } else if (rt::DlssMissing()) {  // 0.109.0
            msg = "DLSS did not load this time, so the picture is wrong and slow. Close the game and start it again";
        } else if (!rt::report::NotNvidia() && !rt::RayReconstructionBlockedReason().empty()) {  // 0.6.145: NVIDIA only
            msg = std::format("DLSS Ray Reconstruction is off ({}). Install the complete Streamline 2.14.16 set from the readme",
                rt::RayReconstructionBlockedReason());
        }
        if (msg.empty()) {
            g_startupWarned = true;
            return;
        }
        const auto* tasks = SFSE::GetTaskInterface();
        if (!tasks || g_startupCheckQueued.exchange(true)) return;
        tasks->AddTask([msg = std::move(msg)] {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (player && player->parentCell && !g_startupWarned.exchange(true)) Announce("Warning", msg, true);
            g_startupCheckQueued = false;
        });
    }

    // 0.101.0 (P89): DLAA renders every pixel of the screen, and the rays are traced for all of them: a player on a 5070 Ti at
    // 4K got 9 fps and did not know why. Once per game start: DLAA, at least 3.5 million pixels (2560x1440 is 3.7), and under
    // 30 rendered frames a second for 10 s in a row, not while loading, in a menu, in a benchmark or with ray tracing off.
    void DlaaTip()
    {
        static bool done = false;
        static std::uint64_t from = 0, frames = 0;
        if (done) return;
        const rt::DlssInfo d = rt::GetDlssInfo();
        const bool big = d.mode == 6 && rt::DlssRunning() && std::uint64_t(d.outWidth) * d.outHeight >= 3500000u && d.outWidth < 16384u;
        const bool rays = !g_masterOff.load() && !g_baselineOff.load() &&
                          (g_menuEffectOn[kMeRefl].load() || g_menuEffectOn[kMeGi].load() || g_menuEffectOn[kMeLamps].load());
        DWORD pid = 0;
        if (big && rays) GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (!big || !rays || pid != GetCurrentProcessId() || g_guardHold.load() || rt::SceneLoading() || rt::SceneSettling() || g_quietMessages.load()) {
            from = 0;
            return;
        }
        const std::uint64_t now = GetTickCount64();
        if (!from) { from = now; frames = g_frameCounter.load(); return; }
        if (now - from < 10000) return;
        const double fps = (g_frameCounter.load() - frames) * 1000.0 / static_cast<double>(now - from);
        from = 0;
        if (fps >= 30.0) return;
        done = true;
        REX::INFO("Starlight: [tip] DLAA at {}x{} and {:.1f} fps rendered: tip shown", d.outWidth, d.outHeight, fps);
        Announce("Tip", std::format("DLAA traces rays for all {}x{} pixels. DLSS Quality or Performance is much faster", d.outWidth, d.outHeight));
    }

    // 0.6.114 (P7): trace the puffs the particle lighting pass just lit and dim their tiles. Its bindings (0.6.113 log):
    // compute table 4 +18 the light texture, +19 emitters (112 B), +20 list (4 B), +21 particles (80 B), +22 index (4 B);
    // table 1 +10 the transforms (32 B); five root constants; one indirect dispatch.
    void ShadowSteam(int level)
    {
        auto* device = GetEngineDevice();
        const auto t1 = t_state.computeTables[1], t4 = t_state.computeTables[4];
        rt::BufferView out{}, emitters{}, list{}, particles{}, index{}, xforms{};
        const char* result = "skipped: the pass's bindings differ";
        int param = -1;
        for (UINT i = 0; i < kTrackedRootParams; ++i)
            if (t_state.computeConstCount[i] == 5) { param = static_cast<int>(i); break; }
        if (!t_plArgs.args) result = "skipped: no indirect dispatch seen";
        else if (device && t_state.list && t1.ptr && t4.ptr && param >= 0 && rt::LookupGpuTableAny(t4, 18, out) && out.uav && out.texture &&
            rt::LookupGpuTableAny(t4, 19, emitters) && emitters.stride == 112 && rt::LookupGpuTableAny(t4, 20, list) && list.stride == 4 &&
            rt::LookupGpuTableAny(t4, 21, particles) && particles.stride == 80 && rt::LookupGpuTableAny(t4, 22, index) && index.stride == 4 &&
            rt::LookupGpuTableAny(t1, 10, xforms) && xforms.stride == 32) {
            const auto& c = t_state.computeConsts[param];
            if (c[4] != 0) return;  // not the main view
            // The camera block, from the global scene table (entry 34, as the glass pass reads it); the lamps are the main view's.
            rt::BufferView scene{};
            if (rt::LookupGpuTable(t1, 34, scene) && scene.cbv && scene.sizeBytes >= 53008) {
                rt::SteamInputs in{};
                in.tlas = rt::GetTlasAddress();
                in.perScene = scene.gpuva;
                in.list = list.gpuva;
                in.index = index.gpuva;
                in.particles = particles.gpuva;
                in.emitters = emitters.gpuva;
                in.transforms = xforms.gpuva;
                in.uavTable = t4;
                in.uavTable.ptr += 18ull * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                for (int i = 0; i < 4; ++i) in.constants[i] = c[i];
                in.level = static_cast<UINT>(level);
                in.signature = t_plArgs.signature;
                in.maxCount = t_plArgs.maxCount;
                in.args = t_plArgs.args;
                in.argOffset = t_plArgs.argOffset;
                in.count = t_plArgs.count;
                in.countOffset = t_plArgs.countOffset;
                t_injecting = true;
                result = rt::RecordSteamShadow(device, t_state.list, in);
                if (std::string_view(result) == "applied") RestoreComputeState(t_state.list, t_state);
                t_injecting = false;
            } else {
                result = "skipped: no camera block";
            }
        }
        static std::atomic<const char*> s_last[4]{};
        if (s_last[level].exchange(result) != result) REX::INFO("Starlight: [steam] level {} shadows: {}", level, result);
    }

    template <std::size_t I>
    std::uintptr_t HookedExecute(void* self, void* ctx, void* resources)
    {
        auto& pass = g_passes[I];
        const auto original = reinterpret_cast<ExecuteFn>(pass.original);
        struct OitFlag  // 0.2.39 (G2): table-4 binds inside this pass get the glass probe swap
        {
            bool prev;
            explicit OitFlag(bool on) : prev(t_inOitTransparency) { if (on) t_inOitTransparency = true; }
            ~OitFlag() { t_inOitTransparency = prev; }
        } oitFlag(static_cast<int>(I) == g_oitTransparencyPass);
        struct PassScope  // 0.5.129: which hooked pass this thread is in (cube survey)
        {
            int prev;
            bool noBlank;
            // 0.5.131: GatherIndirect keeps the game's probes (its ambient light uses them; we replace its reflection
            // output anyway). Riding the Jemison tram, everything went very dark with the probes blanked there.
            // 0.5.228: and the Water pass (its surface reflections come from the probes).
            // 0.5.229: + every water pass (g_keepProbesPass); the probe views written meanwhile are counted for the log.
            std::uint64_t kept0 = 0;
            bool water = false;
            explicit PassScope(int i) : prev(t_curPass), noBlank(i == g_gatherIndirectPass || (i >= 0 && i < 64 && g_keepProbesPass[i] && !g_waterRtOnlyNow.load(std::memory_order_relaxed)))
            {
                t_curPass = i;
                water = noBlank && i != g_gatherIndirectPass;
                if (water) kept0 = rt::CubemapKeptCount();
                if (noBlank) rt::SuppressCubemapBlankingOnThisThread(true);
            }
            ~PassScope()
            {
                t_curPass = prev;
                if (noBlank) rt::SuppressCubemapBlankingOnThisThread(false);
                if (water) g_waterProbeViews += rt::CubemapKeptCount() - kept0;
            }
        } passScope(static_cast<int>(I));
        if (static_cast<int>(I) == g_oitCompositePass && g_listHooksReady) {
            // 0.2.51 (G3): after the OIT composite (glass blended into the HDR target), add RT reflections on thin glass.
            // 0.5.83: this frame's camera. The transparency draws recorded just before on this list bind PerSceneConstants
            // (a 53,008-byte CBV); the reflection pass's copy is from whichever frame recorded it last, often the previous
            // one (passes are recorded on several threads), which made glass reflections lag and jump while turning.
            D3D12_GPU_VIRTUAL_ADDRESS perSceneNow = 0;
            for (std::size_t tb = 0; tb < t_state.graphicsTables.size() && !perSceneNow; ++tb) {
                const auto h = t_state.graphicsTables[tb];
                if (!h.ptr) continue;
                for (std::uint32_t e = 0; e < 4 && !perSceneNow; ++e) {
                    rt::BufferView v{};
                    if (rt::LookupGpuTable(h, e, v) && v.cbv && v.sizeBytes >= 53008 && v.sizeBytes <= 53248)  // not the 64 KB lamp data
                        perSceneNow = v.gpuva;
                }
            }
            const auto r = original(self, ctx, resources);
            // 0.5.84: the transparency tables didn't hold it (0.5.83 log: not found). The global scene table bound for the
            // composite draw (root table 1) keeps a copy of PerSceneConstants at entry 34, as the RT build reads it.
            int camSource = perSceneNow ? 1 : 0;
            if (const auto g = t_state.graphicsTables[1]; g.ptr) {
                rt::BufferView v{};
                if (rt::LookupGpuTable(g, 34, v) && v.cbv && v.sizeBytes >= 53008 && v.sizeBytes <= 53248) {
                    perSceneNow = v.gpuva;
                    camSource = 2;
                }
            }
            if (!perSceneNow) {  // and the composite's own tables, after its draw
                for (std::size_t tb = 0; tb < t_state.graphicsTables.size() && !perSceneNow; ++tb) {
                    const auto h = t_state.graphicsTables[tb];
                    if (!h.ptr) continue;
                    for (std::uint32_t e = 0; e < 4 && !perSceneNow; ++e) {
                        rt::BufferView v{};
                        if (rt::LookupGpuTable(h, e, v) && v.cbv && v.sizeBytes >= 53008 && v.sizeBytes <= 53248) {
                            perSceneNow = v.gpuva;
                            camSource = 3;
                        }
                    }
                }
            }
            {
                static std::atomic<int> camLogs{ 0 };
                const int n = camLogs.fetch_add(1);
                if (rt::GetTlasAddress() && !rt::SceneSettling() && (n % 3600) < 3) {  // in game, 3 times then every minute
                    static const char* const kSrc[] = { "none", "transparency pass tables", "global scene table entry 34", "composite tables" };
                    std::string cbvs;
                    for (std::size_t tb = 0; tb < 8; ++tb) {
                        const auto h = t_state.graphicsTables[tb];
                        if (!h.ptr) continue;
                        for (std::uint32_t e = 0; e < 4; ++e) {
                            rt::BufferView v{};
                            if (rt::LookupGpuTable(h, e, v) && v.cbv) cbvs += std::format(" t{}+{}={}B", tb, e, v.sizeBytes);
                        }
                    }
                    rt::BufferView v34{};
                    const bool has34 = t_state.graphicsTables[1].ptr && rt::LookupGpuTable(t_state.graphicsTables[1], 34, v34);
                    REX::INFO("Starlight: [G3] camera for thin glass: {} | composite CBVs:{} | table 1 +34: {}", kSrc[camSource],
                        cbvs.empty() ? " none" : cbvs, has34 ? std::format("{} B{}", v34.sizeBytes, v34.cbv ? " CBV" : "") : std::string("-"));
                }
            }
            const char* outcome = "no composite draw seen";
            auto* list = t_state.list;
            const auto t3 = t_state.graphicsTables[3];
            if (list && t_state.rtvCount >= 1 && t3.ptr) {
                ID3D12Resource* target = nullptr;
                DXGI_FORMAT fmt{};
                rt::BufferView dv{}, mv{};
                const std::uint32_t base = rt::HeapIndexOf(t3);
                if (!rt::GetTlasAddress() || rt::SceneSettling()) {  // 0.3.7: also the first seconds after a load
                    rt::ForgetReflectionInputs();  // 0.2.63: never reuse pre-load inputs after the load
                    // 0.2.59: like the main reflection pass, never trace while the scene is loading: BLASes are freed and
                    // rebuilt then, and the last TLAS can still point at them (0.2.58 hung the GPU on a save load here).
                    outcome = "skipped: scene loading";
                } else if (!rt::ReturnStageOpen(rt::kReturnGlass)) {  // 0.62.14
                    outcome = "paused: starting after a load";
                } else if (!rt::LookupRtv(t_state.rtvs[0].ptr, target, fmt) || !target) {
                    outcome = "skipped: HDR target not tracked";
                } else if (base == UINT32_MAX || !rt::LookupGpuTableAny(t3, 0, dv) || !dv.texture || !rt::LookupGpuTableAny(t3, 2, mv) ||
                           !mv.texture || mv.format != DXGI_FORMAT_R32_FLOAT) {
                    outcome = "skipped: depth / moment SRVs not where expected (composite table 3 +0 / +2)";
                } else {
                    t_injecting = true;
                    rt::PassTimerBegin(2, GetEngineDevice(), list);  // 0.5.87
                    const bool split = rt::compare::Keep(GetEngineDevice(), list, rt::compare::kGlass, target, D3D12_RESOURCE_STATE_RENDER_TARGET);  // 0.108.0
                    {
                        rt::soak::CpuScope cpuGlass(rt::soak::kCpuGlass);  // 0.5.208
                        outcome = rt::RecordGlassReflections(GetEngineDevice(), list, target, base + 0, base + 2, rt::GetTlasAddress(), perSceneNow);
                    }
                    if (split && std::string_view(outcome) == "applied")
                        rt::compare::PutBack(GetEngineDevice(), list, rt::compare::kGlass, target, D3D12_RESOURCE_STATE_RENDER_TARGET);
                    rt::PassTimerEnd(2, list, std::string_view(outcome) == "applied");
                    if (std::string_view(outcome) == "applied") {
                        RestoreComputeState(list, t_state);
                        rt::MarkRecorded(list, rt::kMarkGlass, g_frameCounter.load());  // 0.5.203
                    }
                    // 0.3.3: keep this frame's final lit image (glass included) for next frame's GI.
                    rt::PassTimerBegin(3, GetEngineDevice(), list);
                    rt::soak::CpuScope cpuCap(rt::soak::kCpuGlass);  // 0.5.208
                    const char* cap = rt::RecordGiCapture(GetEngineDevice(), list, target, base + 0, base + 2, perSceneNow, g_frameCounter.load());
                    rt::PassTimerEnd(3, list, std::string_view(cap) == "applied");
                    if (std::string_view(cap) == "applied") {
                        RestoreComputeState(list, t_state);
                        rt::MarkRecorded(list, rt::kMarkGiCapture, g_frameCounter.load());  // 0.5.203
                    }
                    static const char* capLast = nullptr;
                    if (cap != capLast) {
                        capLast = cap;
                        REX::INFO("Starlight: [GI] last-frame image capture: {}", cap);
                    }
                    t_injecting = false;
                }
            }
            static std::atomic<int> logged{ 0 };
            static const char* last = nullptr;
            if (outcome != last || logged.fetch_add(1) % 3600 == 0) {
                if (outcome != last) logged = 1;
                last = outcome;
                REX::INFO("Starlight: [G3] thin-glass reflections: {}", outcome);
            }
            return r;
        }
        if (I < 64 && g_particleLevel[I]) {  // 0.6.113 (P7): the lighting of steam and other particles
            t_plArgs = {};
            t_particleLighting = true;
            const auto r = original(self, ctx, resources);
            t_particleLighting = false;
            if (g_listHooksReady && rt::GetTlasAddress() && !rt::SceneSettling() && rt::ReturnStageOpen(rt::kReturnLamps) && rt::AirShadowsWanted() && !rt::compare::On())  // steam can't be split
                ShadowSteam(g_particleLevel[I] - 1);
            return r;
        }
        if (static_cast<int>(I) == g_fogPass) {  // 0.6.109: before the glass survey below, which this is not part of
            const auto r = original(self, ctx, resources);
            // 0.6.110: RT lamp shadows in the volume the pass just wrote. Only with its bindings exactly as logged by 0.6.109:
            // table 4 +1 = the 256x192x96 output, +8 = the 256-byte fog constants; table 3 +0 = PerScene.
            // 0.110.0 (P7): before them, the sunlight behind walls is taken out (RecordSunShafts), while the game's own sun
            // shadow maps are empty.
            const std::uint64_t now = g_frameCounter.load(), empty = g_sunMapsEmptyFrame.load();
            const bool ready = g_listHooksReady && t_state.list && rt::GetTlasAddress() && !rt::SceneSettling() && rt::ReturnStageOpen(rt::kReturnLamps);
            const bool split = t_state.list && t_fogSplit == t_state.list;  // 0.112.0: see SplitFog
            const bool lamps = ready && rt::AirShadowsWanted() && (!rt::compare::On() || split);
            const bool sunMapsEmpty = (split && t_fogSunless) || (empty != ~0ull && empty + 1 >= now && !rt::compare::On());
            const bool shafts = ready && sunMapsEmpty && rt::SunShaftsMode() != rt::kShaftsOff;
            const char* shaftResult = rt::SunShaftsMode() == rt::kShaftsOff ? "off" :
                rt::CurrentSunMode() == 0 ? "waiting: RT sun shadows are off" :
                !ready ? "waiting for the RT scene" : "waiting: the game's own sun shadow maps are in use";
            if (lamps || shafts) {
                const auto t1 = t_state.computeTables[1], t3 = t_state.computeTables[3], t4 = t_state.computeTables[4];
                rt::BufferView out{}, data{}, scene{};
                const char* result = "skipped: the fog pass's bindings differ";
                shaftResult = shafts ? result : shaftResult;
                if (t3.ptr && t4.ptr && rt::LookupGpuTableAny(t4, 1, out) && out.texture && out.uav && out.texWidth == 256 &&
                    out.texHeight == 192 && out.texDepthOrArray == 96 && rt::LookupGpuTable(t4, 8, data) && data.cbv && data.sizeBytes == 256 &&
                    rt::LookupGpuTable(t3, 0, scene) && scene.cbv && scene.sizeBytes >= 53008) {
                    bool changed = false;
                    t_injecting = true;
                    rt::BufferView material{}, ranges{}, feature{}, lights{}, sunMaps{}, ground{}, frame{};
                    if (shafts && t1.ptr && rt::LookupGpuTable(t1, 0, frame) && frame.cbv && rt::LookupGpuTableAny(t4, 0, material) && material.texture &&
                        !material.uav && material.texWidth == 256 && material.texHeight == 192 && rt::LookupGpuTableAny(t4, 2, ranges) && !ranges.cbv &&
                        ranges.stride == 48 && rt::LookupGpuTable(t4, 4, feature) && feature.cbv && feature.sizeBytes == 65536 &&
                        rt::LookupGpuTable(t4, 5, lights) && lights.cbv && lights.sizeBytes == 65536 && rt::LookupGpuTable(t3, 3, sunMaps) &&
                        sunMaps.cbv && sunMaps.sizeBytes >= 1072 && rt::LookupGpuTable(t3, 4, ground) && ground.cbv && ground.sizeBytes >= 176) {
                        rt::SunShaftInputs in;
                        in.tlas = rt::GetTlasAddress();
                        in.shared = t1;
                        in.scene = t3;
                        in.fog = t4;
                        std::memcpy(in.sun, g_lastSun, sizeof(in.sun));
                        in.frame = now;
                        shaftResult = rt::RecordSunShafts(GetEngineDevice(), t_state.list, in);
                        changed = std::string_view(shaftResult) == "applied";
                    }
                    if (lamps) {
                        D3D12_GPU_DESCRIPTOR_HANDLE vol = t4;
                        vol.ptr += GetEngineDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                        result = rt::RecordFogShadow(GetEngineDevice(), t_state.list, rt::GetTlasAddress(), scene.gpuva, data.gpuva, vol);
                        changed |= std::string_view(result) == "applied";
                    }
                    if (changed) RestoreComputeState(t_state.list, t_state);
                    t_injecting = false;
                }
                static std::atomic<const char*> s_last{ nullptr };
                if (lamps && s_last.exchange(result) != result) REX::INFO("Starlight: [fog] volume pass: {}", result);
            }
            if (split) {  // the game's own fog back on the "off" side
                t_injecting = true;
                rt::compare::PutBack(GetEngineDevice(), t_state.list, rt::compare::kFog, t_fogSplitVolume, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                RestoreComputeState(t_state.list, t_state);
                t_injecting = false;
                t_fogSplit = nullptr;
            }
            static std::atomic<const char*> s_lastShafts{ nullptr };
            if (s_lastShafts.exchange(shaftResult) != shaftResult) REX::INFO("Starlight: [shafts] sun shafts in fog: {}", shaftResult);
            return r;
        }
        if constexpr (I >= kFirstGlassPass) {
            // 0.2.38 (G1): glass survey. Every execution is counted; inside an armed window the first 2 are dumped.
            const bool armed = g_listHooksReady && g_frameCounter.load() <= g_glassSurveyUntil.load();
            const int seen = g_glassSurveySeen[I].fetch_add(1);
            if (seen == 0) REX::INFO("Starlight: [G1] {} executes (first time, frame {})", pass.name, g_frameCounter.load());
            if (armed && g_glassSurveyCount[I].fetch_add(1) < 2) {
                REX::INFO("Starlight: [G1] {} Execute (survey #{}, frame {}, thread {}, self {:p})", pass.name, g_glassSurveyId.load(),
                    g_frameCounter.load(), GetCurrentThreadId(), self);
                const char* prevName = t_glassPassName;
                const int prevDraws = t_glassDraws;
                char tag[96];
                std::snprintf(tag, sizeof(tag), "[G1] %s", pass.name);
                t_glassPassName = tag;
                t_glassDraws = 6;
                const auto r = original(self, ctx, resources);
                REX::INFO("Starlight: [G1] {} done ({} draw(s) not dumped beyond 6)", pass.name, t_glassDraws <= 0 ? "maybe" : "no");
                t_glassPassName = prevName;
                t_glassDraws = prevDraws;
                return r;
            }
        }
        if (static_cast<int>(I) == g_gatherIndirectPass) {
            // 0.2.22: R1 survey. First in-game execution, then once per F8 press.
            const bool inGame = rt::GetTlasAddress() != 0;
            g_giExecFrame = g_frameCounter.load();  // 0.5.8
            const bool survey = g_verboseLog && g_listHooksReady && inGame &&
                                (!g_indirectSurveyDone.exchange(true) || g_indirectSurveyRequest.exchange(false));
            static std::atomic<std::uint64_t> runs{ 0 };
            if (survey) {
                REX::INFO("Starlight: [R1] GatherIndirect Execute #{} (self {:p})", runs.load(), self);
            }
            runs.fetch_add(1);
            t_inGatherIndirect = true;
            t_surveyDraws = survey ? 4 : -1;
            const auto r = original(self, ctx, resources);
            t_inGatherIndirect = false;
            t_surveyDraws = -1;
            // 0.2.25 (R2): debug views over the probe specular (RT1), on the list that built this frame's TLAS.
            if (g_listHooksReady && (rt::ReflectionDebugMode() != 0 || rt::GiMode() != 0 || rt::DirectLightsMode() != 0)) {  // 0.3.0 GI, 0.4.0 lamps
                const char* outcome = "no draw seen";
                auto* list = t_state.list;
                if (list && t_state.rtvCount >= 2) {
                    const std::uint64_t now = g_frameCounter.load(), tf = g_tlasListFrame.load();
                    const bool sameList = list == g_tlasList.load();
                    // 0.5.8: render threads record in parallel, so the frame counter (ticked at DeferredComposite) can move
                    // between the TLAS build and this pass. On the same command list the TLAS build is still earlier in
                    // GPU order, so one frame of lag is safe; before 0.5.8 that frame lost all RT lighting (the flicker).
                    const bool fresh = tf == now || (tf != ~0ull && tf + 1 == now);
                    const bool buildNow = g_buildFrame.load() == now;
                    const int buildState = buildNow ? g_buildState.load() : 0;
                    // 0.5.9: this frame's build finished without touching the BLAS/TLAS, so the last TLAS is complete and
                    // unchanged on the GPU: safe to trace from any command list.
                    const bool idleBuild = buildState == 3 && rt::GetTlasAddress() != 0;
                    if (!(sameList && fresh) && !idleBuild) {
                        outcome = "skipped: not the TLAS list this frame";
                        // 0.48.12: the first ten seconds of a session always skip some passes; one line there, so they don't
                        // use up the 40 lines meant for skips during play. 0.48.14: the same during a loading screen (41 lines in one load)
                        static const std::uint64_t firstSkipMs = GetTickCount64();
                        static std::atomic<bool> startSaid{ false };
                        const bool starting = GetTickCount64() - firstSkipMs < 10000 || rt::SceneSettling();
                        if (starting ? !startSaid.exchange(true) : g_rtSkipLogs.fetch_add(1) < 40) {
                            const char* build = !buildNow ? "not started yet"
                                              : buildState == 1 ? "still being recorded"
                                              : buildState == 2 ? "recorded GPU work"
                                                                : "finished, nothing recorded";
                            REX::WARN("Starlight: [flicker] RT passes skipped, frame {}: {} (TLAS marked at frame {}; this frame's build: {}, on {} list; thread {})",
                                now, sameList ? "TLAS on this list is too old" : "TLAS was built on a different command list", tf, build,
                                g_buildList.load() == list ? "this" : "another", GetCurrentThreadId());
                        }
                    } else if (rt::SceneSettling()) {  // 0.3.7: also the first seconds after a load
                        outcome = "paused: scene loading";
                    } else {
                        rt::ReflectionInputs in{};
                        in.gbufferTable = t_state.graphicsTables[4];
                        in.gameFrame = CurrentFrame();
                        rt::BufferView perScene{};
                        if (t_state.graphicsTables[3].ptr && rt::LookupGpuTable(t_state.graphicsTables[3], 0, perScene) && perScene.cbv &&
                            perScene.sizeBytes >= 20 * 16) {
                            in.perScene = perScene.gpuva;
                            NoteViewCamera(perScene.gpuva, now);  // 0.5.159: the main view's camera, for the RT build
                        }
                        in.tlas = rt::GetTlasAddress();
                        // 0.2.26 (R3): scene records from the global scene table (root table 1, same layout as compute).
                        if (const auto g = SceneTableFor(t_state.graphicsTables[1], "reflections"); g.ptr) {  // 0.2.53: validated
                            rt::BufferView rec{};
                            if (rt::LookupGpuTable(g, 2, rec) && rec.stride == 96) in.instances = rec.gpuva;
                            if (rt::LookupGpuTable(g, 4, rec) && rec.stride == 20) in.lods = rec.gpuva;
                            if (rt::LookupGpuTable(g, 5, rec) && rec.stride == 52) in.meshes = rec.gpuva;
                            if (rt::LookupGpuTable(g, 6, rec) && rec.stride == 32) in.tints = rec.gpuva;
                            if (rt::LookupGpuTable(g, 7, rec) && rec.raw && rec.resource) in.indexPool = rec.gpuva;
                            if (rt::LookupGpuTable(g, 11, rec) && rec.stride == 288) {
                                in.materials = rec.gpuva;
                                in.materialCount = static_cast<std::uint32_t>(rec.sizeBytes / 288);
                            }
                            if (rt::LookupGpuTable(g, 27, rec) && rec.stride == 40) in.textureSets = rec.gpuva;
                            if (rt::LookupGpuTable(g, 13, rec) && rec.stride == 368) {  // 0.2.49: alpha test
                                in.vegMaterials = rec.gpuva;
                                in.vegMaterialCount = static_cast<std::uint32_t>(rec.sizeBytes / 368);
                            }
                            if (rt::LookupGpuTable(g, 28, rec) && rec.stride == 32) {
                                in.alphaParams = rec.gpuva;
                                in.alphaParamsCount = static_cast<std::uint32_t>(rec.sizeBytes / 32);
                            }
                        }
                        if (g_hitNoGameBuffers) in.materialCount = in.vegMaterialCount = in.alphaParamsCount = 0;  // 0.48.15
                        in.contactData = ContactDataFor(list, now);  // 0.5.160
                        DXGI_FORMAT fmt{};
                        rt::LookupRtv(t_state.rtvs[1].ptr, in.target, fmt);
                        t_injecting = true;
                        g_rtRanFrame = now;  // 0.5.8
                        if (!(sameList && fresh) && g_rtIdleRuns.fetch_add(1) < 20) {
                            REX::INFO("Starlight: [flicker] frame {}: ran on the unchanged TLAS (this frame's build recorded nothing)", now);
                        }
                        if (tf != now && g_rtStaleRuns.fetch_add(1) < 20) {
                            REX::INFO("Starlight: [flicker] frame {}: ran on the TLAS from frame {} (same command list) instead of skipping", now, tf);
                        }
                        ID3D12Resource* rt0 = nullptr;
                        rt::LookupRtv(t_state.rtvs[0].ptr, rt0, fmt);
                        // 0.108.0: the game's own bounce light and reflections, for the "off" side of a live comparison
                        constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;
                        const bool split = rt::compare::Keep(GetEngineDevice(), list, rt::compare::kDiffuse, rt0, kTarget) &&
                                           rt::compare::Keep(GetEngineDevice(), list, rt::compare::kSpecular, in.target, kTarget);
                        if (rt::ReflectionDebugMode() != 0 && !rt::ReturnStageOpen(rt::kReturnReflections)) {  // 0.62.14
                            outcome = "paused: starting after a load";
                        } else if (rt::ReflectionDebugMode() != 0) {
                            {
                                rt::soak::CpuScope cpuRefl(rt::soak::kCpuRefl);  // 0.5.208
                                outcome = rt::RecordReflectionDebug(GetEngineDevice(), list, in);
                            }
                            if (std::string_view(outcome) == "applied") {
                                RestoreComputeState(list, t_state);
                                rt::MarkRecorded(list, rt::kMarkReflections, g_frameCounter.load());  // 0.5.203
                            }
                        } else {
                            outcome = "off";
                        }
                        // 0.3.0: RT diffuse GI into RT0 (the game's indirect diffuse), same inputs.
                        rt::PassTimerBegin(0, GetEngineDevice(), list);  // 0.5.87
                        const char* gi = nullptr;
                        {
                            rt::soak::CpuScope cpuGi(rt::soak::kCpuGi);  // 0.5.208
                            gi = rt::ReturnStageOpen(rt::kReturnGi) ? rt::RecordGi(GetEngineDevice(), list, in, rt0) : "paused: starting after a load";
                        }
                        rt::PassTimerEnd(0, list, std::string_view(gi).starts_with("applied"));
                        if (std::string_view(gi).starts_with("applied")) {
                            RestoreComputeState(list, t_state);
                            rt::MarkRecorded(list, rt::kMarkGi, g_frameCounter.load());  // 0.5.203
                        }
                        // 0.4.0: RT direct light from the game's lamps into RT0 (diffuse) and RT1 (specular).
                        rt::PassTimerBegin(1, GetEngineDevice(), list);
                        const char* lamps = nullptr;
                        {
                            rt::soak::CpuScope cpuLamps(rt::soak::kCpuLamps);  // 0.5.208
                            lamps = rt::ReturnStageOpen(rt::kReturnLamps) ? rt::RecordDirectLights(GetEngineDevice(), list, in, rt0, in.target) : "paused: starting after a load";
                        }
                        rt::PassTimerEnd(1, list, std::string_view(lamps).starts_with("applied"));
                        if (std::string_view(lamps).starts_with("applied")) rt::MarkRecorded(list, rt::kMarkLamps, g_frameCounter.load());  // 0.5.203
                        // 0.57.0: ray-traced ambient occlusion over what GI and the RT lamps just wrote into RT0.
                        if (rt0 && rt::ReturnStageOpen(rt::kReturnLamps) && (std::string_view(gi).starts_with("applied") || std::string_view(lamps).starts_with("applied"))) {
                            rt::PassTimerBegin(12, GetEngineDevice(), list);
                            const char* ao = rt::RecordAo(GetEngineDevice(), list, in, rt0);
                            rt::PassTimerEnd(12, list, std::string_view(ao) == "applied");
                            if (std::string_view(ao) == "applied") RestoreComputeState(list, t_state);
                            static const char* aoLast = nullptr;
                            if (ao != aoLast) {
                                aoLast = ao;
                                REX::INFO("Starlight: [AO] ray-traced ambient occlusion: {}", ao);
                            }
                        }
                        if (split) {  // 0.108.0
                            rt::compare::PutBack(GetEngineDevice(), list, rt::compare::kDiffuse, rt0, kTarget);
                            rt::compare::PutBack(GetEngineDevice(), list, rt::compare::kSpecular, in.target, kTarget);
                            RestoreComputeState(list, t_state);
                        }
                        // 0.5.0: guide images for DLSS Ray Reconstruction; 0.5.4: only while the game is actually running DLSS
                        if (rt::RayReconstructionWanted() && rt0 && rt::DlssRunning() && rt::ReturnStageOpen(rt::kReturnRr)) {
                            const D3D12_RESOURCE_DESC rd = rt0->GetDesc();
                            rt::PassTimerBegin(4, GetEngineDevice(), list);
                            const char* rr = rt::RecordRrGuides(GetEngineDevice(), list, in, static_cast<UINT>(rd.Width), rd.Height);
                            rt::PassTimerEnd(4, list, std::string_view(rr).starts_with("applied"));
                            if (std::string_view(rr) == "applied") {
                                RestoreComputeState(list, t_state);
                                rt::MarkRecorded(list, rt::kMarkRrGuides, g_frameCounter.load());  // 0.5.203
                            }
                            static const char* rrLast = nullptr;
                            if (rr != rrLast) {
                                rrLast = rr;
                                REX::INFO("Starlight: [RR] guide images: {}", rr);
                            }
                        }
                        if (std::string_view(lamps) == "applied") RestoreComputeState(list, t_state);
                        static const char* lampsLast = nullptr;
                        if (lamps != lampsLast) {
                            lampsLast = lamps;
                            REX::INFO("Starlight: [lamps] RT lamps: {}", lamps);
                        }
                        t_injecting = false;
                        static std::atomic<int> giLogged{ 0 };
                        static const char* giLast = nullptr;
                        if (gi != giLast || giLogged.fetch_add(1) % 3600 == 0) {
                            if (gi != giLast) giLogged = 1;
                            giLast = gi;
                            REX::INFO("Starlight: [GI] {}: {}", rt::GiModeName(rt::GiMode()), gi);
                        }
                    }
                }
                static std::atomic<int> logged{ 0 };
                static std::atomic<int> lastMode{ 0 };
                const int mode = rt::ReflectionDebugMode();
                if (lastMode.exchange(mode) != mode) logged = 0;
                if (logged.fetch_add(1) < 3) {
                    REX::INFO("Starlight: reflection debug ({}): {}", rt::ReflectionDebugName(mode), outcome);
                }
            }
            return r;
        }
        // 0.2.6: while RT sun shadows are on, the game's sun cascades (ShadowMapInstance) draw nothing, so the
        // cascade maps stay empty (fully lit) and the RT shadow alone decides what is in sunlight.
        // 0.5.106: only once RT has fully faded in after a load. Before, the cascades were dropped while the RT sun pass was
        // paused for the load: no sun shadows at all for several seconds, then RT shadows snapped on.
        ShadowMapRunLog smLog;  // 0.5.162 diagnostic: logs this run's depth targets when the pass returns
        if (I == kSunShadowMapPass && g_verboseLog && g_listHooksReady && !t_injecting) {  // 0.5.174: verbose log only
            smLog.on = true;
            t_collectDsvs = true;
            t_passDsvs.clear();
            t_passViewports.clear();
        }
        const std::uint64_t sunApplied = g_sunAppliedFrame.load();  // 0.5.160: only while the RT sun pass is really applying
        const bool dropSun = I == kSunShadowMapPass && g_replaceGameSunShadows != 0 && rt::CurrentSunMode() != 0 && rt::GetTlasAddress() != 0 &&
                                rt::RtFadeIn() >= 1.0f && sunApplied != ~0ull && sunApplied + 2 >= g_frameCounter.load() &&
                                !(g_indoorSunMaps.load() && g_underCover.load() && !g_forceDropSunMaps.load());  // 0.6.153
        if (I == kSunShadowMapPass) g_cmpDropSun = dropSun;
        const bool replaceSun = dropSun && !rt::compare::On();  // 0.108.0: the "off" side of a comparison needs them
        if (replaceSun) g_sunMapsEmptyFrame = g_frameCounter.load();  // 0.110.0
        smLog.emptied = replaceSun || (g_skipPass.load(std::memory_order_relaxed) == static_cast<int>(I) && rt::CurrentSunMode() != 0);
        if (replaceSun && g_replaceGameSunShadows == 3) {
            // 0.2.10 default: let the pass draw normally (dropping its draws coincided with Frame Generation hangs),
            // then clear the depth targets it bound with the value the game clears them with, so the sun cascade
            // maps end the pass empty (fully lit).
            t_collectDsvs = true;
            t_passDsvs.clear();
            const auto r = original(self, ctx, resources);
            t_collectDsvs = false;
            int cleared = 0, unknown = 0;
            float value = 0.0f;
            if (t_state.list) {
                for (const auto& d : t_passDsvs) {
                    bool known = false;
                    {
                        std::lock_guard lock(g_dsvClearLock);
                        if (auto it = g_dsvClearValue.find(d.ptr); it != g_dsvClearValue.end()) { value = it->second; known = true; }
                    }
                    if (!known) { ++unknown; continue; }
                    Orig<void(STDMETHODCALLTYPE*)(L*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CLEAR_FLAGS, FLOAT, UINT8, UINT, const D3D12_RECT*)>(
                        kClearDepthStencilView)(t_state.list, d, D3D12_CLEAR_FLAG_DEPTH, value, 0, 0, nullptr);
                    ++cleared;
                }
            }
            static std::atomic<std::uint64_t> logged{ 0 };
            if (logged.fetch_add(1) % 3600 == 0) {
                REX::INFO("Starlight: sun cascades: {} DSV(s) re-cleared to {} after ShadowMapInstance, {} with no known clear value "
                          "(those keep the game's shadows)", cleared, value, unknown);
            }
            return r;
        }
        if ((replaceSun && g_replaceGameSunShadows == 2) ||
            (g_skipPass.load(std::memory_order_relaxed) == static_cast<int>(I) && rt::CurrentSunMode() != 0)) {
            // 0.2.5 skip test: run the pass but drop its draw calls (state and return value stay the engine's).
            t_suppressDraws = true;
            const auto r = original(self, ctx, resources);
            t_suppressDraws = false;
            return r;
        }
        std::call_once(g_setupOnce, [] {
            if (auto* device = GetEngineDevice()) {
                g_noDxr = !ReportDevice(device);
                g_listHooksReady = !g_noDxr && InstallCommandListHooks(device);
                if (g_listHooksReady) rt::PrewarmPipelines(device);  // 0.6.55: the ~1 minute driver compile runs during the main menu
            }
            // Never touch windows from a render thread: run on a throwaway thread so nothing
            // here can block the frame (no-op unless the PIX capturer is loaded).
            if (GetModuleHandleW(L"WinPixGpuCapturer.dll")) {
                std::thread([] { SetPixTargetWindow(); }).detach();
            }
        });
        if (static_cast<int>(I) == g_frameTickPass) {
            PixFrameTick();  // DeferredComposite runs once per frame
            rt::SkinPicturesTick();  // 0.102.2
            {
                // 0.5.8: a frame that ends with no GI / lamps / reflections pass is a dark flash on screen.
                const std::uint64_t f = g_frameCounter.load();
                const bool wanted = g_listHooksReady && rt::GetTlasAddress() != 0 && !rt::SceneSettling() && rt::PipelinesReady() &&  // 0.6.88: not while still compiling
                                    (rt::ReflectionDebugMode() != 0 || rt::GiMode() != 0 || rt::DirectLightsMode() != 0);
                if (wanted && g_rtRanFrame.load() != f) {
                    rt::soak::Count(rt::soak::kDarkFrame);  // 0.5.205
                    const std::uint32_t n = g_rtMissedFrames.fetch_add(1) + 1;
                    if (n <= 40) {
                        REX::WARN("Starlight: [flicker] frame {} ended without RT GI/lamps/reflections (GatherIndirect {}, last RT pass frame {}, TLAS frame {}, thread {})",
                            f, g_giExecFrame.load() == f ? "ran" : "did not run this frame", g_rtRanFrame.load(), g_tlasListFrame.load(), GetCurrentThreadId());
                    }
                }
                if (f % 600 == 599) {
                    REX::INFO("Starlight: [flicker] totals at frame {}: {} frame(s) without RT lighting, {} saved by the one-frame TLAS lag",
                        f, g_rtMissedFrames.load(), g_rtStaleRuns.load());
                }
            }
            g_frameCounter.fetch_add(1);
            if (g_listHooksReady && g_frameCounter.load() % 30 == 0) {
                // 0.6.88: the first start after an update compiles the RT lamp shader (about a minute; the other RT effects
                // are ready within a second or two). If the player is in a cell before it is done, say so on screen, and
                // again once the lamps are on, so it doesn't look broken. Not on the main menu (the HUD is hidden there).
                static std::atomic<int> s_warm{ 0 };  // 0 nothing shown, 1 "getting ready" shown, 2 done, 3 check queued
                const bool ready = rt::LampPipelineReady();
                const int w = s_warm.load();
                if (w == 0 && !ready && rt::GetTlasAddress() != 0 && !rt::SceneLoading() && !rt::SceneSettling()) {
                    if (const auto* tasks = SFSE::GetTaskInterface()) {
                        s_warm = 3;
                        tasks->AddTask([] {
                            const auto* player = RE::PlayerCharacter::GetSingleton();
                            if (rt::LampPipelineReady()) {
                                s_warm = 2;
                            } else if (player && player->parentCell) {
                                Announce("RT lamps", "getting ready (first start after an update)", true);
                                s_warm = 1;
                            } else {
                                s_warm = 0;  // main menu or loading: ask again later
                            }
                        });
                    }
                } else if (w == 1 && ready) {
                    Announce("RT lamps", "ready", true);
                    s_warm = 2;
                } else if (w == 0 && ready) {
                    s_warm = 2;
                }
            }
            // 0.113.0: neon bloom only while ray tracing runs, and never in a benchmark
            rt::bloom::SetStrength(bench::g_step < 0 && rt::GetTlasAddress() != 0 && !rt::SceneLoading() && !g_starMapOpen.load() && !g_masterOff.load() &&
                                           !g_baselineOff.load()
                                       ? g_neonBloom
                                       : 0.0f);
            if (g_showcase || g_devCopy) {  // 0.108.0: live comparison of RT off and on, for recording; 0.111.0: also the dev copy
                if (bench::g_step >= 0 && rt::compare::CurrentMode()) rt::compare::SetMode(0);
                rt::compare::Tick(g_listHooksReady && rt::GetTlasAddress() != 0 && !rt::SceneLoading() && !rt::SceneSettling() && !rt::MenuPaused() &&
                                  rt::ReturnStageOpen(rt::kReturnLast) && rt::RtFadeIn() >= 1.0f && !g_starMapOpen.load() && !g_masterOff.load() && !g_baselineOff.load());
            }
            // 0.5.130: the game's cubemap reflections are hidden everywhere while RT reflections are on (they showed on
            // glossy sign panels next to the RT reflection: the same image with RT on and off).
            // 0.5.133: and only while RT is fully running: during a load (the tram ride is one, 13-25 s) RT reflections and
            // GI are paused, and with the probes blanked too, interiors had no reflection and lost light ("tram went dark").
            rt::EnableCubemapBlanking(g_hideGameCubemaps && !rt::compare::On() && !g_starMapOpen.load() && rt::GetTlasAddress() != 0 && rt::ReflectionDebugMode() == 5 && !rt::SceneSettling() && rt::RtFadeIn() >= 1.0f);
            if (g_frameCounter.load() % 1800 == 900) {  // 0.5.229: which passes touch the game's reflection probes
                REX::INFO("Starlight: [cubes] probe views so far: {} blanked, {} kept (GatherIndirect and water passes), {} of them while a water pass ran",
                    rt::CubemapBlankCount(), rt::CubemapKeptCount(), g_waterProbeViews.load());
            }
            rt::timer::FrameTick(g_frameCounter.load(), rt::CurrentSunMode(), rt::SoftShadowsOn(), rt::AlphaTestOn());
            {
                static std::once_flag s_overlayOnce;  // 0.5.206: the overlay window, once the game renders
                std::call_once(s_overlayOnce, [] { rt::overlay::Start(g_overlaySettings, OverlayLive, OverlayKeys); });
            }
            PollMenuPause();  // 0.55.2
            if (g_devCopy)  // 0.59.0: camera tracks
                campath::Poll([](const char* state) { Announce("Camera track", state, true); });
            if (g_frameCounter.load() % 20 == 0) PollLoadReset();  // 0.6.65; 0.6.92: always (the load signal), resets only with bResetOnLoad
            rt::report::FrameTick(rt::SceneLoading() || rt::SceneSettling());  // 0.6.68
            if (g_frameCounter.load() % 30 == 0) rt::SweepRetiredBuffers();  // 0.81.4
            if (g_frameCounter.load() == 30 && g_safeStartNonNvidia && rt::report::NotNvidia() && !g_masterOff.load() && !g_baselineOff.load()) {
                // 0.53.5: the first AMD logs (RX 7700 XT, 12 GB, 0.53.4, Medium) took 340-900 ms of GPU time per frame, ~310 ms of it Bounce
                // Lighting and ~110 ms RT Lamps (about 100x an RTX 5080), and froze the game for minutes after a load. Until the slow path is
                // found those two could start off on a card that is not NVIDIA. 0.62.0 (owner): only with bNonNvidiaSafeStart=1; the slow-frame guard
                // (bSlowFrameGuard) still switches them off. 0.62.11 (owner): on again by default.
                g_menuEffectOn[kMeGi] = false;
                g_menuEffectOn[kMeLamps] = false;
                g_menuOffPending |= (1u << kMeGi) | (1u << kMeLamps);  // 0.64.3
                SetMenuEffect(kMeGi, false);
                SetMenuEffect(kMeLamps, false);
                g_masterSaved.gi = 0;
                g_masterSaved.lamps = 0;
                REX::INFO("Starlight: [safe start] this card is not NVIDIA: Bounce Lighting and RT Lamps start off (very slow on the AMD cards tested so far); "
                          "switch them on with their keys or in the menu (Gameplay Options: Off, then On); bNonNvidiaSafeStart=0 in Starlight.ini keeps them on");
                rt::soak::Event("SAFE", "not an NVIDIA card: Bounce Lighting and RT Lamps start off");
                Announce("Safe start", "Bounce Lighting and RT Lamps are off on this card (slow); use their keys to try them", true);
            }
            if (g_frameCounter.load() == 600) rt::report::LogModules();  // 0.6.68: by then overlays and injectors are in
            if (rt::soak::Enabled() && rt::soak::GetSettings().gameState && g_frameCounter.load() % 60 == 0) PollGameState();  // 0.5.208; 0.5.209: + switch
            if (rt::soak::Enabled()) {  // 0.5.205
                static std::uint64_t s_vramUsed = 0, s_vramBudget = 0;
                if (g_frameCounter.load() % 30 == 0) rt::VramInfo(GetEngineDevice(), s_vramUsed, s_vramBudget);
                rt::soak::FrameTick(g_frameCounter.load(), s_vramUsed, s_vramBudget);
            }
            if (g_frameCounter.load() % 600 == 300) {
                rt::LogVram(GetEngineDevice(), "every 600 frames");  // 0.2.33
                REX::INFO("Starlight: buffers held through descriptor slots: {}", rt::HeldBufferCount());  // 0.5.14
            }
            PollGameOptions(g_frameCounter.load());  // 0.2.36: in-game quality levels
            ShowStartupWarnings(g_frameCounter.load());  // 0.5.156
            DlaaTip();  // 0.101.0
            {
                static std::uint64_t firstInGame = 0;  // 0.2.38: automatic G1 glass survey ~10 s into the first scene
                if (!firstInGame && rt::GetTlasAddress() != 0) firstInGame = g_frameCounter.load();
                static bool autoDone = false;
                if (firstInGame && !autoDone && g_frameCounter.load() >= firstInGame + 600) {
                    autoDone = true;
                    if (g_verboseLog) ArmGlassSurvey("first scene");
                }
            }
            // 0.1.33: a watchdog thread checks for a dead GPU device every 200 ms. The render thread stops
            // reaching this point once the GPU faults, so an in-frame check alone never gets to log the DRED report.
            static std::once_flag watchdogOnce;
            std::call_once(watchdogOnce, [] {
                std::thread([] {
                    for (;;) {
                        Sleep(200);
                        if (rt::CheckDeviceRemoved(GetEngineDevice())) break;
                    }
                }).detach();
                REX::INFO("Starlight: GPU crash watchdog started");
            });
            // 0.53.6: slow-frame guard. The first AMD logs froze the game for minutes after a load with Bounce Lighting taking 0.3 to 0.9 s a frame.
            // A thread counts game frames each second; under 10 a second (0.62.11; was 4) for 8 seconds in a row (game in front, no load, no benchmark) switches
            // Bounce Lighting off, and 8 more slow seconds RT Lamps. It runs off the render thread, so it works while frames crawl.
            static std::once_flag guardOnce;
            if (g_slowFrameGuard) std::call_once(guardOnce, [] {
                std::thread([] {
                    std::uint64_t last = g_frameCounter.load();
                    int slow = 0;
                    for (;;) {
                        Sleep(1000);
                        const std::uint64_t cur = g_frameCounter.load();
                        const std::uint64_t frames = cur - last;
                        last = cur;
                        DWORD pid = 0;
                        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
                        const bool skip = pid != GetCurrentProcessId() || g_guardHold.load() || rt::SceneLoading() || rt::SceneSettling() || g_quietMessages.load() ||
                                          g_masterOff.load() || g_baselineOff.load() || (rt::GiMode() == 0 && rt::DirectLightsMode() == 0);
                        if (skip || frames >= 10) { slow = 0; continue; }  // 0.62.11: was 4; an RX 7700 XT sat at 4.1 for 7 minutes
                        if (++slow < 8) continue;
                        slow = 0;
                        // 0.115.1: a hung GPU also stops the frames. The crash report must not then say an effect was too slow.
                        if (rt::CheckDeviceRemoved(GetEngineDevice())) break;
                        const int e = rt::GiMode() != 0 ? kMeGi : kMeLamps;
                        g_menuEffectOn[e] = false;
                        g_menuOffPending |= 1u << e;  // 0.64.3
                        SetMenuEffect(e, false);
                        REX::WARN("Starlight: [slow frames] under 10 frames a second for 8 s: {} switched off (bSlowFrameGuard=0 in Starlight.ini turns this guard off)", kMeName[e]);
                        rt::soak::Event("SAFE", std::format("under 10 fps for 8 s: {} switched off", kMeName[e]));
                        Announce("Slow frames", std::format("{} switched off; use its key to try it again", kMeName[e]), true);
                    }
                }).detach();
                REX::INFO("Starlight: slow-frame guard started");
            });
            static bool toggleWasDown = false;  // live RT sun shadow on/off for same-view comparisons
            const bool toggleDown = g_sunToggleKey && (KeyState(g_sunToggleKey) & 0x8000) != 0;
            if (toggleDown && !toggleWasDown) {
                if (!DevMod(VK_CONTROL) && !DevMod(VK_MENU)) HotEffect(kMeSun);
            }
            toggleWasDown = toggleDown;
            {   // developer keys, Ctrl+Alt (0.107.2: only what an open question still needs; settled ones are ini settings)
                const bool ctrl = DevMod(VK_CONTROL), alt = DevMod(VK_MENU);
                {   // 0.108.0: live comparisons for recording; no banner: the picture shows it. 0.109.1: the plain numpad (ctrl and alt above
                    // are false without Starlight.dev, so the Ctrl+Alt keys never worked in Showcase)
                    using namespace rt::compare;
                    // 0.111.0: the developer copy has them on Ctrl+Alt + the same keys (the plain numpad is the effect switches there)
                    const bool splitKeys = g_showcase || (g_devCopy && ctrl && alt);
                    static constexpr std::pair<int, int> kModes[] = { { VK_NUMPAD0, kOff }, { VK_NUMPAD1, kSplit }, { VK_NUMPAD2, kSweep } };
                    static constexpr int kExtra[] = { VK_DIVIDE, VK_MULTIPLY, VK_ADD, VK_SUBTRACT };
                    static bool modeWas[std::size(kModes)]{}, extraWas[std::size(kExtra)]{};
                    static bool bloomWas = false;  // 0.113.0: try the neon bloom's strength
                    const bool bloomDown = g_devCopy && ctrl && alt && (KeyState(VK_NUMPAD3) & 0x8000) != 0;
                    if (bloomDown && !bloomWas) {
                        g_neonBloom = g_neonBloom <= 0.0f ? 0.4f : g_neonBloom < 0.75f ? 1.0f : g_neonBloom < 1.5f ? 2.0f : g_neonBloom < 3.0f ? 4.0f : 0.0f;
                        Announce("Neon Bloom", g_neonBloom > 0.0f ? std::format("{:g}", g_neonBloom) : std::string("off"), true);
                    }
                    bloomWas = bloomDown;
                    for (std::size_t i = 0; i < std::size(kModes); ++i) {
                        const bool down = splitKeys && (KeyState(kModes[i].first) & 0x8000) != 0;
                        if (down && !modeWas[i]) {
                            if (g_masterOff.load() || g_baselineOff.load()) {
                                Announce("Comparison", "ray tracing is off; F8 turns it on");
                            } else if (bench::g_step < 0) {
                                SetMode(kModes[i].second);
                                REX::INFO("Starlight: [compare] key: {}", ModeName(kModes[i].second));
                                rt::soak::SettingsSnapshot(std::format("live comparison: {}", ModeName(kModes[i].second)));
                            }
                        }
                        modeWas[i] = down;
                    }
                    for (std::size_t i = 0; i < std::size(kExtra); ++i) {
                        const bool down = splitKeys && (KeyState(kExtra[i]) & 0x8000) != 0;
                        if (down && !extraWas[i] && CurrentMode()) {
                            if (i == 0) REX::INFO("Starlight: [compare] key: sides {}", ToggleSwap() ? "swapped" : "as usual");
                            if (i == 1) REX::INFO("Starlight: [compare] key: movement {}", ToggleHold() ? "held" : "running");
                            if (i >= 2) REX::INFO("Starlight: [compare] key: {:.1f} s across", StepSpeed(i == 2 ? -1 : 1));
                        }
                        extraWas[i] = down;
                    }
                }
            }
            static bool masterWasDown = false;  // 0.5.77: F8 = every RT effect off / back on
            const bool masterDown = g_masterKey && (KeyState(g_masterKey) & 0x8000) != 0;
            const int trackReq = campath::TakeRtRequest();  // 0.59.0: a camera track plays with RT off, then on
            const int menuReq = trackReq >= 0 ? trackReq : g_menuRtRequest.exchange(-1);  // 0.5.92: Gameplay Options On/Off
            if (g_devCopy) {  // 0.59.0: Alt+Page Up records a camera track, Alt+Page Down plays it
                static bool recWas = false, playWas = false;
                const bool alt = (KeyState(VK_MENU) & 0x8000) != 0;
                const bool ctrl = (KeyState(VK_CONTROL) & 0x8000) != 0;
                const bool rec = alt && !ctrl && (KeyState(VK_PRIOR) & 0x8000) != 0, play = alt && !ctrl && (KeyState(VK_NEXT) & 0x8000) != 0;
                if (rec && !recWas) campath::ToggleRecord();
                if (play && !playWas) campath::TogglePlay();
                recWas = rec;
                playWas = play;
            }
            const bool rtIsOff = g_masterOff.load() || g_baselineOff.load();
            // 0.6.66: Ctrl+F8 = wipe the ray-traced scene (0.6.65 used Ctrl+Alt+Numpad ., which Windows takes as Ctrl+Alt+Del)
            const bool resetPress = masterDown && !masterWasDown && DevMod(VK_CONTROL);
            if (resetPress) {
                rt::RequestSceneReset("Ctrl+F8");
                Announce("Reset", "RT scene wiped; it rebuilds over a few seconds");
            }
            static bool benchWasDown = false;  // 0.6.142
            // 0.46.7 (owner): Alt + the benchmark key (Alt+F11 by default), so a plain F11 stays free for other mods
            const bool benchDown = g_benchKey && (KeyState(g_benchKey) & 0x8000) != 0 && (KeyState(VK_MENU) & 0x8000) != 0;
            if (benchDown && !benchWasDown) bench::Toggle();
            benchWasDown = benchDown;
            // F8 during a benchmark would spoil it: it cancels the run instead.
            bool f8Press = masterDown && !masterWasDown && !resetPress;
            if (f8Press && bench::g_step >= 0) {
                bench::Toggle();
                f8Press = false;
            }
            const bool wantToggle = f8Press || (menuReq == 0 && !rtIsOff) || (menuReq == 1 && rtIsOff);
            if (wantToggle) {
                if (!rtIsOff) {  // 0.116.0: was also taken when off from the start, so the first key press did nothing
                    MasterState& m = g_masterSaved;
                    m.refl = rt::ReflectionDebugMode();
                    m.gi = rt::GiMode();
                    m.lamps = rt::DirectLightsMode();
                    m.sun = rt::CurrentSunMode();
                    m.glass = rt::ThinGlassMode();
                    m.rrPaused = rt::RrPaused();
                    m.hideGlassProbe = g_hideGlassProbe.load();
                    m.sharpGlass = g_sharpGlass.load();
                    m.skipThickGlass = g_skipThickGlassLayer.load();
                    if (m.refl == 0 && m.gi == 0 && m.lamps == 0 && m.sun == 0 && m.glass == 0)
                        m = MasterState{ 5, 1, 1, g_baseSun.mode ? g_baseSun.mode : 2, 1, false, true, true, true };  // nothing was on: all on next time
                    g_masterOff = true;
                    ApplyBaselineOff("F8");
                    rt::ReleaseRtBuffers();  // 0.81.4
                    Announce("All RT effects", "OFF (the game's own look). F8 turns them back on");
                } else {
                    const MasterState& m = g_masterSaved;
                    g_masterOff = false;
                    g_baselineOff = false;  // a later Gameplay Options change must not switch everything off again
                    if (f8Press) rt::osf::SetRayTracing(true);  // 0.116.0: the page shows what is running
                    rt::SetReflectionModeRaw(m.refl);
                    rt::SetGiModeRaw(m.gi);
                    rt::SetDirectLightsRaw(m.lamps);
                    rt::SetSunShadowsLive(m.sun);
                    rt::SetThinGlassMode(m.glass);
                    rt::SetRrPaused(m.rrPaused);
                    g_hideGlassProbe = m.hideGlassProbe;
                    g_sharpGlass = m.sharpGlass;
                    g_skipThickGlassLayer = m.skipThickGlass;
                    ApplyMenuEffectOffs();  // 0.6.42: effects switched Off in Gameplay Options stay off
                    REX::INFO("Starlight: F8: effects restored (reflections {}, GI {}, RT lamps {}, sun shadows {}, thin glass {}, RR {})",
                        m.refl, m.gi, m.lamps, m.sun, m.glass, m.rrPaused ? "paused" : "on");
                    Announce("All RT effects", "ON (reflections, GI, RT lamps, sun shadows, thin glass, Ray Reconstruction as before)");
                }
            }
            masterWasDown = masterDown;
            static bool probeWasDown = false;  // debug probe: what do rays through the screen centre hit?
            const bool probeDown = g_probeKey && (KeyState(g_probeKey) & 0x8000) != 0;
            if (probeDown && !probeWasDown && DevMod(VK_MENU)) {  // 0.5.185: Alt+Numpad . = mark
                rt::MarkCharacterEvents();
                LogWhere();            // 0.6.68
                rt::soak::UserMark();  // 0.5.205: + the soak log's last 10 s, a centre probe and a heartbeat
                Announce("Mark", rt::soak::Enabled() ? "the last 10 seconds are in the soak log (character shadow events too)"
                                                     : "the last 8 seconds of character shadow events are in the log");
            } else if (probeDown && !probeWasDown && !DevMod(VK_CONTROL)) {
                rt::RequestProbe();
                LogWhere();                      // 0.6.68
                rt::RequestSkinDump();           // 0.5.52
                rt::RequestGlassDump();         // 0.2.62: what the thin-glass pass hits at the screen centre
                if (g_devCopy) {                // 0.102.2: what the skin blur reads, and the screen as it looks now
                    if (const auto logs = SFSE::log::log_directory()) {
                        SYSTEMTIME st{};
                        GetLocalTime(&st);
                        const auto folder = *logs / L"Starlight Logs" / std::format(L"Skin {:04}-{:02}-{:02} {:02}.{:02}.{:02}", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
                        std::error_code ec;
                        std::filesystem::create_directories(folder, ec);
                        rt::RequestSkinPictures(folder);
                        int w = 0, h = 0;
                        rt::bench::SaveWindowPicture(folder / L"screen.jpg", w, h);
                    }
                }
                if (g_verboseLog) {                  // 0.5.156: the binding surveys only with [Debug] bVerboseLog=1
                    g_indirectSurveyRequest = true;  // 0.2.22: also re-run the R1 GatherIndirect survey
                    ArmGlassSurvey("probe");         // 0.2.38: and the G1 glass survey
                    ArmCubeSurvey();                 // 0.5.129: every pass binding a cubemap
                }
                Announce("Probe", "captured - hold still for 2 seconds");  // 0.37.34
            }
            probeWasDown = probeDown;
            // 0.6.10: key cleanup. Removed (the features stay, set in the ini): Alt+Numpad 0 reflection source view,
            // Numpad + / - (and Ctrl / Alt) reflection and thin-glass brightness and gloss, Numpad * leaf cutouts and
            // Ctrl+* / Ctrl+/ reflection strength, Numpad / soft shadows, Ctrl+Numpad 1 RR raw mode, Ctrl+Numpad 2 RR
            // smoke/glass guide, Alt+Numpad 3 sun ray origin, Ctrl/Alt/Ctrl+Alt+Numpad 4 thin-glass options, Numpad 5
            // (and Ctrl / Alt) lamps in reflections, off-screen probe floor and colour, Numpad 6 thick-glass layer,
            // Numpad 7 (and Alt) see-through surfaces and smoke in reflections, Numpad 9 sharp
            // glass. A modifier combination that has nothing on it does nothing.
            // 0.107.2 (owner: running out of keys): about 40 more, all settled comparisons (list in the CHANGELOG).
            const bool kCtrl = DevMod(VK_CONTROL);
            const bool kAlt = DevMod(VK_MENU);
            bench::Tick(g_frameCounter.load());
            slowtest::Tick();  // 0.33.0
            static bool reflWasDown = false;  // 0.2.25: R2 reflection debug views
            const bool reflDown = g_reflectDebugKey && (KeyState(g_reflectDebugKey) & 0x8000) != 0;
            if (reflDown && !reflWasDown) {
                if (!kCtrl && !kAlt) {
                    HotEffect(kMeRefl);  // 0.46.7: Numpad 0 = Reflections on / off (the debug views are gone from the keys)
                } else if (kAlt && !kCtrl) {  // 0.67.0 (P66): where each reflection's light came from
                    const char* state = rt::ToggleReflSourceView()
                        ? "on: green screen, yellow remembered, blue probe (miss), red ours, orange probe ambient, white probe floor, cyan probe cap, grey game"
                        : "off";
                    rt::soak::SettingsSnapshot(std::format("Alt+Numpad 0: reflection source view {}", state));
                    Announce("Reflection source view", state, true);
                }
            }
            reflWasDown = reflDown;
            static bool sharpWasDown = false;
            const bool sharpDown = g_sharpGlassKey && (KeyState(g_sharpGlassKey) & 0x8000) != 0;
            if (sharpDown && !sharpWasDown && !kCtrl && !kAlt) HotQuality();  // 0.46.7: Numpad 9 = Ray Tracing Quality
            sharpWasDown = sharpDown;
            static bool thickWasDown = false;  // 0.5.271: Alt+Numpad 6 = diagnostics (0.6.10: the only use of this key)
            const bool thickDown = g_thickGlassKey && (KeyState(g_thickGlassKey) & 0x8000) != 0;
            if (thickDown && !thickWasDown && kAlt && !kCtrl) {
                Announce("Characters in RT", rt::ToggleSceneLeaveOut(1u) ? "LEFT OUT (debug)" : "in");
            }
            if (thickDown && !thickWasDown && kCtrl && !kAlt) {  // 0.29.0: Ctrl+Numpad 6 = lamp test views
                static constexpr const char* k[4] = { "normal", "1 of 3: NO LAMP SHADOWS", "2 of 3: NO LAMP LIGHT ADDED",
                    "3 of 3: overloaded screen tiles RED" };
                const char* state = k[rt::CycleLampTestView()];
                REX::INFO("Starlight: Lamp test view -> {}", state);
                Announce("Lamp test view", state, true);
            }
            if (thickDown && !thickWasDown && !kCtrl && !kAlt) HotEffect(kMeWater);  // 0.46.7: Numpad 6 = Water Reflections
            thickWasDown = thickDown;
            static bool aoKeyWasDown = false;  // 0.63.0: RT ambient occlusion on / off
            const bool aoKeyDown = g_aoKey && (KeyState(g_aoKey) & 0x8000) != 0;
            if (aoKeyDown && !aoKeyWasDown && !kCtrl && !kAlt) HotEffect(kMeAo);
            aoKeyWasDown = aoKeyDown;
            static bool lampWasDown = false;  // 0.4.0: RT lamps on / off
            const bool lampDown = g_rtLampKey && (KeyState(g_rtLampKey) & 0x8000) != 0;
            if (lampDown && !lampWasDown) {
                if (!kCtrl && !kAlt) HotEffect(kMeLamps);
            }
            lampWasDown = lampDown;
            static bool giWasDown = false;  // 0.3.0: RT GI on -> debug -> off
            const bool giDown = g_giKey && (KeyState(g_giKey) & 0x8000) != 0;
            if (giDown && !giWasDown) {
                if (!kCtrl && !kAlt) HotEffect(kMeGi);
            }
            giWasDown = giDown;
            static bool lightWasDown = false;  // 0.6.43: Numpad 5 = Ray Reconstruction, Ctrl = GI debug view
            const bool lightDown = g_localLightKey && (KeyState(g_localLightKey) & 0x8000) != 0;
            if (lightDown && !lightWasDown && kCtrl && !kAlt) {  // 0.6.43: GI debug view (was the middle step of Numpad 1)
                const int gi = rt::GiMode() == 2 ? 1 : 2;
                rt::SetGiModeRaw(gi);
                Announce("Bounce lighting (GI)", rt::GiModeName(gi));
            } else if (lightDown && !lightWasDown && !kCtrl && !kAlt) {  // 0.6.43: Ray Reconstruction on / off
                HotEffect(kMeRr);
            }
            lightWasDown = lightDown;
            static bool sepWasDown = false;
            const bool sepDown = g_glassSeparateKey && (KeyState(g_glassSeparateKey) & 0x8000) != 0;
            if (sepDown && !sepWasDown && !kCtrl && !kAlt) HotRefraction();  // 0.46.7: Numpad 7 = Glass Refraction
            sepWasDown = sepDown;
            static bool thinWasDown = false;  // 0.2.51 (G3): thin-glass RT reflections on/off
            const bool thinDown = g_thinGlassKey && (KeyState(g_thinGlassKey) & 0x8000) != 0;
            if (thinDown && !thinWasDown && !kAlt && !kCtrl) HotEffect(kMeGlass);  // 0.46.7: Numpad 4 = Glass Reflections
            thinWasDown = thinDown;
            static bool glassWasDown = false;  // 0.2.39 (G2): the game's probe reflection on glass on/off (0.6.10: kept for the water check)
            const bool glassDown = g_glassReflKey && (KeyState(g_glassReflKey) & 0x8000) != 0;
            if (glassDown && !glassWasDown && !kCtrl && !kAlt) {
                HotAmount();  // 0.46.7: Numpad 8 = Reflection Amount level 1..5
            }
            g_waterRtOnlyNow = !rt::compare::On() && g_waterRtOnly.load() && g_waterRtPass && rt::ThinGlassMode() != 0;
            glassWasDown = glassDown;
            static bool litWasDown = false;  // 0.2.4: lit test
            const bool litDown = g_litTestKey && (KeyState(g_litTestKey) & 0x8000) != 0;
            if (litDown && !litWasDown) {
                const bool litOn = rt::ToggleLitTest();
                REX::INFO("Starlight: lit test -> {} (mode {})", litOn ? "ON: RT forced fully lit, game sun shadow maps off" : "off",
                    rt::CurrentSunMode());
            }
            litWasDown = litDown;
            static bool skipWasDown = false;  // 0.2.5: cycle the shadow-map pass whose draws are dropped
            const bool skipDown = g_skipCycleKey && (KeyState(g_skipCycleKey) & 0x8000) != 0;
            if (skipDown && !skipWasDown) {
                const int cur = g_skipPass.load();
                int next = cur < 0 ? static_cast<int>(kFirstShadowCandidate) : cur + 1;
                if (next >= static_cast<int>(kShadowCandidateEnd)) next = -1;
                g_skipPass = next;
                REX::INFO("Starlight: skip test -> {}", next < 0 ? "none" : g_passes[next].name);
            }
            skipWasDown = skipDown;
        }
        if (g_listHooksReady && static_cast<int>(I) == g_contactPass) {
            // ContactShadows#0: its root table 4 starts with the contact-shadow Data CBV (light direction).
            const auto result = original(self, ctx, resources);
            rt::BufferView data{};
            if (t_state.computeTables[kMaskTableParam].ptr &&
                rt::LookupGpuTable(t_state.computeTables[kMaskTableParam], 0, data) && data.cbv && data.sizeBytes >= 96) {
                t_contactDataVa = data.gpuva;
                t_contactList = t_state.list;
                g_contactDataVa = data.gpuva;  // 0.5.160
                g_contactDataFrame = g_frameCounter.load();
                const std::uint64_t cf = g_frameCounter.load();  // 0.5.161 diagnostic
                if (g_contactRunsFrame.exchange(cf) != cf) g_contactRunsThisFrame = 0;
                const std::uint32_t runs = g_contactRunsThisFrame.fetch_add(1) + 1;
                std::uint32_t prevMax = g_contactRunsMax.load();
                while (runs > prevMax && !g_contactRunsMax.compare_exchange_weak(prevMax, runs)) {}
            }
            return result;
        }
        if (g_listHooksReady && static_cast<int>(I) == g_maskInjectPass) {
            const std::uint32_t before = t_dispatchCount;
            const auto result = original(self, ctx, resources);
            const char* outcome = InjectMaskPattern(t_state.list, t_dispatchCount != before);
            const D3D12_GPU_DESCRIPTOR_HANDLE sceneTable = SceneTableFor(t_state.computeTables[1], "RT build");  // 0.2.53
            if (g_blurYCount.fetch_add(1) == kResolveAfterBlurs && sceneTable.ptr) {
                ResolveScene(sceneTable);
            }
            // 0.1.10: once per frame, build BLASes/TLAS on this command list.
            // 0.1.13: then trace the sun shadow into the contact mask on the same list.
            const std::uint64_t frame = g_frameCounter.load();
            if (t_state.list && sceneTable.ptr && !rt::MenuPaused() && g_lastRtFrame.exchange(frame) != frame) {  // 0.55.2: not in menus
                t_injecting = true;
                LARGE_INTEGER cpuStart, cpuEnd, qpf;
                QueryPerformanceCounter(&cpuStart);
                rt::timer::BeginFrame(GetEngineDevice(), t_state.list, frame);  // 0.2.1 profiler
                rt::BufferView sceneCb{};  // 0.2.3: camera position for TLAS distance culling
                D3D12_GPU_VIRTUAL_ADDRESS sceneVa =
                    (rt::LookupGpuTable(t_state.computeTables[3], 0, sceneCb) && sceneCb.cbv) ? sceneCb.gpuva : 0;
                // 0.2.66: in some interiors (Neon) this pass binds no PerSceneConstants. Without the camera position no
                // skinned character (NPCs, the player) was ever added to the RT scene there. The scene table holds a copy.
                if (!sceneVa && rt::LookupGpuTable(sceneTable, 34, sceneCb) && sceneCb.cbv && sceneCb.sizeBytes >= 53008) {
                    sceneVa = sceneCb.gpuva;
                }
                sceneVa = BuildCamera(sceneVa, frame);  // 0.5.159
                g_buildState = 1;  // 0.5.9
                g_buildList = t_state.list;
                g_buildFrame = frame;
                bool recorded = false;
                {
                    rt::soak::CpuScope cpuScene(rt::soak::kCpuScene);  // 0.5.208: the whole scene update (skin and TLAS are parts of it)
                    rt::SetRtOff(g_masterOff.load() || g_baselineOff.load());  // 0.83.1
                    recorded = rt::BlasFrameUpdate(GetEngineDevice(), t_state.list, sceneTable, sceneVa, frame);
                }
                if (recorded) rt::MarkRecorded(t_state.list, rt::kMarkScene, frame);  // 0.5.203
                g_buildState = recorded ? 2 : 3;
                if (!recorded && rt::GetTlasAddress() && g_buildEmptyLogs.fetch_add(1) < 20) {
                    REX::INFO("Starlight: [flicker] frame {}: RT build recorded no BLAS/TLAS work", frame);
                }
                // 0.5.9: a build that recorded nothing leaves last frame's TLAS complete and unchanged, so it is still usable
                // here (sun shadows) and for the lighting passes. Before, about 1 frame in 250 lost every RT effect this way.
                const bool usable = rt::GetTlasAddress() != 0 && (recorded || !rt::SceneSettling());
                if (usable) {
                    g_tlasList = t_state.list;
                    g_tlasListFrame = frame;
                }
                const char* sun = "no TLAS this frame";
                if (usable && rt::SceneLoading()) {
                    sun = "paused: scene loading";  // 0.2.12: no RT shadow rays while the scene fills in after a load
                } else if (usable) {
                    rt::SunShadowInputs in{};
                    in.blurTable = t_state.computeTables[kMaskTableParam];
                    rt::BufferView perScene{};
                    if (rt::LookupGpuTable(t_state.computeTables[3], 0, perScene) && perScene.cbv) {
                        in.perScene = perScene.gpuva;
                    }
                    if (rt::LookupGpuTable(sceneTable, 34, perScene) && perScene.cbv && perScene.sizeBytes >= 53008) {
                        in.probePerScene = perScene.gpuva;  // 0.2.61: lets F8 work where the shadow pass has no PerScene
                    }
                    in.contactData = ContactDataFor(t_state.list, frame);  // 0.5.160
                    // 0.5.174: verbose log only; 0.110.1: and while sun shafts are on, which compare their direction with it
                    if ((g_verboseLog || rt::SunShaftsMode() != rt::kShaftsOff) && in.contactData && in.perScene)
                        CheckSunDirection(in.contactData, in.perScene, !(t_contactList == t_state.list && t_contactDataVa), frame);  // 0.5.161
                    in.tlas = rt::GetTlasAddress();
                    in.width = t_state.lastDispatchX * kBlurThreadsPerGroup;
                    in.height = t_state.lastDispatchY * kBlurThreadsPerGroup;
                    rt::BufferView rec{};
                    if (rt::LookupGpuTable(sceneTable, 2, rec) && rec.stride == 96) in.instances = rec.gpuva;
                    if (rt::LookupGpuTable(sceneTable, 4, rec) && rec.stride == 20) in.lods = rec.gpuva;
                    if (rt::LookupGpuTable(sceneTable, 5, rec) && rec.stride == 52) in.meshes = rec.gpuva;
                    if (rt::LookupGpuTable(sceneTable, 11, rec) && rec.stride == 288) {
                        in.materials = rec.gpuva;
                        in.materialCount = static_cast<std::uint32_t>(rec.sizeBytes / 288);
                    }
                    if (rt::LookupGpuTable(sceneTable, 7, rec) && rec.raw && rec.resource) {
                        in.indexPool = rec.gpuva;
                    }
                    if (rt::LookupGpuTable(sceneTable, 28, rec) && rec.stride == 32) {
                        in.alphaParams = rec.gpuva;
                        in.alphaParamsCount = static_cast<std::uint32_t>(rec.sizeBytes / 32);
                    }
                    if (rt::LookupGpuTable(sceneTable, 13, rec) && rec.stride == 368) {
                        in.vegMaterials = rec.gpuva;
                        in.vegMaterialCount = static_cast<std::uint32_t>(rec.sizeBytes / 368);
                    }
                    if (g_hitNoGameBuffers) in.materialCount = in.vegMaterialCount = in.alphaParamsCount = 0;  // 0.48.15
                    in.frame = frame;
                    // 0.6.20: the shadow pass left PerSceneConstants unbound on 116 of 600 frames in New Atlantis (0.6.19 log),
                    // and RT sun shadows were skipped there: the game's own shadows stood in for a frame, about one in five,
                    // which in low sun is a visible flicker. The scene table holds this frame's copy (the TLAS build already uses
                    // it for its camera, 0.2.66); use it whenever the sun direction (contact data) is there.
                    if (!in.perScene && in.probePerScene && in.contactData) {
                        in.perScene = in.probePerScene;
                        g_sunSceneCopy.fetch_add(1);
                    }
                    {
                        rt::soak::CpuScope cpuSun(rt::soak::kCpuSun);  // 0.5.208
                        rt::BufferView mask{};  // 0.108.0: the game's contact shadows, for the "off" side of a live comparison
                        const bool split = rt::compare::On() && in.blurTable.ptr && rt::LookupGpuTableAny(in.blurTable, 2, mask) && mask.uav && mask.texture &&
                            rt::compare::Keep(GetEngineDevice(), t_state.list, rt::compare::kSun, mask.texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                        sun = rt::RecordSunShadows(GetEngineDevice(), t_state.list, in);
                        if (split && std::string_view(sun).starts_with("applied"))
                            rt::compare::PutBack(GetEngineDevice(), t_state.list, rt::compare::kSun, mask.texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    }
                    if (std::string_view(sun) == "applied") rt::MarkRecorded(t_state.list, rt::kMarkSun, frame);  // 0.5.203
                }
                // 0.48.10 (audit S3): sun shadows can dispatch on an older TLAS when the build recorded nothing; restore then too.
                if (recorded || (usable && !rt::SceneLoading())) {
                    RestoreComputeState(t_state.list, t_state);
                }
                QueryPerformanceCounter(&cpuEnd);
                QueryPerformanceFrequency(&qpf);
                rt::timer::EndFrame(t_state.list,
                    static_cast<double>(cpuEnd.QuadPart - cpuStart.QuadPart) * 1000.0 / static_cast<double>(qpf.QuadPart));
                t_injecting = false;
                if (std::strncmp(sun, "applied", 7) == 0) {  // 0.5.160
                    g_sunAppliedFrame = frame;
                } else if (rt::CurrentSunMode() != 0 && std::strncmp(sun, "paused", 6) != 0) {
                    g_sunSkipped.fetch_add(1);
                    g_sunSkipReason = sun;
                }
                if (g_sunLogged.fetch_add(1) < 4 || frame % 1800 == 0) {
                    REX::INFO("Starlight: sun shadows (frame {}): {}", frame, sun);
                }
                if (frame % 600 == 0) {  // 0.5.160: skipped frames between the samples above
                    if (const std::uint32_t n = g_sunSkipped.exchange(0)) {
                        const char* why = g_sunSkipReason.load();
                        REX::INFO("Starlight: sun shadows skipped on {} of the last 600 frames (last reason: {}); the game's own "
                                  "shadows stand in when that happens", n, why ? why : "?");
                    }
                    if (const std::uint32_t c = g_sunSceneCopy.exchange(0)) {  // 0.6.20
                        REX::INFO("Starlight: sun shadows used the scene table's camera copy on {} of the last 600 frames "
                                  "(the shadow pass had none bound)", c);
                    }
                }
            }
            if (g_maskTestLogged.fetch_add(1) < 6) {
                REX::INFO("Starlight: mask test after BlurY (list {:p}, dispatch {}x{}, table4 {:#x}): {}",
                    static_cast<void*>(t_state.list), t_state.lastDispatchX, t_state.lastDispatchY,
                    t_state.computeTables[kMaskTableParam].ptr, outcome);
            }
            return result;
        }
        if (!g_listHooksReady || pass.logged.load(std::memory_order_relaxed) >= kLogsPerPass) {
            return original(self, ctx, resources);
        }
        PassObservation obs;
        obs.pass = static_cast<int>(I);
        PassObservation* parent = t_obs;  // passes can nest (subgraphs)
        t_obs = &obs;
        const auto result = original(self, ctx, resources);
        t_obs = parent;
        if (pass.logged.fetch_add(1) < kLogsPerPass) {
            LogPass(I, obs, t_state, g_sequence.fetch_add(1));
        }
        return result;
    }

    template <std::size_t... I>
    constexpr std::array<void*, sizeof...(I)> MakeHookTable(std::index_sequence<I...>)
    {
        return { reinterpret_cast<void*>(&HookedExecute<I>)... };
    }
    const auto g_hookFns = MakeHookTable(std::make_index_sequence<kPassCount>{});

    // 0.89.0 (P79): the game's two skin blur passes, only to know when their draws happen
    ExecuteFn g_sssOriginal[2]{};
    template <int I>
    std::uintptr_t HookedSss(void* self, void* ctx, void* resources)
    {
        t_inSss = true;
        t_sssPass = I;
        const auto r = g_sssOriginal[I](self, ctx, resources);
        t_inSss = false;
        return r;
    }

    void InstallSssHooks()
    {
        const std::uintptr_t vtables[2] = { RE::VTABLE::CreationRendererPrivate__SeparableSSS_HorizontalRenderPass[0].address(),
            RE::VTABLE::CreationRendererPrivate__SeparableSSS_VerticalRenderPass[0].address() };
        void* const hooks[2] = { reinterpret_cast<void*>(&HookedSss<0>), reinterpret_cast<void*>(&HookedSss<1>) };
        int installed = 0;
        for (int i = 0; i < 2; ++i) {
            auto** slot = reinterpret_cast<void**>(vtables[i] + kExecuteSlot * sizeof(void*));
            void* original = nullptr;
            g_sssOriginal[i] = reinterpret_cast<ExecuteFn>(*slot);  // set before the patch: the pass may run at once
            if (PatchPointer(slot, hooks[i], &original)) ++installed;
        }
        REX::INFO("Starlight: [skin] hooks on {}/2 skin blur passes", installed);
    }

    void InstallPassHooks()
    {
        const auto base = ModuleBase();
        int installed = 0;
        for (std::size_t i = 0; i < kPassCount; ++i) {
            auto& p = g_passes[i];
            auto** slot = reinterpret_cast<void**>(base + p.vtableRva + kExecuteSlot * sizeof(void*));
            if (*slot != reinterpret_cast<void*>(base + p.executeRva)) {
                REX::WARN("Starlight: {} Execute slot mismatch; skipped", p.name);
                continue;
            }
            if (PatchPointer(slot, g_hookFns[i], &p.original)) {
                ++installed;
                if (std::string_view(p.name) == "DeferredComposite") {
                    g_frameTickPass = static_cast<int>(i);
                } else if (std::string_view(p.name) == "TiledDeferredContactShadowsBlurY") {
                    g_maskInjectPass = static_cast<int>(i);
                } else if (std::string_view(p.name) == "ScreenSpaceShadows") {
                    g_contactPass = static_cast<int>(i);
                } else if (std::string_view(p.name) == "TiledDeferredLightingProcessLights") {
                    g_lightingPass = static_cast<int>(i);
                } else if (std::string_view(p.name) == "GatherIndirect") {
                    g_gatherIndirectPass = static_cast<int>(i);
                } else if (std::string_view(p.name) == "Water") {
                    g_waterPass = static_cast<int>(i);  // 0.5.228
                } else if (std::string_view(p.name) == "VolumetricLightingProcessLights") {
                    g_fogPass = static_cast<int>(i);  // 0.6.109
                }
                if (std::string_view(p.name).starts_with("ParticleComputeLighting") && i < 64) {
                    g_particleLevel[i] = static_cast<std::int8_t>(p.name[std::string_view(p.name).size() - 1] - '0' + 1);  // 0.6.113
                }
                if (std::string_view(p.name).starts_with("Water") && i < 64) {
                    g_keepProbesPass[i] = true;  // 0.5.229
                } else if (std::string_view(p.name) == "MomentBasedOITRenderTransparency") {
                    g_oitTransparencyPass = static_cast<int>(i);
                } else if (std::string_view(p.name) == "CompositeMomentBasedOIT") {
                    g_oitCompositePass = static_cast<int>(i);
                }
            }
        }
        REX::INFO("Starlight: pass survey hooks installed on {}/{} passes", installed, kPassCount);
    }
}

namespace
{
    // ---------------- 0.5.206: overlay pages (called on the overlay thread a few times a second) ----------------
    std::string VkName(int vk)
    {
        if (!vk) return "(no key)";
        if (vk & 0x700) return std::string((vk & 0x200) ? "Ctrl+" : "") + ((vk & 0x400) ? "Alt+" : "") + ((vk & 0x100) ? "Shift+" : "") + VkName(vk & 0xFF);
        if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return std::format("Numpad {}", vk - VK_NUMPAD0);
        if (vk >= VK_F1 && vk <= VK_F24) return std::format("F{}", vk - VK_F1 + 1);
        switch (vk) {
        case VK_DECIMAL: return "Numpad .";
        case VK_DIVIDE: return "Numpad /";
        case VK_MULTIPLY: return "Numpad *";
        case VK_ADD: return "Numpad +";
        case VK_SUBTRACT: return "Numpad -";
        default: return std::format("key {:#x}", vk);
        }
    }

    std::string Last(std::string_view what, std::string_view fallback)
    {
        std::string s = rt::overlay::LastState(what);
        return s.empty() ? std::string(fallback) : s;
    }

    const char* QualityName(int q)
    {
        static const char* const k[] = { "off", "Low", "Medium", "High", "Ultra", "Insane" };
        return q >= 0 && q <= 5 ? k[q] : q == -1 ? "custom (ini)" : "not set yet";
    }

    std::vector<std::pair<std::string, std::string>> OverlayLive()
    {
        std::vector<std::pair<std::string, std::string>> r;
        using SC = std::chrono::steady_clock;
        static SC::time_point lastT = SC::now();
        static std::uint64_t lastFrame = g_frameCounter.load();
        static double fps = 0.0;
        const auto now = SC::now();
        const double dt = std::chrono::duration<double>(now - lastT).count();
        if (dt >= 0.5) {
            fps = (g_frameCounter.load() - lastFrame) / dt;
            lastFrame = g_frameCounter.load();
            lastT = now;
        }
        const bool off = g_masterOff.load() || g_baselineOff.load();
        const std::string state = off ? "OFF (F8 turns it on)"
            : (rt::SceneLoading() || rt::SceneSettling()) ? "ON, scene loading (RT paused)"
            : rt::RtFadeIn() < 1.0f ? "ON, fading in" : rt::GetTlasAddress() ? "ON" : "ON, no RT scene yet";
        r.push_back({ "Starlight", std::format("{}   RT {}", rt::soak::PluginVersion(), state) });
        r.push_back({ "Quality", std::format("reflections {}, shadows {}", QualityName(g_appliedRefl), QualityName(g_appliedShadow)) });
        const int fg = rt::FrameGenMode();
        r.push_back({ "FPS", fps > 0.0 ? std::format("{:.0f} rendered ({:.1f} ms per frame){}", fps, 1000.0 / fps,
                                                     fg == 1 ? ", Frame Generation on: about twice that shown" : "")
                                       : std::string("measuring...") });
        std::uint64_t used = 0, budget = 0;
        if (rt::VramInfo(GetEngineDevice(), used, budget) && budget)
            r.push_back({ "VRAM", std::format("{:.0f} of {:.0f} MB ({:.0f}%)", used / 1048576.0, budget / 1048576.0, 100.0 * used / budget) });
        PROCESS_MEMORY_COUNTERS_EX pmc{};
        pmc.cb = sizeof(pmc);
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
            r.push_back({ "RAM", std::format("{:.2f} GB in use by the game ({:.2f} GB committed)", pmc.WorkingSetSize / 1073741824.0, pmc.PrivateUsage / 1073741824.0) });
        {
            static const char* const kNames[] = { "BLAS", "TLAS", "sun", "soft", "reflections", "GI", "lamps", "glass", "capture", "RR guides", "RT AO" };
            double total = 0;
            std::string parts;
            for (std::uint32_t c = 0; c < rt::soak::kGpuChannels; ++c) {
                const double ms = rt::soak::GpuMsRecent(static_cast<rt::soak::GpuChannel>(c));
                if (ms <= 0.005) continue;
                total += ms;
                parts += std::format("{}{} {:.2f}", parts.empty() ? "" : ", ", kNames[c], ms);
            }
            r.push_back({ "RT GPU time", total > 0 ? std::format("{:.2f} ms: {}", total, parts) : std::string("no RT passes timed yet ([Debug] bProfiler=1)") });
        }
        r.push_back({ "DLSS", std::format("{}; Ray Reconstruction {}; Frame Generation {}", rt::DlssRunning() ? "running" : "not running",
            rt::RayReconstructionRunning() ? "running" : rt::RrPaused() ? "paused" : "not running",
            fg == 1 ? "on" : fg == 2 ? "auto" : fg == 0 ? "off" : "unknown (never switched on)") });
        r.push_back({ "Effects", std::format("reflections {} | GI {} | lamps {} | sun {} | thin glass {}", rt::ReflectionDebugName(rt::ReflectionDebugMode()),
            rt::GiModeName(rt::GiMode()), rt::DirectLightsMode() ? "RT" : "game", rt::CurrentSunMode() ? "RT" : "game",
            rt::ThinGlassMode() == 0 ? "off" : rt::ThinGlassMode() == 1 ? "on" : "debug") });
        const auto s = rt::soak::GetSummary();
        if (s.on) {
            r.push_back({ "Scene", std::format("{} objects ({} within 50 m), {} BLAS ({:.0f} MB, {} queued)", s.scene.instances, s.scene.near50,
                s.scene.blasLive, s.scene.blasBytes / 1048576.0, s.scene.blasQueued) });
            r.push_back({ "Characters", std::format("{} of {} shadow slots used, {} nearby{}", s.charActive, s.charSlots, s.charCands,
                s.charOver ? std::format(", {} without a shadow", s.charOver) : std::string()) });
            if (!s.place.empty()) r.push_back({ "Place", s.place });  // 0.5.208
            r.push_back({ "Soak monitor", std::format("recording: {} shadow pops, {} flickers, {} shimmer; {} reflection/GI/lamp jumps; {} character copy problems; "
                                                      "{} hitches; {} auto probes; {} pictures ({})", s.pops, s.flickers, s.shimmers, s.lightEvents, s.charAnomalies,
                s.hitches, s.probes, s.pictures, s.file) });
        } else {
            r.push_back({ "Soak monitor", "off ([Soak] bSoakMonitor=1 turns on pop/flicker detection and scene numbers)" });
        }
        return r;
    }

    std::vector<rt::overlay::Row> OverlayKeys()
    {
        using Row = rt::overlay::Row;
        std::vector<Row> r;
        auto head = [&](const char* t) { r.push_back({ "", t, "", true }); };
        auto row = [&](std::string k, std::string what, std::string st) { r.push_back({ std::move(k), std::move(what), std::move(st), false }); };
        auto on = [](bool b) { return std::string(b ? "on" : "off"); };
        const std::string n0 = VkName(g_reflectDebugKey), n1 = VkName(g_giKey), n2 = VkName(g_rtLampKey), n3 = VkName(g_sunToggleKey),
                          n4 = VkName(g_thinGlassKey), n5 = VkName(g_localLightKey), n6 = VkName(g_thickGlassKey), n7 = VkName(g_glassSeparateKey),
                          n8 = VkName(g_glassReflKey), n9 = VkName(g_sharpGlassKey), nd = VkName(g_probeKey), nf = VkName(g_masterKey),
                          no = VkName(g_overlaySettings.key);
        head("Everything");
        row(nf, "All RT effects on / off", (g_masterOff.load() || g_baselineOff.load()) ? "OFF (game look)" : "ON");
        row("Ctrl+" + nf, "Wipe and rebuild the RT scene (also done after loads)", "press to reset");
        row(no, "This overlay: show / hide (Ctrl = next page)", "shown");
        row(nd, "Probe: log what is under the crosshair", "press to capture");
        row("Alt+" + nd, "Mark: the last 10 s into the soak log", rt::soak::Enabled() ? "soak monitor recording" : "character events only (soak off)");
        head("Reflections");
        row(n0, "RT reflections on / off", rt::ReflectionDebugName(rt::ReflectionDebugMode()));
        row(n5, "DLSS Ray Reconstruction on / off", rt::RrPaused() ? "off (plain DLSS)" : (rt::RayReconstructionRunning() ? "on (running)" : "on (not running now)"));
        row(n8, "Reflection amount", "press to step");
        head("Light and shadows");
        row(n1, "Bounce lighting (GI) on / off", rt::GiModeName(rt::GiMode()));
        row(n2, "Lamps: ray traced / the game's own", rt::DirectLightsMode() ? "ray traced" : "game's own");
        row(n3, "RT sun shadows on / off", rt::CurrentSunMode() ? "on" : "off (game shadows)");
        row(VkName(g_aoKey), "RT ambient occlusion on / off", on(g_menuEffectOn[kMeAo].load()));
        head("Glass, water, quality");
        row(n4, "RT reflections on thin glass on / off", rt::ThinGlassMode() == 0 ? "off" : "on");
        row(n6, "Water reflections on / off", on(g_menuEffectOn[kMeWater].load()));
        row(n7, "Glass refraction", "press to step");
        row(n9, "Ray Tracing Quality", QualityName(g_appliedRefl));
        if (g_showcase) {  // 0.109.0
            head("Showcase: ray tracing off / on in one picture");
            row("Numpad 1 / 2 / 0", "Left and right / sweep across / end", rt::compare::ModeName(rt::compare::CurrentMode()));
            row("Numpad / and *", "Swap sides, hold still", "-");
            row("Numpad + and -", "Faster / slower", "-");
        }
        if (g_devCopy) {  // 0.107.2: the only developer keys left
            head("Developer keys");
            row("Ctrl+Alt+Numpad 1 / 2 / 0", "RT off and on in one picture: split / sweep / end", rt::compare::ModeName(rt::compare::CurrentMode()));
            row("Ctrl+Alt+Numpad / * + -", "...swap sides, hold still, faster, slower", "-");
            row("Ctrl+" + n5, "View: bounce light alone", rt::GiMode() == 2 ? "on" : "-");
            row("Ctrl+" + n6, "Views: lamp tests", "press to step");
            row("Alt+" + n0, "View: where reflections come from", Last("Reflection source view", "off"));
            row("Alt+" + n6, "People left out of RT", (rt::SceneLeaveOut() & 1u) ? "LEFT OUT" : "in");
            row("Alt+Page Up / Down", "Camera track: record / play", "-");
            row("F6", "Slowdown test", "-");
        }
        return r;
    }

    // 0.5.157: every game start overwrites "Starlight.log", so the previous run's log is moved to
    // Logs\Starlight Logs\Starlight <end time>.log first. The newest 30 are kept. Runs before the logger opens.
    void ArchivePreviousLog()
    {
        std::error_code ec;
        const auto dir = SFSE::log::log_directory();
        if (!dir) return;
        const auto log = *dir / L"Starlight.log";
        if (!std::filesystem::exists(log, ec) || std::filesystem::file_size(log, ec) == 0) return;
        const auto archive = *dir / L"Starlight Logs";
        std::filesystem::create_directories(archive, ec);
        HANDLE h = CreateFileW(log.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        FILETIME ft{};
        SYSTEMTIME st{};
        if (h == INVALID_HANDLE_VALUE) return;
        const bool got = GetFileTime(h, nullptr, nullptr, &ft) != 0;
        CloseHandle(h);
        FILETIME local{};
        if (!got || !FileTimeToLocalFileTime(&ft, &local) || !FileTimeToSystemTime(&local, &st)) GetLocalTime(&st);
        const auto name = std::format(L"Starlight {:04}-{:02}-{:02} {:02}.{:02}.{:02}.log", st.wYear, st.wMonth, st.wDay, st.wHour,
            st.wMinute, st.wSecond);
        std::filesystem::rename(log, archive / name, ec);
        if (ec) return;
        std::vector<std::filesystem::path> logs;
        for (const auto& e : std::filesystem::directory_iterator(archive, ec))
            if (e.is_regular_file() && e.path().extension() == L".log" && e.path().filename().wstring().starts_with(L"Starlight "))
                logs.push_back(e.path());  // 0.5.207: only the plugin's own logs (it deleted soak logs, which sort first)
        std::sort(logs.begin(), logs.end());  // the names sort by time
        for (std::size_t i = 0; i + 5 < logs.size(); ++i) std::filesystem::remove(logs[i], ec);  // 0.44.6: the last 5 runs (was 30)
    }
}

SFSE_PLUGIN_LOAD(const SFSE::LoadInterface* sfse)
{
    if (!sfse || sfse->RuntimeVersion() != kSupportedRuntime) {
        return false;
    }
    ArchivePreviousLog();  // 0.5.157
    SFSE::Init(sfse);
    REX::INFO("Starlight: loading");
    LoadSettingsAndTools();  // must run before the game creates its D3D12 device
    if (g_showcase || g_devCopy) rt::SetSpareDescriptors(256 + 64 * 1024);  // 0.108.0: live comparison
    rt::InstallDeviceCreationHook();  // likewise: catches every descriptor the engine writes from startup
    // 0.4.11: Streamline hooks; 0.5.0: + DLSS Ray Reconstruction ([RT] bDLSSRayReconstruction)
    rt::InstallStreamlineLogging(GetPrivateProfileIntW(L"RT", L"bDLSSRayReconstruction", 0,
        (PluginDirectory() / L"Starlight.ini").wstring().c_str()) != 0);
    rt::SetRrRaw(static_cast<int>(GetPrivateProfileIntW(L"RT", L"bRRRawMode", 2, (PluginDirectory() / L"Starlight.ini").wstring().c_str())));  // 0.5.7; 0.5.149: 0/1/2
    rt::SetColorBeforeTransparency(GetPrivateProfileIntW(L"RT", L"bRRColorBeforeTransparency", 0,
        (PluginDirectory() / L"Starlight.ini").wstring().c_str()) != 0);  // 0.5.23
    InstallPassHooks();
    InstallSssHooks();  // 0.89.0
    // 0.5.20: look up the Gameplay Options globals on the main thread once the game's data is loaded.
    if (const auto* messaging = SFSE::GetMessagingInterface()) {
        messaging->RegisterListener([](SFSE::MessagingInterface::Message* msg) {
            if (msg && msg->type == SFSE::MessagingInterface::kPostLoad) rt::osf::Init();  // 0.6.125
            if (msg && msg->type == SFSE::MessagingInterface::kPostDataLoad) LookupGameOptionsMainThread();
        });
    }
    return true;
}

namespace rt
{
    bool VerboseLog() { return g_verboseLog; }  // 0.5.174
}
