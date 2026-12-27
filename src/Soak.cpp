// 0.5.205: see Soak.h. 0.5.208: one detector for every watched image (sun shadow, reflections, GI, lamps) with camera-turn
// compensation, event pictures, character copy sizes, place and menu state, plugin CPU time and a settings snapshot.

#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers

#include "Soak.h"
#include "MemTrack.h"  // 0.33.0
#include "DeviceHooks.h"  // 0.81.3: VramPlacement
#include "Report.h"
#include "Blas.h"
#include "Reflections.h"
#include "RtShadows.h"
#include "StreamlineHooks.h"
#include "Overlay.h"  // 0.5.206

#include <Windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include "GpuStats.h"  // 0.81.3: clocks and power in the heartbeat (needs Windows.h)

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <format>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace rt::soak
{
    namespace
    {
        constexpr int kTiles = kTilesX * kTilesY;
        constexpr std::uint64_t kThumbLag = 1;  // thumbnails are captured after DeferredComposite counts the frame
        using Clock = std::chrono::steady_clock;

        Settings              g_set;
        std::wstring          g_ini;
        std::atomic<bool>     g_on{ false };
        std::atomic<double>   g_gpuRecent[kGpuChannels]{};  // 0.5.206: smoothed, kept with the monitor off too (overlay)
        std::uint64_t         g_hitchesTotal = 0;
        std::string           g_fileName;
        std::filesystem::path g_picDir;
        std::mutex            g_fileLock;
        std::FILE*            g_file = nullptr;
        Clock::time_point     g_start;
        std::atomic<std::uint64_t> g_frame{ 0 };
        LARGE_INTEGER         g_qpf{};

        std::mutex            g_lock;  // everything below; never held while calling into another module

        // ---- event memory for marks ----
        struct Kept { Clock::time_point at; std::string line; };
        std::deque<Kept> g_kept;

        // ---- frame timing ----
        LARGE_INTEGER g_lastQpc{};
        std::deque<double> g_recentMs;
        double g_winSum = 0, g_winMax = 0;
        std::uint32_t g_winN = 0;
        std::vector<double> g_winAll;
        Clock::time_point g_lastHb;
        bool g_hbNow = false;
        std::uint64_t g_hbIndex = 0;

        // ---- counters ----
        std::uint32_t g_count[kCounterCount]{};
        std::uint64_t g_countTotal[kCounterCount]{};
        struct FrameNote
        {
            std::uint64_t frame = 0;
            std::uint32_t charEvents = 0, blasBuilds = 0;
            std::uint32_t gained = 0, lost = 0, reshaped = 0, unusable = 0;
            float         nearGain = 1e9f, nearLoss = 1e9f, nearReshape = 1e9f;
            float         cpu[kCpuSections]{};  // 0.5.208
        };
        std::array<FrameNote, 256> g_frameNotes{};
        FrameNote& Note(std::uint64_t f)
        {
            FrameNote& n = g_frameNotes[f % g_frameNotes.size()];
            if (n.frame != f) n = FrameNote{ f };
            return n;
        }
        std::uint32_t g_charCands = 0, g_charActive = 0, g_charSlots = 0, g_charOver = 0, g_charOverMax = 0;

        // ---- GPU and CPU time ----
        double g_gpuSum[kGpuChannels]{};
        std::uint32_t g_gpuN[kGpuChannels]{};
        double g_partSum[kSceneParts]{};  // 0.69.0
        std::uint32_t g_partN[kSceneParts]{};
        const char* const kGpuNames[kGpuChannels] = { "blas", "tlas", "sun", "soft", "refl", "gi", "lamps", "glass", "capture", "guides", "ao" };
        double g_cpuSum[kCpuSections]{};
        double g_cpuFrameMax = 0;
        const char* const kCpuNames[kCpuSections] = { "scene", "skin", "tlas", "sun", "refl", "gi", "lamps", "glass", "soak" };

        // ---- camera ----
        struct Cam
        {
            std::uint64_t frame = ~0ull;
            float pos[3]{}, right[3]{}, up[3]{}, fwdRow[3]{}, fwd[3]{};
            float inv[9]{};
            bool  invOk = false;
        };
        std::array<Cam, 64> g_cams{};
        Cam g_camNow{};
        float g_camPrevPos[3]{};
        bool g_camHavePrev = false;
        double g_camDist = 0;
        const Cam* FindCam(std::uint64_t f)
        {
            const Cam& c = g_cams[f % g_cams.size()];
            return c.frame == f ? &c : nullptr;
        }

        // ---- scene ----
        SceneStats g_scene{};
        std::uint64_t g_lastBuilt = 0;
        bool g_haveScene = false;

        // ---- journal ----
        struct FrameChanges { std::uint64_t frame = ~0ull; std::vector<Change> c; std::uint32_t total = 0; };
        std::array<FrameChanges, 64> g_changes{};
        std::uint32_t g_changeTotals[kChangeKinds]{};
        std::uint32_t g_changeLines = 0, g_changeLinesDropped = 0;
        struct ChurnKey
        {
            std::uint32_t kind, family, material, oldMask, newMask, oldGroup, newGroup, why;
            auto operator<=>(const ChurnKey&) const = default;
        };
        struct ChurnVal { std::uint32_t n = 0; std::uint32_t record = 0; float dist = 0, radius = 0; std::map<std::uint32_t, std::uint32_t> records; };
        std::map<ChurnKey, ChurnVal> g_churn;
        std::uint32_t g_churnEntries = 0;
        const char* WhyName(std::uint32_t w)
        {
            switch (w) {
            case 0: return "in";
            case 1: return "bad record";
            case 3: return "no BLAS yet";
            case 4: return "too big";
            case 5: return "past cull distance";
            case 6: return "too small on screen";
            case 7: return "size jumped, kept out";  // 0.87.3
            default: return "?";
            }
        }

        // ---- game state ----
        bool g_loading = false;
        Clock::time_point g_loadEnd{};
        bool g_menuOpen = false, g_focus = true;
        // 0.33.0: freeze watchdog and photo mode
        std::atomic<std::uint64_t> g_lastTickMs{ 0 };
        std::atomic<bool>          g_tickFocus{ true };
        Clock::time_point          g_lastVmem{}, g_lastPhotoPic{};
        std::uint64_t              g_lastVram = 0;  // 0.35.0: for the STATE line
        std::string g_place, g_menus;
        bool Quiet(Clock::time_point now)  // loading, just after, a menu, or the game not in front: changes are expected
        {
            return g_loading || now - g_loadEnd < std::chrono::seconds(4) || g_menuOpen || !g_focus;
        }

        // ---- the watchers ----
        enum Chan { kChShadow = 0, kChRefl, kChGi, kChLamp, kChans };
        struct ChanFrame
        {
            std::uint64_t frame = 0;
            int w = 0, h = 0;
            std::vector<float> img;
            std::array<float, kTiles> d{};
            std::array<bool, kTiles> ok{};
            float global = 0, turn = 0, move = 0;
            bool still = false;
        };
        struct Channel
        {
            const char* name;
            const char* popTag;
            const char* flickTag;
            bool        log;  // light: compare in stops
            std::deque<ChanFrame> hist;
            std::array<std::deque<Clock::time_point>, kTiles> flicks;
            Clock::time_point lastShimmer{}, detailSecond{};
            std::uint32_t detailThisSecond = 0;
            std::uint32_t pops = 0, flickers = 0, shimmers = 0, seen = 0, still = 0;  // this heartbeat
            std::uint64_t popsTotal = 0, flickersTotal = 0, shimmersTotal = 0;
        };
        Channel g_ch[kChans] = {
            { "sun shadow", "POP", "FLICKER", false },
            { "RT reflections", "RPOP", "RFLICK", true },
            { "GI", "GIPOP", "GIFLICK", true },
            { "lamp lighting", "LPOP", "LFLICK", true },
        };
        std::uint32_t g_eventId = 0;
        Clock::time_point g_lastAutoProbe{};

        // ---- thumbnails and pictures ----
        struct Thumb { std::uint64_t frame = ~0ull; int w = 0, h = 0; std::vector<std::uint32_t> fin; };
        std::array<Thumb, 48> g_thumbs{};
        std::uint64_t g_newestThumb = 0;
        int g_srcW = 0, g_srcH = 0;
        struct Pic
        {
            std::uint32_t id = 0;
            std::string   tag;
            std::uint64_t f[3]{};
            float         u0 = 0, v0 = 0, u1 = 0, v1 = 0;
            bool          box = false;
            Clock::time_point made{};
        };
        std::deque<Pic> g_pics;
        Clock::time_point g_lastPic{};
        std::uint32_t g_picCount = 0, g_picsWindow = 0;

        // ---- characters ----
        struct CharSize { float typical = 0; std::uint32_t n = 0; std::uint64_t lastFrame = 0; Clock::time_point lastEvent{}; };
        std::map<std::uint64_t, CharSize> g_charSizes;
        struct CharHist { std::uint64_t frame = 0; std::uint32_t kind = 0, oldMesh = 0, newMesh = 0; };
        std::map<std::uint32_t, CharHist> g_charHist;  // 0.5.210: the last slot event per character instance
        std::uint32_t g_charAnomWindow = 0;
        std::uint64_t g_charAnomTotal = 0;
        std::uint32_t g_charEventsThisSecond = 0;
        Clock::time_point g_charEventSecond{};

        // ---- probes ----
        std::deque<ProbeRequest> g_probeQueue;
        Clock::time_point g_lastSweep{};
        Clock::time_point g_lastSlowSweep{};  // 0.85.0
        std::atomic<bool> g_slowSweep{ false };  // 0.85.0: a ray pass just turned slow: sweep the screen now
        std::uint32_t g_autoProbes = 0;

        std::string Stamp()
        {
            SYSTEMTIME st{};
            GetLocalTime(&st);
            const double t = std::chrono::duration<double>(Clock::now() - g_start).count();
            return std::format("{:02}:{:02}:{:02}.{:03} | {:9.3f} | {:8}", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, t, g_frame.load());
        }

        void Write(std::string_view tag, std::string_view text)
        {
            const std::string line = std::format("{} | {:<7} | {}\n", Stamp(), tag, text);
            if (tag != "HB" && tag != "CHANGE" && tag != "VMEM" && tag != "SUSPECT" && tag != "START" && tag != "KEY" && tag != "SETTINGS" && tag != "CHURN" &&
                !(tag == "PROBE" && text.find("(sweep)") != std::string_view::npos) &&
                !(tag == "SWEEP" && text.find("IN FRONT of it ->") == std::string_view::npos))
                overlay::Notify(tag, text);
            std::lock_guard lock(g_fileLock);
            if (!g_file) return;
            std::fwrite(line.data(), 1, line.size(), g_file);
            std::fflush(g_file);
        }

        void Keep(std::string_view tag, std::string_view text)  // caller holds g_lock
        {
            const auto now = Clock::now();
            g_kept.push_back({ now, std::format("{} {}", tag, text) });
            while (!g_kept.empty() && (now - g_kept.front().at > std::chrono::seconds(20) || g_kept.size() > 400)) g_kept.pop_front();
        }

        std::string DllVersion()
        {
            HMODULE self = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(&DllVersion), &self)) return "?";
            wchar_t path[MAX_PATH]{};
            if (!GetModuleFileNameW(self, path, MAX_PATH)) return "?";
            DWORD handle = 0;
            const DWORD size = GetFileVersionInfoSizeW(path, &handle);
            if (!size) return "?";
            std::vector<std::uint8_t> data(size);
            if (!GetFileVersionInfoW(path, 0, size, data.data())) return "?";
            VS_FIXEDFILEINFO* info = nullptr;
            UINT len = 0;
            if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &len) || !info) return "?";
            return std::format("{}.{}.{}", HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS), HIWORD(info->dwFileVersionLS));
        }

        float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

        // ---- camera math: screen point <-> view direction ----
        void Dir(const Cam& c, float u, float v, float out[3])
        {
            const float x = u * 2.0f - 1.0f, y = 1.0f - v * 2.0f;
            for (int i = 0; i < 3; ++i) out[i] = x * c.right[i] + y * c.up[i] + c.fwdRow[i];
        }
        bool Project(const Cam& c, const float d[3], float& u, float& v)
        {
            const float* m = c.inv;
            const float x = m[0] * d[0] + m[1] * d[1] + m[2] * d[2];
            const float y = m[3] * d[0] + m[4] * d[1] + m[5] * d[2];
            const float s = m[6] * d[0] + m[7] * d[1] + m[8] * d[2];
            if (!(s > 1e-6f)) return false;
            u = (x / s + 1.0f) * 0.5f;
            v = (1.0f - y / s) * 0.5f;
            return u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f;
        }
        bool Invert(const float r[3], const float up[3], const float f[3], float out[9])
        {
            // columns r, up, f; out = inverse (rows)
            const float a = r[0], b = up[0], c = f[0], d = r[1], e = up[1], g = f[1], h = r[2], i = up[2], k = f[2];
            const float A = e * k - g * i, B = -(d * k - g * h), C = d * i - e * h;
            const float det = a * A + b * B + c * C;
            if (std::abs(det) < 1e-12f) return false;
            const float s = 1.0f / det;
            out[0] = A * s; out[1] = -(b * k - c * i) * s; out[2] = (b * g - c * e) * s;
            out[3] = B * s; out[4] = (a * k - c * h) * s;  out[5] = -(a * g - c * d) * s;
            out[6] = C * s; out[7] = -(a * i - b * h) * s; out[8] = (a * e - b * d) * s;
            return true;
        }

        bool Visible(const Change& c, const Cam* cam)
        {
            if (c.radius < 0.25f) return false;
            if (c.dist - c.radius < 6.0f) return true;
            if (!cam) return c.dist < 30.0f;
            const float len = std::sqrt(Dot(c.rel, c.rel));
            if (len < 1e-3f) return true;
            return Dot(c.rel, cam->fwd) / len > 0.34f || c.dist < 15.0f;
        }

        std::string Describe(const Change& c)
        {
            std::string what;
            switch (c.kind) {
            case kAppear: what = std::format("joined the RT scene (was out: {})", WhyName(c.prevWhy)); break;
            case kVanish: what = std::format("left the RT scene ({})", WhyName(c.why)); break;
            case kMesh:   what = std::format("switched mesh {} -> {}", c.oldMesh - 1, c.newMesh - 1); break;
            case kMask:   what = std::format("ray mask {:#04x} -> {:#04x}", c.oldMask, c.newMask); break;
            case kGroup:  what = std::format("hit group {} -> {}", c.oldGroup, c.newGroup); break;
            default:      what = "changed"; break;
            }
            // 0.35.3: family 12 records also say the mesh's triangles and vertices (the flipping small water patches: what are they?)
            std::string shape;
            if (c.family == 12) {
                std::uint32_t tris = 0, verts = 0;
                if (MeshShape((c.newMesh ? c.newMesh : c.oldMesh) - 1, tris, verts)) shape = std::format(", {} tris {} vertices", tris, verts);
            }
            return std::format("record {} (family {}, material {}, mesh {}{}, ~{:.1f} m across) {:.1f} m away at ({:+.1f}, {:+.1f}, {:+.1f}) from the camera: {}",
                c.record, c.family, c.material, (c.newMesh ? c.newMesh : c.oldMesh) - 1, shape, c.radius * 2.0f, c.dist, c.rel[0], c.rel[1], c.rel[2], what);
        }

        std::string MaskName(std::uint32_t m)
        {
            switch (m) {
            case 0x01: return "solid";
            case 0x02: return "glass";
            case 0x03: return "drawn-solid glass";
            case 0x04: return "effect";
            case 0x08: return "screen";
            case 0x10: return "hidden (phantom/glow card)";
            case 0x20: return "window";
            case 0x40: return "water";
            case 0x80: return "hidden giant (sun only, 0.6.29)";
            default: return std::format("{:#x}", m);
            }
        }

        void WriteChurn()  // caller holds g_lock
        {
            if (g_churn.empty()) return;
            std::vector<std::pair<ChurnKey, const ChurnVal*>> v;
            for (const auto& [k, val] : g_churn) v.push_back({ k, &val });
            std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second->n > b.second->n; });
            std::string text = std::format("last 5 s: {} listed scene changes within 60 m;", g_churnEntries);
            int shown = 0;
            for (const auto& [k, val] : v) {
                if (++shown > 6) break;
                std::string what;
                switch (k.kind) {
                case kAppear: what = std::format("joined (was out: {})", WhyName(k.why)); break;
                case kVanish: what = std::format("left ({})", WhyName(k.why)); break;
                case kMesh:   what = "switched mesh"; break;
                case kMask:   what = std::format("ray mask {} -> {}", MaskName(k.oldMask), MaskName(k.newMask)); break;
                case kGroup:  what = std::format("hit group {} -> {}", k.oldGroup, k.newGroup); break;
                default:      what = "?"; break;
                }
                std::uint32_t topRec = 0, topN = 0;
                for (const auto& [r, n] : val->records) if (n > topN) { topN = n; topRec = r; }
                text += std::format(" | {} x family {} material {}: {} ({} object(s), most: record {} x{}; e.g. {:.1f} m away, ~{:.2f} m across)",
                    val->n, k.family, k.material, what, val->records.size(), topRec, topN, val->dist, val->radius * 2.0f);
            }
            Write("CHURN", text);
            g_churn.clear();
            g_churnEntries = 0;
        }

        std::string CharContext(std::uint64_t k)  // caller holds g_lock
        {
            std::uint32_t g = 0, l = 0, r = 0, u = 0;
            float ng = 1e9f, nl = 1e9f, nr = 1e9f;
            for (std::uint64_t f = k - 3; f <= k; ++f) {
                const FrameNote& n = g_frameNotes[f % g_frameNotes.size()];
                if (n.frame != f) continue;
                g += n.gained; l += n.lost; r += n.reshaped; u += n.unusable;
                ng = (std::min)(ng, n.nearGain); nl = (std::min)(nl, n.nearLoss); nr = (std::min)(nr, n.nearReshape);
            }
            auto d = [](float x) { return x < 1e8f ? std::format(" (nearest {:.1f} m)", x) : std::string(); };
            return std::format("characters: {} got a shadow copy{}, {} lost one{}, {} changed mesh{}, {} unusable; {} of {} slots, {} nearby",
                g, d(ng), l, d(nl), r, d(nr), u, g_charActive, g_charSlots, g_charCands);
        }

        // ---------------- pictures ----------------
        std::uint32_t g_crcTable[256];
        bool g_crcReady = false;
        std::uint32_t Crc(const std::uint8_t* p, std::size_t n, std::uint32_t c = 0xFFFFFFFFu)
        {
            if (!g_crcReady) {
                for (std::uint32_t i = 0; i < 256; ++i) {
                    std::uint32_t x = i;
                    for (int k = 0; k < 8; ++k) x = (x & 1u) ? 0xEDB88320u ^ (x >> 1) : x >> 1;
                    g_crcTable[i] = x;
                }
                g_crcReady = true;
            }
            for (std::size_t i = 0; i < n; ++i) c = g_crcTable[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
            return c;
        }
        void Be32(std::vector<std::uint8_t>& v, std::uint32_t x)
        {
            v.push_back(static_cast<std::uint8_t>(x >> 24)); v.push_back(static_cast<std::uint8_t>(x >> 16));
            v.push_back(static_cast<std::uint8_t>(x >> 8)); v.push_back(static_cast<std::uint8_t>(x));
        }
        void Chunk(std::vector<std::uint8_t>& out, const char* type, const std::vector<std::uint8_t>& data)
        {
            Be32(out, static_cast<std::uint32_t>(data.size()));
            const std::size_t start = out.size();
            out.insert(out.end(), type, type + 4);
            out.insert(out.end(), data.begin(), data.end());
            Be32(out, Crc(out.data() + start, out.size() - start) ^ 0xFFFFFFFFu);
        }
        // A PNG with uncompressed (stored) deflate blocks: no zlib needed.
        bool WritePng(const std::filesystem::path& path, int w, int h, const std::vector<std::uint8_t>& rgb)
        {
            std::vector<std::uint8_t> raw;
            raw.reserve(static_cast<std::size_t>(w * 3 + 1) * h);
            for (int y = 0; y < h; ++y) {
                raw.push_back(0);
                raw.insert(raw.end(), rgb.begin() + static_cast<std::ptrdiff_t>(y) * w * 3, rgb.begin() + static_cast<std::ptrdiff_t>(y + 1) * w * 3);
            }
            std::vector<std::uint8_t> z{ 0x78, 0x01 };
            std::uint32_t a = 1, b = 0;
            for (std::uint8_t x : raw) { a = (a + x) % 65521u; b = (b + a) % 65521u; }
            for (std::size_t pos = 0; pos < raw.size() || pos == 0;) {
                const std::size_t n = (std::min)(raw.size() - pos, static_cast<std::size_t>(65535));
                const bool last = pos + n >= raw.size();
                z.push_back(last ? 1 : 0);
                z.push_back(static_cast<std::uint8_t>(n)); z.push_back(static_cast<std::uint8_t>(n >> 8));
                z.push_back(static_cast<std::uint8_t>(~n)); z.push_back(static_cast<std::uint8_t>((~n) >> 8));
                z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos), raw.begin() + static_cast<std::ptrdiff_t>(pos + n));
                pos += n;
                if (last) break;
            }
            Be32(z, (b << 16) | a);
            std::vector<std::uint8_t> out{ 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
            std::vector<std::uint8_t> ihdr;
            Be32(ihdr, static_cast<std::uint32_t>(w));
            Be32(ihdr, static_cast<std::uint32_t>(h));
            ihdr.insert(ihdr.end(), { 8, 2, 0, 0, 0 });
            Chunk(out, "IHDR", ihdr);
            Chunk(out, "IDAT", z);
            Chunk(out, "IEND", {});
            std::FILE* f = _wfopen(path.c_str(), L"wb");
            if (!f) return false;
            const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
            std::fclose(f);
            return ok;
        }

        float Small(std::uint32_t v, int mant)  // unsigned small float with 5 exponent bits and `mant` mantissa bits
        {
            const std::uint32_t e = v >> mant, m = v & ((1u << mant) - 1u);
            if (e == 0) return std::ldexp(static_cast<float>(m) / (1u << mant), -14);
            if (e == 31) return 65504.0f;
            return std::ldexp(1.0f + static_cast<float>(m) / (1u << mant), static_cast<int>(e) - 15);
        }
        void Rgb(std::uint32_t v, float c[3]) { c[0] = Small(v & 0x7FFu, 6); c[1] = Small((v >> 11) & 0x7FFu, 6); c[2] = Small((v >> 22) & 0x3FFu, 5); }
        float Half(std::uint32_t h)
        {
            const float f = Small(h & 0x7FFFu, 10);
            return (h & 0x8000u) ? -f : f;
        }

        const Thumb* FindThumb(std::uint64_t f)
        {
            const Thumb& t = g_thumbs[f % g_thumbs.size()];
            return t.frame == f ? &t : nullptr;
        }

        // The three frames side by side (before, at, after), tonemapped from the middle one; the event area boxed in red.
        // 0.25.3: runs on its own thread, on copies of the frames. Done under g_lock it stalled the render threads ~11 ms.
        void WritePicture(const Pic& p, const std::array<Thumb, 3>& frames, const std::filesystem::path& dir)
        {
            static std::mutex oneAtATime;  // WritePng's CRC table is built on first use
            std::lock_guard writing(oneAtATime);
            const Thumb* t[3] = {};
            for (int k = 0; k < 3; ++k) t[k] = frames[k].fin.empty() ? nullptr : &frames[k];
            const Thumb* any = t[1] ? t[1] : t[0] ? t[0] : t[2];
            if (!any) return;
            const int w = any->w, h = any->h, gap = 4, W = w * 3 + gap * 2;
            double logSum = 0;
            std::size_t n = 0;
            for (std::uint32_t v : any->fin) {
                float c[3];
                Rgb(v, c);
                logSum += std::log(1e-4 + 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]);
                ++n;
            }
            const float key = n ? static_cast<float>(0.18 / std::exp(logSum / n)) : 1.0f;
            std::vector<std::uint8_t> rgb(static_cast<std::size_t>(W) * h * 3, 24);
            for (int k = 0; k < 3; ++k) {
                if (!t[k] || t[k]->w != w || t[k]->h != h) continue;
                const int ox = k * (w + gap);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) {
                        float c[3];
                        Rgb(t[k]->fin[static_cast<std::size_t>(y) * w + x], c);
                        std::uint8_t* o = &rgb[(static_cast<std::size_t>(y) * W + ox + x) * 3];
                        for (int i = 0; i < 3; ++i) {
                            const float m = c[i] * key;
                            o[i] = static_cast<std::uint8_t>(std::clamp(std::pow(m / (1.0f + m), 1.0f / 2.2f) * 255.0f, 0.0f, 255.0f));
                        }
                    }
                if (p.box) {
                    const int x0 = std::clamp(static_cast<int>(p.u0 * w) - 2, 0, w - 1), x1 = std::clamp(static_cast<int>(p.u1 * w) + 1, 0, w - 1);
                    const int y0 = std::clamp(static_cast<int>(p.v0 * h) - 2, 0, h - 1), y1 = std::clamp(static_cast<int>(p.v1 * h) + 1, 0, h - 1);
                    auto put = [&](int x, int y) {
                        std::uint8_t* o = &rgb[(static_cast<std::size_t>(y) * W + ox + x) * 3];
                        o[0] = 255; o[1] = 40; o[2] = 40;
                    };
                    for (int x = x0; x <= x1; ++x) { put(x, y0); put(x, y1); }
                    for (int y = y0; y <= y1; ++y) { put(x0, y); put(x1, y); }
                }
            }
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            SYSTEMTIME st{};
            GetLocalTime(&st);
            const auto file = dir / std::format(L"{:05} {} {:02}.{:02}.{:02}.png", p.id, std::wstring(p.tag.begin(), p.tag.end()), st.wHour, st.wMinute, st.wSecond);
            if (!WritePng(file, W, h, rgb)) return;
            Write("PICTURE", std::format("#{} {}: {} (frames {} / {} / {}: before, at, after{})", p.id, p.tag,
                dir.filename().string() + "\\" + file.filename().string(), p.f[0], p.f[1], p.f[2], p.box ? "; the area is boxed in red" : ""));
        }

        void MakePicture(const Pic& p)  // caller holds g_lock
        {
            std::array<Thumb, 3> frames;
            bool any = false;
            for (int k = 0; k < 3; ++k)
                if (const Thumb* t = FindThumb(p.f[k])) { frames[k] = *t; any = true; }
            if (!any) return;
            ++g_picCount;
            ++g_picsWindow;
            std::thread([p, frames = std::move(frames), dir = g_picDir] { WritePicture(p, frames, dir); }).detach();
        }

        void PumpPictures()  // caller holds g_lock
        {
            const auto now = Clock::now();
            while (!g_pics.empty()) {
                const Pic& p = g_pics.front();
                // wait for the "after" frame; after 3 s (RT paused, menus) make it from whatever frames are there
                if (g_newestThumb < p.f[2] && now - p.made < std::chrono::seconds(3)) break;
                MakePicture(p);
                g_pics.pop_front();
            }
        }

        void RequestPicture(std::uint32_t id, std::string_view tag, std::uint64_t thumbFrame, float u0, float v0, float u1, float v1, bool box, bool force)
        {  // caller holds g_lock
            if (g_set.pictureGapSeconds < 0 || g_picCount >= static_cast<std::uint32_t>((std::max)(g_set.maxPictures, 0))) return;
            const auto now = Clock::now();
            if (!force && now - g_lastPic < std::chrono::seconds(g_set.pictureGapSeconds)) return;
            if (g_pics.size() >= 6) return;
            g_lastPic = now;
            Pic p;
            p.id = id;
            p.tag = std::string(tag);
            p.f[0] = thumbFrame - 1;
            p.f[1] = thumbFrame;
            p.f[2] = thumbFrame + 3;
            p.u0 = u0; p.v0 = v0; p.u1 = u1; p.v1 = v1;
            p.box = box;
            p.made = now;
            g_pics.push_back(p);
            PumpPictures();
        }

        // ---------------- the detector ----------------
        float Sample(const ChanFrame& f, float u, float v)
        {
            const int x = std::clamp(static_cast<int>(u * f.w), 0, f.w - 1), y = std::clamp(static_cast<int>(v * f.h), 0, f.h - 1);
            return f.img[static_cast<std::size_t>(y) * f.w + x];
        }

        struct Cluster { int kind = 0; int x0 = 99, y0 = 99, x1 = -1, y1 = -1, tiles = 0, peak = -1; float peakStep = 0, peakD = 0; int blink = 0; bool shimmer = false; };

        void Evaluate(int ci, Clock::time_point now)  // caller holds g_lock
        {
            Channel& ch = g_ch[ci];
            auto& H = ch.hist;
            if (H.size() < 6) return;
            const std::size_t e = H.size() - 5;
            const ChanFrame& k = H[e];
            if (!k.still || Quiet(now)) return;
            const float step = ch.log ? g_set.lightStep : g_set.popStep;
            const float back = ch.log ? 0.25f : 0.07f;
            std::array<std::int8_t, kTiles> mark{};
            std::array<std::int8_t, kTiles> blink{};
            bool found = false;
            for (int i = 0; i < kTiles; ++i) {
                if (!k.ok[i]) continue;
                const float D = k.d[i];
                if (std::abs(D) < step) continue;
                float S = D;
                bool broken = false, flick = false;
                int j = 1;
                for (; j <= 4; ++j) {
                    if (!H[e + j].ok[i]) { broken = true; break; }
                    S += H[e + j].d[i];
                    if (std::abs(S) <= back) { flick = true; break; }
                }
                if (broken) continue;
                if (flick) {
                    mark[i] = 3;
                    blink[i] = static_cast<std::int8_t>(j);
                    found = true;
                } else if ((S > 0) == (D > 0) && std::abs(S) >= 0.6f * std::abs(D)) {
                    mark[i] = D < 0 ? 1 : 2;
                    found = true;
                }
            }
            if (!found) return;
            std::array<bool, kTiles> seen{};
            std::vector<Cluster> clusters;
            for (int i = 0; i < kTiles; ++i) {
                if (!mark[i] || seen[i]) continue;
                Cluster c;
                c.kind = mark[i];
                std::vector<int> stack{ i };
                seen[i] = true;
                while (!stack.empty()) {
                    const int t = stack.back();
                    stack.pop_back();
                    const int x = t % kTilesX, y = t / kTilesX;
                    c.x0 = (std::min)(c.x0, x); c.x1 = (std::max)(c.x1, x);
                    c.y0 = (std::min)(c.y0, y); c.y1 = (std::max)(c.y1, y);
                    ++c.tiles;
                    if (std::abs(k.d[t]) > c.peakStep) { c.peakStep = std::abs(k.d[t]); c.peakD = k.d[t]; c.peak = t; }
                    c.blink = (std::max)(c.blink, static_cast<int>(blink[t]));
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int nx = x + dx, ny = y + dy;
                            if (nx < 0 || ny < 0 || nx >= kTilesX || ny >= kTilesY) continue;
                            const int n = ny * kTilesX + nx;
                            if (!seen[n] && mark[n] == c.kind) { seen[n] = true; stack.push_back(n); }
                        }
                }
                clusters.push_back(c);
            }
            for (auto& c : clusters) {
                if (c.kind != 3) continue;
                auto& q = ch.flicks[c.peak];
                q.push_back(now);
                while (!q.empty() && now - q.front() > std::chrono::seconds(2)) q.pop_front();
                c.shimmer = q.size() >= 3;
            }
            std::sort(clusters.begin(), clusters.end(), [](const Cluster& a, const Cluster& b) { return a.tiles * a.peakStep > b.tiles * b.peakStep; });
            if (now - ch.detailSecond >= std::chrono::seconds(1)) { ch.detailSecond = now; ch.detailThisSecond = 0; }

            // scene frame of this event (light channels are thumbnails, one frame later)
            const std::uint64_t sf = ci == kChShadow ? k.frame : k.frame - kThumbLag;
            const std::uint64_t tf = ci == kChShadow ? k.frame + kThumbLag : k.frame;
            std::vector<const Change*> nearby, fallback;
            std::uint32_t changeCount = 0, builds = 0;
            const Cam* cam = FindCam(sf);
            for (std::uint64_t f = sf - 2; f <= sf; ++f) {
                const FrameChanges& fc = g_changes[f % g_changes.size()];
                if (fc.frame != f) continue;
                changeCount += fc.total;
                for (const auto& c : fc.c) {
                    if (Visible(c, cam)) nearby.push_back(&c);
                    fallback.push_back(&c);
                }
            }
            std::sort(nearby.begin(), nearby.end(), [](const Change* a, const Change* b) { return a->dist - a->radius < b->dist - b->radius; });
            if (!nearby.empty()) fallback.clear();
            std::sort(fallback.begin(), fallback.end(), [](const Change* a, const Change* b) { return a->dist < b->dist; });
            if (fallback.size() > 3) fallback.resize(3);
            for (std::uint64_t f = sf - 3; f <= sf; ++f) {
                const FrameNote& n = g_frameNotes[f % g_frameNotes.size()];
                if (n.frame == f) builds += n.blasBuilds;
            }

            for (const auto& c : clusters) {
                const bool shimmer = c.kind == 3 && c.shimmer;
                if (c.kind == 3) { ++ch.flickers; ++ch.flickersTotal; } else { ++ch.pops; ++ch.popsTotal; }
                if (shimmer) { ++ch.shimmers; ++ch.shimmersTotal; }
                if (shimmer && now - ch.lastShimmer < std::chrono::seconds(5)) continue;
                if (ch.detailThisSecond >= 3) continue;
                ++ch.detailThisSecond;
                if (shimmer) ch.lastShimmer = now;
                const std::uint32_t id = ++g_eventId;
                const char* tag = c.kind == 3 ? (shimmer && ci == kChShadow ? "SHIMMER" : ch.flickTag) : ch.popTag;
                const float u = (c.peak % kTilesX + 0.5f) / kTilesX, v = (c.peak / kTilesX + 0.5f) / kTilesY;
                std::string what;
                if (ch.log) {
                    const float factor = std::exp2(c.peakD);
                    what = c.kind == 3 ? std::format("{} jumped x{:.2f} and came back after {} frame(s){}", ch.name, factor, c.blink, shimmer ? ", again and again (shimmer)" : "")
                                       : std::format("{} {} x{:.2f} and stayed", ch.name, factor > 1.0f ? "brightened" : "darkened", factor);
                } else {
                    what = c.kind == 1 ? std::format("shadow APPEARED (peak step {:.0f}%)", c.peakStep * 100.0f)
                         : c.kind == 2 ? std::format("shadow VANISHED (peak step {:.0f}%)", c.peakStep * 100.0f)
                                       : std::format("shadow blinked (peak step {:.0f}%), back after {} frame(s)", c.peakStep * 100.0f, c.blink);
                }
                const std::string text = std::format("#{} render frame {}: {} tile(s) x {}-{} y {}-{} of {}x{} at screen ({:.2f}, {:.2f}): {}; "
                                                     "screen change {:.1f}%, camera turn {:.2f} deg, moved {:.2f} m; scene changes in frames {}-{}: {} ({} near and in view); {}; BLAS builds: {}",
                    id, sf, c.tiles, c.x0, c.x1, c.y0, c.y1, kTilesX, kTilesY, u, v, what, k.global * (ch.log ? 1.0f : 100.0f), k.turn, k.move,
                    sf - 2, sf, changeCount, nearby.size(), CharContext(sf), builds);
                Write(tag, text);
                Keep(tag, text);
                for (std::size_t i = 0; i < nearby.size() && i < 4; ++i) Write(tag, std::format("#{}   {}", id, Describe(*nearby[i])));
                for (const Change* a : fallback) Write(tag, std::format("#{}   (small or out of view) {}", id, Describe(*a)));
                if (ci == kChShadow && g_autoProbes < 2000 && now - g_lastAutoProbe >= std::chrono::seconds((std::max)(g_set.probeGapSeconds, 0)) &&
                    g_probeQueue.size() < 2) {
                    g_lastAutoProbe = now;
                    ++g_autoProbes;
                    g_probeQueue.push_back({ u, v, kProbePop, id });
                    if (c.kind == 3) {
                        g_probeQueue.push_back({ u, v, kProbePop, id });
                        g_probeQueue.push_back({ u, v, kProbePop, id });
                    }
                }
                RequestPicture(id, tag, tf, static_cast<float>(c.x0) / kTilesX, static_cast<float>(c.y0) / kTilesY,
                    static_cast<float>(c.x1 + 1) / kTilesX, static_cast<float>(c.y1 + 1) / kTilesY, true, false);
            }
        }

        // A new frame of channel `ci` (fine image w x h). Lines it up with the previous frame (camera turn) and evaluates.
        void Feed(int ci, std::uint64_t frame, std::vector<float>&& img, int w, int h, Clock::time_point now)  // caller holds g_lock
        {
            Channel& ch = g_ch[ci];
            auto& H = ch.hist;
            if (!H.empty() && (H.back().frame + 1 != frame || H.back().w != w || H.back().h != h)) H.clear();
            ChanFrame cf;
            cf.frame = frame;
            cf.w = w;
            cf.h = h;
            cf.img = std::move(img);
            if (!H.empty()) {
                const ChanFrame& p = H.back();
                const std::uint64_t lag = ci == kChShadow ? 0 : kThumbLag;
                const Cam* a = FindCam(frame - 1 - lag);
                const Cam* b = FindCam(frame - lag);
                const bool warp = a && b && a->invOk;
                if (a && b) {
                    cf.turn = std::acos(std::clamp(Dot(a->fwd, b->fwd), -1.0f, 1.0f)) * 57.2958f;
                    const float d[3] = { b->pos[0] - a->pos[0], b->pos[1] - a->pos[1], b->pos[2] - a->pos[2] };
                    cf.move = std::sqrt(Dot(d, d));
                }
                float eps = 0.0f;
                if (ch.log) {
                    double s = 0;
                    for (float x : cf.img) s += x;
                    eps = static_cast<float>(0.05 * s / (std::max<std::size_t>)(cf.img.size(), 1)) + 1e-4f;
                }
                double gsum = 0;
                int gn = 0;
                for (int ty = 0; ty < kTilesY; ++ty)
                    for (int tx = 0; tx < kTilesX; ++tx) {
                        const int t = ty * kTilesX + tx;
                        double sc = 0, sp = 0;
                        bool ok = true;
                        for (int j = 0; j < 4 && ok; ++j)
                            for (int i = 0; i < 4; ++i) {
                                const float u = (tx + (i + 0.5f) / 4.0f) / kTilesX, v = (ty + (j + 0.5f) / 4.0f) / kTilesY;
                                sc += Sample(cf, u, v);
                                float pu = u, pv = v;
                                if (warp) {
                                    float dir[3];
                                    Dir(*b, u, v, dir);
                                    if (!Project(*a, dir, pu, pv)) { ok = false; break; }
                                }
                                sp += Sample(p, pu, pv);
                            }
                        const float mc = static_cast<float>(sc / 16.0), mp = static_cast<float>(sp / 16.0);
                        // 0.5.210: light channels: a tile that is dark in both frames (under a fifth of the frame's average) is noise
                        if (ok && ch.log && (std::max)(mc, mp) < eps * 4.0f) ok = false;
                        cf.ok[t] = ok;
                        if (!ok) continue;
                        cf.d[t] = ch.log ? std::log2(mc + eps) - std::log2(mp + eps) : mc - mp;
                        gsum += std::abs(cf.d[t]);
                        ++gn;
                    }
                cf.global = gn ? static_cast<float>(gsum / gn) : 1.0f;
                // steady enough to judge: the screen as a whole held after lining it up, the camera turned under 4 degrees
                // and moved under 0.15 m in the frame (sideways motion isn't compensated)
                const float globalMax = ch.log ? 0.12f : 0.02f;
                cf.still = gn > kTiles / 2 && cf.global < globalMax && cf.turn < 4.0f && cf.move < 0.15f && (warp || cf.turn < 0.7f);
            }
            ++ch.seen;
            if (cf.still) ++ch.still;
            H.push_back(std::move(cf));
            while (H.size() > 9) H.pop_front();
            Evaluate(ci, now);
        }

        void Heartbeat(Clock::time_point now, std::uint64_t vramUsed, std::uint64_t vramBudget, const std::string& modes, bool loading, float fade)
        {  // caller holds g_lock
            const double secs = (std::max)(std::chrono::duration<double>(now - g_lastHb).count(), 1e-3);
            g_lastHb = now;
            double low1 = 0;
            if (!g_winAll.empty()) {
                std::sort(g_winAll.begin(), g_winAll.end());
                low1 = g_winAll[(std::min)(g_winAll.size() - 1, static_cast<std::size_t>(g_winAll.size() * 0.99))];
            }
            std::string gpu;
            double gpuTotal = 0;
            for (std::uint32_t c = 0; c < kGpuChannels; ++c) {
                const double ms = g_gpuN[c] ? g_gpuSum[c] / g_gpuN[c] : 0.0;
                gpuTotal += ms;
                gpu += std::format(" g_{}={:.2f}", kGpuNames[c], ms);
                g_gpuSum[c] = 0;
                g_gpuN[c] = 0;
            }
            static const char* const kPartNames[kSceneParts] = { "skin", "chblas", "list", "tlasbuild" };  // 0.69.0
            for (std::uint32_t i = 0; i < kSceneParts; ++i) {
                gpu += std::format(" s_{}={:.2f}", kPartNames[i], g_partN[i] ? g_partSum[i] / g_partN[i] : 0.0);
                g_partSum[i] = 0;
                g_partN[i] = 0;
            }
            std::string cpu;
            double cpuTotal = 0;
            for (std::uint32_t c = 0; c < kCpuSections; ++c) {
                const double ms = g_winN ? g_cpuSum[c] / g_winN : 0.0;
                if (c != kCpuSkin && c != kCpuTlas) cpuTotal += ms;  // parts of "scene"
                cpu += std::format(" c_{}={:.2f}", kCpuNames[c], ms);
                g_cpuSum[c] = 0;
            }
            PROCESS_MEMORY_COUNTERS pmc{};
            pmc.cb = sizeof(pmc);
            const double ramMb = K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)) ? pmc.WorkingSetSize / 1048576.0 : 0.0;
            const auto& s = g_scene;
            const float* fwd = g_camNow.fwd;
            const float yaw = std::atan2(fwd[1], fwd[0]) * 57.2958f, pitch = std::asin(std::clamp(fwd[2], -1.0f, 1.0f)) * 57.2958f;
            const Channel& sh = g_ch[kChShadow];
            std::string text = std::format(
                "n={} fps={:.1f} ms={:.2f} ms_max={:.1f} ms_1pct={:.1f} gpu_rt={:.2f}{} cpu_rt={:.2f} cpu_max={:.2f}{} inst={} near50={} mid200={} small_cut={} glass={} chars_in={} "
                "blas={} blas_mb={:.0f} blas_built={} blas_failed={} blas_queue={} skin={}/{} skin_cands={} skin_over={} "
                "ch_gain={} ch_hand={} ch_drop={} ch_mesh={} ch_bad={} ch_alloc={} char_anom={} sc_appear={} sc_vanish={} sc_mesh={} sc_mask={} sc_group={} sc_lines={} sc_dropped={} "
                "pops={} flickers={} shimmer={} tiles_seen={} tiles_still={} rpops={} rflick={} gipops={} giflick={} lpops={} lflick={} light_seen={} light_still={} pics={} "
                "gpu_skip={} dark={} vram_mb={:.0f} vram_budget_mb={:.0f} ram_mb={:.0f} {} load={} menu={} focus={} fade={:.2f} cam=({:.1f},{:.1f},{:.1f}) yaw={:.0f} pitch={:.0f} speed={:.1f}",
                ++g_hbIndex, g_winN / secs, g_winN ? g_winSum / g_winN : 0.0, g_winMax, low1, gpuTotal, gpu, cpuTotal, g_cpuFrameMax, cpu,
                s.instances, s.near50, s.mid200, s.sizeCulled, s.glass, s.characters, s.blasLive, s.blasBytes / 1048576.0, s.blasBuiltTotal,
                s.blasFailedTotal, s.blasQueued, g_charActive, g_charSlots, g_charCands, g_charOverMax, g_count[kCharGain], g_count[kCharHandover],
                g_count[kCharDrop], g_count[kCharMesh], g_count[kCharBad], g_count[kCharAlloc], g_charAnomWindow, g_changeTotals[kAppear],
                g_changeTotals[kVanish], g_changeTotals[kMesh], g_changeTotals[kMask], g_changeTotals[kGroup], g_changeLines, g_changeLinesDropped,
                sh.pops, sh.flickers, sh.shimmers, sh.seen, sh.still, g_ch[kChRefl].pops, g_ch[kChRefl].flickers, g_ch[kChGi].pops,
                g_ch[kChGi].flickers, g_ch[kChLamp].pops, g_ch[kChLamp].flickers, g_ch[kChRefl].seen, g_ch[kChRefl].still, g_picsWindow,
                g_count[kGpuSkip], g_count[kDarkFrame], vramUsed / 1048576.0, vramBudget / 1048576.0, ramMb, modes, loading ? 1 : 0,
                g_menuOpen ? 1 : 0, g_focus ? 1 : 0, fade, g_camNow.pos[0], g_camNow.pos[1], g_camNow.pos[2], yaw, pitch, g_camDist / secs);
            // 0.81.3: ray passes on an RTX 3080 slowed up to 40x at an unchanged scene; these say whether the card slowed its
            // clocks, another program took it, or Windows moved our data out of video memory. card_* are -1 off NVIDIA.
            std::int64_t shared = -1, demoted = -1;
            VramPlacement(shared, demoted);
            gpustats::Sample card;
            const bool read = gpustats::Read(card);
            const auto toMb = [](std::int64_t bytes) { return bytes < 0 ? -1ll : bytes >> 20; };
            text += std::format(" shared_mb={} demoted_mb={} card_core={} card_mem={} card_w={:.0f} card_c={} card_load={} card_throttle=0x{:x} card_used_mb={}",
                toMb(shared), toMb(demoted), read ? static_cast<int>(card.coreMHz) : -1, read ? static_cast<int>(card.memMHz) : -1,
                read ? card.watts : -1.0, read ? static_cast<int>(card.tempC) : -1, read ? static_cast<int>(card.loadPct) : -1,
                card.throttle, read ? static_cast<long long>(card.cardUsed >> 20) : -1ll);
            Write("HB", text);
            if (g_hbIndex % 5 == 0) WriteChurn();
            g_winSum = g_winMax = 0;
            g_winN = 0;
            g_winAll.clear();
            g_cpuFrameMax = 0;
            for (auto& c : g_count) c = 0;
            for (auto& c : g_changeTotals) c = 0;
            g_changeLines = g_changeLinesDropped = 0;
            for (auto& c : g_ch) c.pops = c.flickers = c.shimmers = c.seen = c.still = 0;
            g_charOverMax = 0;
            g_charAnomWindow = 0;
            g_picsWindow = 0;
            g_camDist = 0;
        }
    }

    void Init(const std::filesystem::path& logDir, const Settings& s, const std::wstring& ini)
    {
        g_set = s;
        g_ini = ini;
        if (!s.enabled) return;
        std::error_code ec;
        const auto dir = logDir / L"Starlight Logs";
        std::filesystem::create_directories(dir, ec);
        SYSTEMTIME st{};
        GetLocalTime(&st);
        const std::wstring stamp = std::format(L"Soak {:04}-{:02}-{:02} {:02}.{:02}.{:02}", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        const auto path = dir / (stamp + L".log");
        g_picDir = dir / stamp;  // 0.5.208: event pictures (created with the first one)
        std::vector<std::filesystem::path> old;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec))
            if (e.is_regular_file() && e.path().filename().wstring().starts_with(L"Soak ") && e.path().extension() == L".log") old.push_back(e.path());
        std::sort(old.begin(), old.end());
        // 0.44.6: the last 5 runs (this one and 4 before it); was 20.
        for (std::size_t i = 0; i + 4 < old.size(); ++i) {
            std::filesystem::remove_all(old[i].parent_path() / old[i].stem(), ec);  // its pictures too
            std::filesystem::remove(old[i], ec);
        }
        {   // 0.44.6: the scene object lists ("Objects HH.MM.SS.bin", named by the time of day only): keep the newest 5 by write time
            std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> bins;
            for (const auto& e : std::filesystem::directory_iterator(dir, ec))
                if (e.is_regular_file() && e.path().filename().wstring().starts_with(L"Objects ") && e.path().extension() == L".bin")
                    bins.emplace_back(e.last_write_time(ec), e.path());
            std::sort(bins.begin(), bins.end());
            for (std::size_t i = 0; i + 5 < bins.size(); ++i) std::filesystem::remove(bins[i].second, ec);
        }
        g_file = _wfopen(path.c_str(), L"wb");
        g_fileName = path.filename().string();
        if (!g_file) {
            REX::WARN("Starlight: [soak] could not create {}", rt::report::NoUser(path.string()));
            return;
        }
        g_start = Clock::now();
        g_lastHb = g_start;
        QueryPerformanceFrequency(&g_qpf);
        memtrack::Enable();  // 0.33.0
        g_on = true;
        Write("START", std::format("Starlight {} soak monitor: heartbeat every second; watchers 48x27 on the sun shadow (step {:.0f}%), RT reflections, "
                                   "GI and lamp lighting (step {:.1f} stops), lined up for camera turns; probe sweep every {} s; pictures at least {} s apart "
                                   "(at most {}). Log format: wall time | seconds since start | frame | tag | text",
            DllVersion(), s.popStep * 100.0f, s.lightStep, s.sweepSeconds, s.pictureGapSeconds, s.maxPictures));
        overlay::Notify("SOAK", std::format("soak monitor recording to {}", g_fileName));
        REX::INFO("Starlight: [soak] soak monitor on: {}", rt::report::NoUser(path.string()));
        SettingsSnapshot("start");
    }

    bool Enabled() { return g_on.load(std::memory_order_relaxed); }
    std::uint64_t CurrentFrame() { return g_frame.load(); }
    const Settings& GetSettings() { return g_set; }

    void Shutdown()
    {
        std::lock_guard lock(g_fileLock);
        if (g_file) { std::fclose(g_file); g_file = nullptr; }
        g_on = false;
    }

    void Line(std::string_view tag, std::string_view text)
    {
        if (!Enabled()) return;
        Write(tag, text);
    }

    void Event(std::string_view tag, std::string_view text)
    {
        if (!Enabled()) return;
        Write(tag, text);
        std::lock_guard lock(g_lock);
        Keep(tag, text);
    }

    void SettingsSnapshot(std::string_view why)
    {
        if (!Enabled()) return;
        if (why != "start") {
            Write("SETTINGS", why);
            return;
        }
        for (const wchar_t* section : { L"RT", L"Debug", L"Soak", L"Overlay" }) {
            std::vector<wchar_t> buf(65536);
            const DWORD n = GetPrivateProfileSectionW(section, buf.data(), static_cast<DWORD>(buf.size()), g_ini.c_str());
            std::string line;
            for (DWORD i = 0; i < n;) {
                const std::wstring kv(buf.data() + i);
                i += static_cast<DWORD>(kv.size()) + 1;
                if (kv.empty()) break;
                std::string s(kv.begin(), kv.end());
                if (line.size() + s.size() > 1500) {
                    Write("SETTINGS", std::format("[{}]{}", std::string(section, section + wcslen(section)), line));
                    line.clear();
                }
                line += " " + s;
            }
            if (!line.empty()) Write("SETTINGS", std::format("[{}]{}", std::string(section, section + wcslen(section)), line));
        }
    }

    static thread_local double t_soakCpuMs = 0.0;  // 0.48.10: monitoring time, taken out of the section around it

    CpuScope::CpuScope(CpuSection s) : m_s(s)
    {
        if (!Enabled()) return;
        LARGE_INTEGER q{};
        QueryPerformanceCounter(&q);
        m_t0 = q.QuadPart;
        m_soakBefore = t_soakCpuMs;
    }

    CpuScope::~CpuScope()
    {
        if (!m_t0 || !g_qpf.QuadPart) return;
        LARGE_INTEGER q{};
        QueryPerformanceCounter(&q);
        double ms = static_cast<double>(q.QuadPart - m_t0) * 1000.0 / static_cast<double>(g_qpf.QuadPart);
        if (m_s == kCpuSoak) t_soakCpuMs += ms;
        else ms -= t_soakCpuMs - m_soakBefore;
        CpuMs(m_s, ms);
    }

    void CpuMs(CpuSection s, double ms)
    {
        if (!Enabled() || s >= kCpuSections) return;
        std::lock_guard lock(g_lock);
        g_cpuSum[s] += ms;
        Note(g_frame.load()).cpu[s] += static_cast<float>(ms);
    }

    namespace
    {
        // 0.33.0: a second thread notices when no frames arrive, and says what the process is doing meanwhile: heavy disk
        // reading = loading, a busy processor = working or stuck in a loop, neither = waiting (video, driver, deadlock).
        // 0.34.2: which threads used the processor during the last 5 s, and where each was (module + offset, 3 samples).
        // Threads are held only for the instant GetThreadContext takes; nothing is allocated or locked while any is stopped.
        std::string SampleThreads()
        {
            static std::map<DWORD, std::uint64_t> before;
            struct T { DWORD id; std::uint64_t cpuDelta; };
            std::vector<T> all;
            {
                HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
                if (snap == INVALID_HANDLE_VALUE) return "thread sample failed";
                THREADENTRY32 e{ sizeof(e) };
                for (BOOL ok = Thread32First(snap, &e); ok; ok = Thread32Next(snap, &e)) {
                    if (e.th32OwnerProcessID != GetCurrentProcessId() || e.th32ThreadID == GetCurrentThreadId()) continue;
                    HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, e.th32ThreadID);
                    if (!h) continue;
                    FILETIME c{}, x{}, k{}, u{};
                    if (GetThreadTimes(h, &c, &x, &k, &u)) {
                        const std::uint64_t now = ((std::uint64_t(k.dwHighDateTime) << 32) | k.dwLowDateTime) + ((std::uint64_t(u.dwHighDateTime) << 32) | u.dwLowDateTime);
                        const std::uint64_t was = before.count(e.th32ThreadID) ? before[e.th32ThreadID] : now;
                        before[e.th32ThreadID] = now;
                        all.push_back({ e.th32ThreadID, now - was });
                    }
                    CloseHandle(h);
                }
                CloseHandle(snap);
            }
            std::sort(all.begin(), all.end(), [](const T& a, const T& b) { return a.cpuDelta > b.cpuDelta; });
            if (all.size() > 3) all.resize(3);
            struct Pick { DWORD id; std::uint64_t cpu; void* rip[3]; };
            Pick picks[3]{};
            for (std::size_t i = 0; i < all.size(); ++i) {
                picks[i].id = all[i].id;
                picks[i].cpu = all[i].cpuDelta;
                HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, all[i].id);
                if (!h) continue;
                for (int s = 0; s < 3; ++s) {
                    if (SuspendThread(h) != static_cast<DWORD>(-1)) {
                        CONTEXT ctx{};
                        ctx.ContextFlags = CONTEXT_CONTROL;
                        if (GetThreadContext(h, &ctx)) picks[i].rip[s] = reinterpret_cast<void*>(ctx.Rip);
                        ResumeThread(h);
                    }
                    Sleep(25);
                }
                CloseHandle(h);
            }
            std::string out;
            for (const Pick& p : picks) {
                if (!p.id) continue;
                out += std::format("thread {} {:.1f} s busy at", p.id, p.cpu / 1e7);
                for (void* rip : p.rip) {
                    HMODULE m = nullptr;
                    wchar_t path[MAX_PATH]{};
                    if (rip && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(rip), &m) && m &&
                        GetModuleFileNameW(m, path, MAX_PATH)) {
                        std::wstring f = path;
                        f = f.substr(f.find_last_of(L"\\/") + 1);
                        std::string n;
                        for (wchar_t ch : f) n += static_cast<char>(ch);
                        out += std::format(" {}+0x{:x}", n, reinterpret_cast<std::uintptr_t>(rip) - reinterpret_cast<std::uintptr_t>(m));
                    } else {
                        out += " ?";
                    }
                }
                out += "; ";
            }
            return out;
        }

        void Watchdog()
        {
            auto cpuMs = [] {
                FILETIME c{}, e{}, k{}, u{};
                GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
                auto v = [](const FILETIME& f) { return (std::uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
                return (v(k) + v(u)) / 10000;
            };
            auto readBytes = [] {
                IO_COUNTERS io{};
                GetProcessIoCounters(GetCurrentProcess(), &io);
                return io.ReadTransferCount;
            };
            std::uint64_t stuckSince = 0, lastSaid = 0, cpuWas = cpuMs(), readWas = readBytes(), at = GetTickCount64();
            const char* stuckKind = "FREEZE";  // 0.64.5: the closing line has the tag of the lines before it
            while (Enabled()) {
                Sleep(500);
                const std::uint64_t now = GetTickCount64(), tick = g_lastTickMs.load();
                if (!tick) continue;
                if (now - tick >= 2000) {
                    if (!stuckSince) { stuckSince = tick; lastSaid = 0; }
                    if (now - lastSaid >= 5000) {
                        lastSaid = now;
                        const std::uint64_t cpu = cpuMs(), read = readBytes();
                        const double secs = (std::max)(0.001, (now - at) / 1000.0);
                        std::string menus = "?";
                        if (g_lock.try_lock()) {
                            menus = g_menus.empty() ? "none" : g_menus;
                            g_lock.unlock();
                        }
                        // 0.64.3: no frames are counted while a full-screen menu is open, so every pause read as a freeze in
                        // testers' logs. Still written (a menu can hang too), but as MENU and saying so.
                        const bool inMenu = rt::MenuPaused();
                        const char* kind = inMenu ? "MENU" : "FREEZE";
                        stuckKind = kind;
                        Write(kind, std::format("no game frames for {:.1f} s; processor {:.1f} cores busy, {:.0f} MB read from disk, menus: {}, game in front before: {}",
                            (now - stuckSince) / 1000.0, (cpu - cpuWas) / 1000.0 / secs, (read - readWas) / 1048576.0, menus, g_tickFocus.load() ? "yes" : "no") +
                            (inMenu ? " (a full-screen menu is open: normal unless the screen is stuck)" : ""));
                        cpuWas = cpu;
                        readWas = read;
                        const std::string where = SampleThreads();
                        Write(kind, "  busiest threads: " + where);
                        at = GetTickCount64();
                    }
                } else {
                    if (stuckSince) Write(stuckKind, std::format("frames again after {:.1f} s", (tick - stuckSince) / 1000.0));
                    stuckSince = 0;
                    cpuWas = cpuMs();
                    readWas = readBytes();
                    at = now;
                }
            }
        }
    }

    void FrameTick(std::uint64_t frame, std::uint64_t vramUsed, std::uint64_t vramBudget)
    {
        if (!Enabled()) return;
        static bool s_watching = false;
        if (!s_watching) {
            s_watching = true;
            std::thread(Watchdog).detach();
        }
        g_lastTickMs = GetTickCount64();
        g_frame = frame;
        g_lastVram = vramUsed;
        const bool loading = SceneLoading() || SceneSettling();
        const float fade = RtFadeIn();
        const auto now = Clock::now();
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        const bool focus = pid == GetCurrentProcessId();
        g_tickFocus = focus;
        // 0.33.0: video memory by owner once a minute
        if (now - g_lastVmem >= std::chrono::seconds(60)) {
            g_lastVmem = now;
            Write("VMEM", std::format("process uses {:.0f} of {:.0f} MB", vramUsed / 1048576.0, vramBudget / 1048576.0));
            for (const auto& line : memtrack::Report()) Write("VMEM", line);
        }
        std::string modes;
        bool hbDue = false;
        {
            std::lock_guard lock(g_lock);
            hbDue = g_hbNow || now - g_lastHb >= std::chrono::seconds(1);
        }
        if (hbDue) {
            const int fg = FrameGenMode();
            modes = std::format("refl={} gi={} lamps={} sun={} glass={} rr={} dlss={} fg={}", ReflectionDebugMode(), GiMode(), DirectLightsMode(),
                CurrentSunMode(), ThinGlassMode(), RayReconstructionRunning() ? 1 : 0, DlssRunning() ? 1 : 0, fg);
        }
        LARGE_INTEGER q{};
        QueryPerformanceCounter(&q);
        std::lock_guard lock(g_lock);
        {
            const FrameNote& n = g_frameNotes[(frame - 1) % g_frameNotes.size()];
            if (n.frame == frame - 1) {
                double t = 0;
                for (std::uint32_t c = 0; c < kCpuSections; ++c) if (c != kCpuSkin && c != kCpuTlas) t += n.cpu[c];
                g_cpuFrameMax = (std::max)(g_cpuFrameMax, t);
            }
        }
        // 0.25.3: maps and full-screen menus switch DLSS off and stop our frames; that gap is not a slow frame.
        static unsigned dlssOffs = 0;
        const unsigned offs = DlssOffCount();
        const bool dlssWentOff = offs != dlssOffs;
        dlssOffs = offs;
        const double gapMs = g_lastQpc.QuadPart && g_qpf.QuadPart ? static_cast<double>(q.QuadPart - g_lastQpc.QuadPart) * 1000.0 / static_cast<double>(g_qpf.QuadPart) : 0.0;
        // 0.25.5: DLSS can also switch off just AFTER the gap (benchmark run 19.42: 76 ms after a 9.9 s gap), so a gap over
        // a second is held back for 120 frames before it is called a hitch.
        static std::string heldHitch;
        static std::uint64_t heldFrame = 0;
        static double heldMs = 0.0;
        auto pause = [](double ms) {
            const std::string text = std::format("no game frames for {:.1f} s around DLSS switching off (a map or full-screen menu): not counted as a hitch", ms / 1000.0);
            Write("PAUSE", text);
            Keep("PAUSE", text);
        };
        if (!heldHitch.empty()) {
            if (dlssWentOff) {
                pause(heldMs);
                heldHitch.clear();
            } else if (frame > heldFrame + 120) {
                Write("HITCH", heldHitch);
                Keep("HITCH", heldHitch);
                ++g_hitchesTotal;
                heldHitch.clear();
            }
        }
        if (dlssWentOff && gapMs > 500.0) {
            pause(gapMs);
        } else if (g_lastQpc.QuadPart && g_qpf.QuadPart) {
            const double ms = gapMs;
            if (ms <= 1000.0) {  // 0.25.5: longer gaps are not frames (as in the session summary)
                g_winSum += ms;
                g_winMax = (std::max)(g_winMax, ms);
                ++g_winN;
                g_winAll.push_back(ms);
            }
            if (g_recentMs.size() >= 30 && !loading) {
                std::vector<double> sorted(g_recentMs.begin(), g_recentMs.end());
                std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
                const double median = sorted[sorted.size() / 2];
                if (ms > 50.0 && ms > median * 3.0) {
                    const FrameNote& n = g_frameNotes[(frame - 1) % g_frameNotes.size()];
                    const bool have = n.frame == frame - 1;
                    std::string cpu;
                    double cpuTotal = 0;
                    if (have)
                        for (std::uint32_t c = 0; c < kCpuSections; ++c) {
                            if (c != kCpuSkin && c != kCpuTlas) cpuTotal += n.cpu[c];
                            if (n.cpu[c] >= 0.5f) cpu += std::format("{}{} {:.1f}", cpu.empty() ? "" : ", ", kCpuNames[c], n.cpu[c]);
                        }
                    const std::string text = std::format("frame {} took {:.1f} ms (median {:.1f} ms); the plugin's CPU time that frame: {:.1f} ms{}; "
                                                         "BLAS builds: {}, character slot events: {}{}{}",
                        frame - 1, ms, median, cpuTotal, cpu.empty() ? std::string() : " (" + cpu + ")", have ? n.blasBuilds : 0u, have ? n.charEvents : 0u,
                        g_menuOpen ? "; a menu is open" : "", focus ? "" : "; the game isn't in front");
                    if (ms > 1000.0) {
                        heldHitch = text;
                        heldFrame = frame;
                        heldMs = ms;
                    } else {
                        Write("HITCH", text);
                        Keep("HITCH", text);
                        ++g_hitchesTotal;
                    }
                }
            }
            g_recentMs.push_back(ms);
            if (g_recentMs.size() > 240) g_recentMs.pop_front();
        }
        g_lastQpc = q;
        if (loading != g_loading) {
            g_loading = loading;
            if (!loading) g_loadEnd = now;
            const std::string text = loading ? "scene loading or settling: RT paused, detection off" : std::format("scene ready: RT resumes (detection after 4 s); {} thumbnail / light-copy GPU passes skipped during loads so far", LoadSkips());
            Write("LOAD", text);
            Keep("LOAD", text);
            // 0.35.0: what the plugin and the process hold at every load, to see what grows over many doors and loads
            {
                PROCESS_MEMORY_COUNTERS_EX pmc{};
                pmc.cb = sizeof(pmc);
                GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));
                DWORD handles = 0;
                GetProcessHandleCount(GetCurrentProcess(), &handles);
                Write("STATE", std::format("{}: video memory {:.0f} MB, RAM private {:.0f} MB, working set {:.0f} MB, handles {}; {}",
                    loading ? "load starts" : "load ends", g_lastVram / 1048576.0, pmc.PrivateUsage / 1048576.0, pmc.WorkingSetSize / 1048576.0,
                    handles, StateSummary()));
            }
        }
        if (focus != g_focus) {
            g_focus = focus;
            const std::string text = focus ? "the game is in front again" : "another program is in front (alt-tab): detection off";
            Write("FOCUS", text);
            Keep("FOCUS", text);
        }
        if (g_slowSweep.exchange(false) && g_set.sweepSeconds > 0 && !loading && now - g_lastSlowSweep >= std::chrono::seconds(3)) {
            g_lastSlowSweep = now;
            g_probeQueue.push_front({ 0.5f, 0.5f, kProbeSlow, 0 });  // 0.85.0
        }
        if (g_set.sweepSeconds > 0 && !Quiet(now) && fade >= 1.0f && now - g_lastSweep >= std::chrono::seconds(g_set.sweepSeconds) && g_probeQueue.size() < 6) {
            g_lastSweep = now;
            g_probeQueue.push_back({ 0.5f, 0.5f, kProbeSweep, 0 });
        }
        // 0.33.0: photo mode: a picture every 5 s (the other watchers are quiet in menus)
        if (g_menus.find("PhotoModeMenu") != std::string::npos && now - g_lastPhotoPic >= std::chrono::seconds(5)) {
            g_lastPhotoPic = now;
            const std::uint32_t id = ++g_eventId;
            Write("PHOTO", std::format("#{} photo mode: render size {}x{}", id, g_srcW, g_srcH));
            RequestPicture(id, "PHOTO", g_newestThumb ? g_newestThumb : frame, 0, 0, 1, 1, false, true);
        }
        if (hbDue) {
            g_hbNow = false;
            Heartbeat(now, vramUsed, vramBudget, modes, loading, fade);
        }
    }

    void NoteCamera(std::uint64_t frame, const float pos[3], const float right[3], const float up[3], const float fwd[3])
    {
        if (!Enabled()) return;
        float f[3] = { fwd[0], fwd[1], fwd[2] };
        const float len = std::sqrt(Dot(f, f));
        if (!(len > 1e-6f)) return;
        for (float& x : f) x /= len;
        std::lock_guard lock(g_lock);
        Cam& c = g_cams[frame % g_cams.size()];
        c.frame = frame;
        std::memcpy(c.pos, pos, sizeof(c.pos));
        std::memcpy(c.right, right, sizeof(c.right));
        std::memcpy(c.up, up, sizeof(c.up));
        std::memcpy(c.fwdRow, fwd, sizeof(c.fwdRow));
        std::memcpy(c.fwd, f, sizeof(c.fwd));
        c.invOk = Invert(c.right, c.up, c.fwdRow, c.inv);
        if (g_camHavePrev) {
            const float d[3] = { pos[0] - g_camPrevPos[0], pos[1] - g_camPrevPos[1], pos[2] - g_camPrevPos[2] };
            const float m = std::sqrt(Dot(d, d));
            if (m < 50.0f) g_camDist += m;
        }
        std::memcpy(g_camPrevPos, pos, sizeof(g_camPrevPos));
        g_camHavePrev = true;
        g_camNow = c;
    }

    void NoteScene(const SceneStats& s)
    {
        if (!Enabled()) return;
        std::lock_guard lock(g_lock);
        if (g_haveScene && s.blasBuiltTotal > g_lastBuilt) Note(g_frame.load()).blasBuilds += static_cast<std::uint32_t>(s.blasBuiltTotal - g_lastBuilt);
        g_lastBuilt = s.blasBuiltTotal;
        g_scene = s;
        g_haveScene = true;
    }

    void NoteChanges(std::uint64_t frame, const Change* c, std::uint32_t n, const std::uint32_t totals[kChangeKinds])
    {
        if (!Enabled()) return;
        const auto now = Clock::now();
        std::lock_guard lock(g_lock);
        FrameChanges& fc = g_changes[frame % g_changes.size()];
        fc.frame = frame;
        fc.c.assign(c, c + n);
        fc.total = 0;
        for (std::uint32_t k = 1; k < kChangeKinds; ++k) {
            g_changeTotals[k] += totals[k];
            fc.total += totals[k];
        }
        if (Quiet(now)) return;
        for (std::uint32_t i = 0; i < n; ++i) {
            const Change& e = c[i];
            ChurnVal& cv = g_churn[ChurnKey{ e.kind, e.family, e.material, e.oldMask, e.newMask, e.oldGroup, e.newGroup,
                e.kind == kAppear ? e.prevWhy : e.kind == kVanish ? e.why : 0u }];
            if (cv.n++ == 0) { cv.record = e.record; cv.dist = e.dist; cv.radius = e.radius; }
            if (cv.records.size() < 4096) ++cv.records[e.record];
            ++g_churnEntries;
        }
        const Cam* cam = FindCam(frame);
        for (std::uint32_t i = 0; i < n; ++i) {
            if (!Visible(c[i], cam)) continue;
            if (g_changeLines >= 12) { ++g_changeLinesDropped; continue; }
            ++g_changeLines;
            Write("CHANGE", std::format("frame {}: {}", frame, Describe(c[i])));
        }
    }

    void Count(Counter c, std::uint32_t n)
    {
        if (!Enabled() || c >= kCounterCount) return;
        std::lock_guard lock(g_lock);
        g_count[c] += n;
        g_countTotal[c] += n;
        if (c >= kCharGain && c <= kCharAlloc) Note(g_frame.load()).charEvents += n;
    }

    void CharEvent(Counter c, float dist, std::uint32_t instance, std::uint32_t oldMesh, std::uint32_t newMesh)
    {
        if (!Enabled() || c < kCharGain || c > kCharAlloc) return;
        Count(c);
        std::lock_guard lock(g_lock);
        if (instance != ~0u) {  // 0.5.210: remembered for CHAR events
            CharHist& h = g_charHist[instance];
            h.frame = g_frame.load();
            h.kind = c;
            h.oldMesh = oldMesh;
            h.newMesh = newMesh;
            if (g_charHist.size() > 8192) g_charHist.clear();
        }
        FrameNote& n = Note(g_frame.load());
        const float d = dist >= 0.0f ? dist : 1e9f;
        switch (c) {
        case kCharGain:
        case kCharHandover: ++n.gained; n.nearGain = (std::min)(n.nearGain, d); break;
        case kCharDrop:     ++n.lost; n.nearLoss = (std::min)(n.nearLoss, d); break;
        case kCharMesh:     ++n.reshaped; n.nearReshape = (std::min)(n.nearReshape, d); break;
        default:            ++n.unusable; break;
        }
    }

    void CharsNow(std::uint32_t candidates, std::uint32_t active, std::uint32_t slots, std::uint32_t over)
    {
        if (!Enabled()) return;
        std::lock_guard lock(g_lock);
        g_charCands = candidates;
        g_charActive = active;
        g_charSlots = slots;
        g_charOver = over;
        g_charOverMax = (std::max)(g_charOverMax, over);
    }

    namespace {
        std::mutex    g_benchLock;
        double        g_benchSum[kGpuChannels]{};
        std::uint32_t g_benchN[kGpuChannels]{};
        double        g_benchPart[kSceneParts]{};
        std::uint32_t g_benchPartN[kSceneParts]{};
    }

    bool BenchEvents(std::uint64_t (&totals)[4])
    {
        if (!Enabled() || !g_set.thumbnails) return false;
        std::lock_guard lock(g_lock);
        for (int c = 0; c < 4; ++c) totals[c] = g_ch[c].popsTotal + g_ch[c].flickersTotal;
        return true;
    }

    bool CameraView(float (&pos)[3], float (&fwd)[3])
    {
        std::lock_guard lock(g_lock);
        if (g_camNow.frame == ~0ull) return false;
        for (int i = 0; i < 3; ++i) { pos[i] = g_camNow.pos[i]; fwd[i] = g_camNow.fwd[i]; }
        return true;
    }

    bool CameraPosition(float (&pos)[3])
    {
        std::lock_guard lock(g_lock);
        if (g_camNow.frame == ~0ull) return false;
        for (int i = 0; i < 3; ++i) pos[i] = g_camNow.pos[i];
        return true;
    }

    void BenchReset()
    {
        std::lock_guard lock(g_benchLock);
        for (std::uint32_t i = 0; i < kGpuChannels; ++i) { g_benchSum[i] = 0.0; g_benchN[i] = 0; }
        for (std::uint32_t i = 0; i < kSceneParts; ++i) { g_benchPart[i] = 0.0; g_benchPartN[i] = 0; }
    }

    void BenchRead(double (&ms)[kGpuChannels])
    {
        std::lock_guard lock(g_benchLock);
        for (std::uint32_t i = 0; i < kGpuChannels; ++i) ms[i] = g_benchN[i] ? g_benchSum[i] / g_benchN[i] : 0.0;
    }

    void ScenePartMs(ScenePart part, double ms)
    {
        if (part >= kSceneParts || !(ms >= 0.0) || ms > 1000.0) return;
        {
            std::lock_guard bench(g_benchLock);
            g_benchPart[part] += ms;
            ++g_benchPartN[part];
        }
        if (!Enabled()) return;
        std::lock_guard lock(g_lock);
        g_partSum[part] += ms;
        ++g_partN[part];
    }

    void BenchReadScene(double (&ms)[kSceneParts])
    {
        std::lock_guard bench(g_benchLock);
        for (std::uint32_t i = 0; i < kSceneParts; ++i) ms[i] = g_benchPartN[i] ? g_benchPart[i] / g_benchPartN[i] : 0.0;
    }

    void GpuMs(GpuChannel ch, double ms)
    {
        if (ch >= kGpuChannels || !(ms >= 0.0) || ms > 1000.0) return;
        {
            std::lock_guard bench(g_benchLock);
            g_benchSum[ch] += ms;
            ++g_benchN[ch];
        }
        const double old = g_gpuRecent[ch].load(std::memory_order_relaxed);
        g_gpuRecent[ch].store(old <= 0.0 ? ms : old * 0.95 + ms * 0.05, std::memory_order_relaxed);
        if (!Enabled()) return;
        std::lock_guard lock(g_lock);
        g_gpuSum[ch] += ms;
        ++g_gpuN[ch];
    }

    namespace { std::atomic<std::uint32_t> g_slowRayFrames{ 0 }; }
    std::uint32_t SlowRayFrames() { return g_slowRayFrames.load(); }

    void GpuSlow(const char* pass, double ms, double usual)
    {
        if (usual < 1.0) return;  // 0.26.0: the "usual" learned from near-empty frames while loading (~80 false lines)
        // 0.26.1: any ray pass (0.26.0 counted only the bounce rays and missed two slow lamp frames); one count per frame
        const std::string_view name = pass;
        const bool rays = name == "GI rays only" || name == "reflections" || name == "RT lamps";
        static std::atomic<std::uint64_t> counted{ 0 };
        const std::uint64_t now = GetTickCount64();
        if (rays && ms > 40.0 && ms > usual * 4.0 && now - counted.load() > 200) { counted = now; ++g_slowRayFrames; }
        if (!Enabled()) return;
        g_slowSweep = true;  // 0.85.0: the caller only reports passes over 2.5x their usual and 8 ms more
        std::lock_guard lock(g_lock);
        Write("GPUSLOW", std::format("{} took {:.1f} ms on the graphics card (usually {:.1f}), a few frames before this line", pass, ms, usual));
    }

    void NoteShadowFine(std::uint64_t frame, const std::uint8_t* fine)
    {
        if (!Enabled()) return;
        std::vector<float> img(static_cast<std::size_t>(kFineW) * kFineH);
        for (std::size_t i = 0; i < img.size(); ++i) img[i] = fine[i] / 255.0f;
        const auto now = Clock::now();
        std::lock_guard lock(g_lock);
        Feed(kChShadow, frame, std::move(img), kFineW, kFineH, now);
    }

    void NoteThumb(std::uint64_t frame, const std::uint8_t* data, int tw, int th, int srcW, int srcH, std::uint32_t flags)
    {
        if (!Enabled() || !data || tw <= 0 || th <= 0) return;
        const std::size_t n = static_cast<std::size_t>(tw) * th;
        Thumb t;
        t.frame = frame;
        t.w = tw;
        t.h = th;
        t.fin.resize(n);
        std::vector<float> refl, gi, lamp;
        if (flags & 1u) refl.resize(n);
        if (flags & 2u) gi.resize(n);
        if (flags & 4u) lamp.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            std::uint32_t w[3];
            std::memcpy(w, data + i * 12, 12);
            t.fin[i] = w[0];
            if (flags & 1u) refl[i] = (std::max)(Half(w[1] & 0xFFFFu), 0.0f);
            if (flags & 2u) gi[i] = (std::max)(Half(w[1] >> 16), 0.0f);
            if (flags & 4u) lamp[i] = (std::max)(Half(w[2] & 0xFFFFu), 0.0f);
        }
        const auto now = Clock::now();
        std::lock_guard lock(g_lock);
        if (g_srcW && (srcW != g_srcW || srcH != g_srcH)) {
            const std::string text = std::format("render size {}x{} -> {}x{} (screenshot, resize or a DLSS mode change)", g_srcW, g_srcH, srcW, srcH);
            Write("RES", text);
            Keep("RES", text);
        }
        g_srcW = srcW;
        g_srcH = srcH;
        g_thumbs[frame % g_thumbs.size()] = std::move(t);
        g_newestThumb = (std::max)(g_newestThumb, frame);
        if (flags & 1u) Feed(kChRefl, frame, std::move(refl), tw, th, now);
        if (flags & 2u) Feed(kChGi, frame, std::move(gi), tw, th, now);
        if (flags & 4u) Feed(kChLamp, frame, std::move(lamp), tw, th, now);
        PumpPictures();
    }

    void NoteCharacterBounds(std::uint64_t frame, std::uint32_t instance, std::uint32_t mesh, std::uint32_t slot, float dist, const float ext[3],
        std::uint32_t nonFinite, bool leftOut, float restSize, std::uint32_t shape)
    {
        if (!Enabled()) return;
        const auto now = Clock::now();
        std::lock_guard lock(g_lock);
        // 0.79.1: by the copy's geometry, not its mesh number (as the guard since 0.34.6). The game reuses the numbers, so a
        // 0.3 m part inherited a 1.0 m part's usual size and was counted as collapsed every frame (104 in one run).
        const std::uint64_t key = (std::uint64_t(instance) << 32) | shape;
        CharSize& cs = g_charSizes[key];
        const float size = (std::max)({ ext[0], ext[1], ext[2] });
        std::string what;
        const std::uint32_t pulled = nonFinite >> 16;  // 0.5.215: vertices the shadow copy guard pulled back in
        nonFinite &= 0xFFFFu;
        // 0.42.8: a copy with no vertex counted has an inside-out box (span -42949672 m). It became the "usual" size, and
        // every later frame of that copy was logged as exploded.
        if (!nonFinite && size < 0.0f) return;
        if (nonFinite) {
            what = std::format("BROKEN: {} vertex position(s) are not numbers", nonFinite);
        } else if (cs.n >= 20 && size > (std::max)(cs.typical * 1.8f, cs.typical + 1.5f)) {
            what = std::format("EXPLODED: the copy spans {:.1f} x {:.1f} x {:.1f} m, usually ~{:.1f} m", ext[0], ext[1], ext[2], cs.typical);
        } else if (cs.n >= 20 && cs.typical > 0.6f && size < cs.typical * 0.3f) {
            what = std::format("COLLAPSED: the copy spans {:.2f} m, usually ~{:.1f} m", size, cs.typical);
        }
        if (what.empty()) {
            cs.typical = cs.n ? cs.typical * 0.9f + size * 0.1f : size;
            ++cs.n;
        }
        cs.lastFrame = frame;
        if (g_charSizes.size() > 4096)  // forget characters not seen for a minute
            std::erase_if(g_charSizes, [frame](const auto& kv) { return kv.second.lastFrame + 3600 < frame; });
        if (what.empty() || Quiet(now)) return;
        ++g_charAnomWindow;
        ++g_charAnomTotal;
        if (now - cs.lastEvent < std::chrono::seconds(3)) return;
        if (now - g_charEventSecond >= std::chrono::seconds(1)) { g_charEventSecond = now; g_charEventsThisSecond = 0; }
        if (++g_charEventsThisSecond > 3) return;
        cs.lastEvent = now;
        const std::uint32_t id = ++g_eventId;
        std::string recent = "; no slot change for it in the last 30 frames";
        if (const auto it = g_charHist.find(instance); it != g_charHist.end() && it->second.frame + 30 >= frame && it->second.frame <= frame + 8) {
            const auto& h = it->second;
            const long long ago = static_cast<long long>(frame) - static_cast<long long>(h.frame);
            recent = h.kind == kCharMesh ? std::format("; its mesh switched {} -> {} {} frame(s) {}", h.oldMesh, h.newMesh, ago < 0 ? -ago : ago, ago < 0 ? "later" : "earlier")
                   : h.kind == kCharHandover ? std::format("; it took over a slot {} frame(s) {}", ago < 0 ? -ago : ago, ago < 0 ? "later" : "earlier")
                   : h.kind == kCharGain ? std::format("; it got its shadow copy {} frame(s) {}", ago < 0 ? -ago : ago, ago < 0 ? "later" : "earlier")
                                         : std::format("; slot event {} {} frame(s) {}", h.kind, ago < 0 ? -ago : ago, ago < 0 ? "later" : "earlier");
        }
        if (pulled) recent += std::format("; the guard acted {} times (vertices pulled back in + stretched triangles dropped, 0.5.270)", pulled);
        else recent += "; the guard did not act (no learned box yet, or it was off)";
        if (leftOut) recent += std::format("; LEFT OUT of RT this frame (bind-pose size {:.1f} m, 0.5.272)", restSize);
        else if (restSize >= 0.0f) recent += std::format("; kept (bind-pose size {:.1f} m)", restSize);
        const std::string text = std::format("#{} frame {}: character instance {} (mesh {}, slot {}, {:.1f} m away): {}{}", id, frame, instance, mesh, slot, dist, what, recent);
        Write("CHAR", text);
        Keep("CHAR", text);
        RequestPicture(id, "CHAR", frame + kThumbLag, 0, 0, 1, 1, false, false);
    }

    void NoteGameState(const GameState& g)
    {
        if (!Enabled()) return;
        std::lock_guard lock(g_lock);
        std::string place = g.location.empty() ? std::string("(no location)") : g.location;
        if (!g.cell.empty() && g.cell != g.location) place += " / " + g.cell;
        place += g.interior ? " (interior)" : " (exterior)";
        if (place != g_place) {
            g_place = place;
            Write("PLACE", place);
            Keep("PLACE", place);
        }
        if (g.menus != g_menus) {
            g_menus = g.menus;
            g_menuOpen = !g.menus.empty();
            const std::string text = g.menus.empty() ? std::string("menus closed: detection on") : "open: " + g.menus + " (detection off)";
            Write("MENU", text);
            Keep("MENU", text);
        }
    }

    bool TakeProbeRequest(ProbeRequest& out)
    {
        if (!Enabled()) return false;
        std::lock_guard lock(g_lock);
        if (g_probeQueue.empty()) return false;
        out = g_probeQueue.front();
        g_probeQueue.pop_front();
        return true;
    }

    void OnProbeResult(const ProbeRequest& req, const std::uint8_t* d, std::size_t sampleBytes, std::uint32_t gridX, std::uint32_t gridY)
    {
        if (!Enabled() || !d) return;
        auto U = [](const std::uint8_t* s, std::size_t o) { std::uint32_t v; std::memcpy(&v, s + o, 4); return v; };
        auto F = [](const std::uint8_t* s, std::size_t o) { float v; std::memcpy(&v, s + o, 4); return v; };
        static const char* const kKinds[] = { "user", "pop", "sweep", "mark", "slow" };
        const char* kind = req.kind < 5 ? kKinds[req.kind] : "?";
        auto inst = [&](const std::uint8_t* s, std::size_t rec, std::uint32_t id) {
            const std::uint32_t lod = U(s, rec + 96), bones = U(s, rec + 4) >> 24;
            const float meshScale = F(s, rec + 176 + 48), instScale = F(s, rec + 44);
            const float extent = meshScale * 32767.0f * ((U(s, rec + 176) & 0x40000000u) ? 2.0f : 1.0f) * instScale;
            return std::format("record {} (family {}, material {}, mesh {}, {} tris, ~{:.1f} m{}) placed at ({:.1f}, {:.1f}, {:.1f})", id, lod & 0x1F,
                (lod >> 13) & 0x7FFF, U(s, rec + 96 + 4), U(s, rec + 176 + 32) / 3, extent * 2.0f, bones ? std::format(", skinned, {} bones", bones) : std::string(),
                F(s, rec + 32), F(s, rec + 36), F(s, rec + 40));
        };
        std::string text;
        if (U(d, 0) != 0x52545052u) {
            text = std::format("#{} ({}) not written", req.id, kind);
        } else if (F(d, 24) <= 0.0f) {
            text = std::format("#{} ({}) at screen ({:.2f}, {:.2f}): sky", req.id, kind, req.u, req.v);
        } else {
            const float dist = F(d, 12);
            std::string cam;
            if (U(d, 4)) {
                const float t = F(d, 8);
                const float tol = (std::max)(0.05f, dist * 0.02f);
                cam = std::format("camera ray hits {} at {:.2f} m: {}", inst(d, 64, U(d, 16)), t,
                    std::abs(t - dist) < tol ? std::string("matches the visible surface")
                    : t < dist ? std::format("{:.2f} m IN FRONT of the visible surface (an RT object the game doesn't draw there)", dist - t)
                               : std::format("{:.2f} m behind the visible surface (the visible mesh is missing from the RT scene)", t - dist));
            } else {
                cam = "camera ray misses the RT scene (the visible surface isn't in it)";
            }
            std::string sun;
            if (U(d, 32)) {
                sun = std::format("sun BLOCKED {:.2f} m from the surface by {} ({} face)", F(d, 36), inst(d, 320, U(d, 40)), U(d, 316) ? "front" : "back");
            } else {
                sun = "sun ray reaches the sun (lit by RT)";
            }
            if (U(d, 1504)) sun += std::format("; a hidden (mask 0x10) object {} at {:.2f} m would block it", U(d, 1508), F(d, 1512));
            text = std::format("#{} ({}) at screen ({:.2f}, {:.2f}): surface {:.2f} m away at ({:.1f}, {:.1f}, {:.1f}); {}; {}", req.id, kind, req.u, req.v, dist,
                F(d, 52), F(d, 56), F(d, 60), cam, sun);
            if ((req.kind == kProbeUser || req.kind == kProbeMark) && sampleBytes >= 2304) {  // 0.37.0
                const float sz = F(d, 60);
                std::string refl;
                if (U(d, 1716)) {
                    refl = "reflection ray (flat puddle, mirrored view ray): not traced (it points down or the pixel is sky)";
                } else if (U(d, 1664)) {
                    const std::uint32_t g = U(d, 1676);
                    refl = std::format("reflection ray (flat puddle, mirrored view ray, mask 0x09) hits {} at {:.2f} m, {:.2f} m {} the surface, {} face, hit group {}", inst(d, 1792, U(d, 1672)),
                        F(d, 1668), std::abs(F(d, 1688) - sz), F(d, 1688) >= sz ? "above" : "below", (g & 0x100u) ? "front" : "back", g & 0xFFu);
                    if ((g & 0x1FFu) == 3u) refl += " (the underside of a stand-in: reflection rays pass it)";  // 0.37.2
                } else {
                    refl = "reflection ray (flat puddle, mirrored view ray, mask 0x09) hits nothing: the game's sky / probe light fills in";
                }
                std::string down;
                if (U(d, 1720)) {
                    const float below = 3.0f - F(d, 1724);  // the RT ground's height relative to the visible surface
                    down = std::format("RT ground straight below the surface (mask 0x01): {} {:.2f} m {} the visible surface", inst(d, 2020, U(d, 1728)), std::abs(below),
                        below >= 0.0f ? "ABOVE" : "BELOW");
                } else {
                    down = "no RT solid within 200 m straight below the surface";
                }
                text += "; " + refl + "; " + down;
            }
        }
        if (req.kind != kProbeSlow) Write("PROBE", text);
        if (req.kind != kProbeSweep && req.kind != kProbeMark && req.kind != kProbeSlow) return;
        struct Info { std::uint32_t inFront = 0, visible = 0, blocks = 0; float gap = 0, dist = 0, minT = 1e30f; const std::uint8_t* s = nullptr; std::size_t rec = 0; };
        std::map<std::uint32_t, Info> by;
        std::uint32_t surfaces = 0, shadowed = 0, front = 0, behind = 0, miss = 0, glass = 0;
        for (std::uint32_t i = 1; i <= gridX * gridY; ++i) {
            const std::uint8_t* s = d + i * sampleBytes;
            if (U(s, 0) != 0x52545052u || F(s, 24) <= 0.0f) continue;
            ++surfaces;
            const float dist = F(s, 12);
            if (U(s, 4)) {
                const float t = F(s, 8);
                const bool bones = (U(s, 64 + 4) >> 24) != 0;
                if (t < dist - (std::max)(0.3f, dist * 0.03f) && U(s, 1516) != 0u) {
                    ++glass;  // 0.5.226: a see-through glass pane in front (the game draws glass without depth): not a phantom
                } else if (t < dist - (std::max)(0.3f, dist * 0.03f) && t > 0.6f && !bones) {
                    ++front;
                    auto& e = by[U(s, 16)];
                    ++e.inFront;
                    e.gap = (std::max)(e.gap, dist - t);
                    e.dist = t;
                    e.s = s;
                    e.rec = 64;
                } else if (t > dist + (std::max)(0.3f, dist * 0.03f)) {
                    ++behind;
                } else {
                    ++by[U(s, 16)].visible;
                }
            } else {
                ++miss;
            }
            if (U(s, 32)) {
                ++shadowed;
                auto& e = by[U(s, 40)];
                ++e.blocks;
                e.minT = (std::min)(e.minT, F(s, 36));
                if (!e.s) { e.s = s; e.rec = 320; }
            }
        }
        std::string list;
        int n = 0;
        for (const auto& [id, e] : by) {
            if (!e.inFront || n >= 5) continue;
            ++n;
            list += std::format(" | {} x{} (up to {:.2f} m in front, {:.1f} m away)", inst(e.s, e.rec, id), e.inFront, e.gap, e.dist);
        }
        std::string unseen;
        n = 0;
        std::vector<std::pair<std::uint32_t, const Info*>> blockers;
        for (const auto& [id, e] : by) if (e.blocks >= 3 && !e.visible && !e.inFront) blockers.push_back({ id, &e });
        std::sort(blockers.begin(), blockers.end(), [](const auto& a, const auto& b) { return a.second->blocks > b.second->blocks; });
        for (const auto& [id, e] : blockers) {
            if (++n > 3) break;
            unseen += std::format(" | {} shadows {} samples ({:.1f} m above them at the nearest)", inst(e->s, e->rec, id), e->blocks, e->minT);
        }
        // 0.85.0: the slowdown trap (RtProbe.hlsl, offsets 2248..2271)
        std::uint64_t crossed = 0;
        std::uint32_t most = 0, mostAt = 0, readable = 0, offCount = 0, offAt = 0, longAt = 0;
        float longest = 0, worstOff = 0;
        for (std::uint32_t i = 1; i <= gridX * gridY; ++i) {
            const std::uint8_t* s = d + i * sampleBytes;
            if (U(s, 0) != 0x52545052u) continue;
            const std::uint32_t n = U(s, 2256);
            crossed += n;
            if (n > most) { most = n; mostAt = i; }
            const float edge = F(s, 2248), off = F(s, 2252);
            if (!U(s, 4) || edge < 0.0f) continue;
            ++readable;
            if (!(edge <= longest)) { longest = edge; longAt = i; }
            if (!(off <= (std::max)(0.05f, F(s, 8) * 0.01f))) {
                ++offCount;
                if (!(off <= worstOff)) { worstOff = off; offAt = i; }
            }
        }
        std::string trap = std::format("; triangles crossed per camera ray: average {}, most {}", crossed / (gridX * gridY), most);
        if (most) {
            const std::uint8_t* s = d + mostAt * sampleBytes;
            const std::uint32_t lod = U(s, 2268);
            trap += std::format(" (mostly record {}: family {}, material {}, mesh {})", U(s, 2260), lod & 0x1F, (lod >> 13) & 0x7FFF, U(s, 2264));
        }
        if (longAt) {
            const std::uint8_t* s = d + longAt * sampleBytes;
            trap += std::format("; longest hit triangle {:.1f} m, {}", longest, inst(s, 64, U(s, 16)));
        }
        trap += std::format("; built shape differs from the mesh data at {} of {} readable hits", offCount, readable);
        if (offAt) {
            const std::uint8_t* s = d + offAt * sampleBytes;
            trap += std::format(" (up to {:.2f} m, {})", worstOff, inst(s, 64, U(s, 16)));
        }
        Write("SWEEP", std::format("{}#{} grid {}x{}: {} surfaces, {} in sun shadow, {} camera rays missed, {} hit behind the visible surface, "
                                   "{} through glass, {} hit IN FRONT of it{}{}{}",
            req.kind == kProbeSlow ? "(a ray pass turned slow) " : "", req.id, gridX, gridY, surfaces, shadowed, miss, behind, glass, front, list.empty() ? std::string() : " ->" + list,
            unseen.empty() ? std::string() : "; sun blockers not seen on screen:", unseen) + trap);
    }

    double GpuMsRecent(GpuChannel ch) { return ch < kGpuChannels ? g_gpuRecent[ch].load(std::memory_order_relaxed) : 0.0; }

    std::string PluginVersion()
    {
        static const std::string v = DllVersion();
        return v;
    }

    Summary GetSummary()
    {
        Summary s;
        s.on = Enabled();
        if (!s.on) return s;
        std::lock_guard lock(g_lock);
        s.pops = g_ch[kChShadow].popsTotal;
        s.flickers = g_ch[kChShadow].flickersTotal;
        s.shimmers = g_ch[kChShadow].shimmersTotal;
        for (int c = kChRefl; c < kChans; ++c) s.lightEvents += g_ch[c].popsTotal + g_ch[c].flickersTotal;
        s.hitches = g_hitchesTotal;
        s.probes = g_autoProbes;
        s.charAnomalies = g_charAnomTotal;
        s.pictures = g_picCount;
        s.scene = g_scene;
        s.charActive = g_charActive;
        s.charSlots = g_charSlots;
        s.charCands = g_charCands;
        s.charOver = g_charOver;
        s.file = g_fileName;
        s.place = g_place;
        return s;
    }

    void UserMark()
    {
        if (!Enabled()) return;
        std::lock_guard lock(g_lock);
        const auto now = Clock::now();
        std::uint32_t n = 0;
        for (const auto& k : g_kept) if (now - k.at <= std::chrono::seconds(10)) ++n;
        const std::uint32_t id = ++g_eventId;
        Write("MARK", std::format("#{} user mark (Alt+Numpad .) at {}: {} event(s) in the last 10 s; totals so far: {} pops, {} flickers, {} shimmer",
            id, g_place.empty() ? std::string("?") : g_place, n, g_ch[kChShadow].popsTotal, g_ch[kChShadow].flickersTotal, g_ch[kChShadow].shimmersTotal));
        for (const auto& k : g_kept)
            if (now - k.at <= std::chrono::seconds(10))
                Write("MARK", std::format("#{}   {:.1f} s ago: {}", id, std::chrono::duration<float>(now - k.at).count(), k.line));
        g_probeQueue.push_front({ 0.5f, 0.5f, kProbeMark, id });
        RequestPicture(id, "MARK", g_newestThumb ? g_newestThumb : g_frame.load(), 0, 0, 1, 1, false, true);
        g_hbNow = true;
    }
}
