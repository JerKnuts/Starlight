#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers
#include <RE/P/PlayerCamera.h>
#include <RE/U/UI.h>

#include "CamPath.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#include <ShlObj.h>
#include <Windows.h>

// Offsets read from a free camera flight on 1.16.244 (0.58.0 log):
//   camera state +0x70 position (3 floats), +0x7C pitch, +0x80 yaw (radians, 0..2 pi)
//   camera node  +0x80 world rotation (3 rows of 4 floats; row 1 = forward = (cp sy, cp cy, -sp)), +0xB0 world position
namespace campath
{
    namespace
    {
        constexpr float kPi = 3.14159265f;
        constexpr double kLead = 4.0, kTail = 2.0;  // still time before and after each take (RT settles; easy to trim)
        constexpr double kSmooth = 0.2;             // half width of the smoothing window, seconds (takes the head bob out)
        constexpr double kMaxSeconds = 300.0;

        struct Pose
        {
            double t;
            float  x, y, z, pitch, yaw;  // pitch and yaw unwrapped, so they can be averaged and interpolated
        };

        std::atomic<bool> g_wantRecord{ false }, g_wantPlay{ false }, g_playing{ false }, g_queued{ false };
        std::atomic<int>  g_rtRequest{ -1 };

        // main thread only
        std::vector<Pose> g_track;
        bool              g_recording = false;
        double            g_start = 0.0;
        int               g_take = -1;  // 0 = RT off, 1 = RT on
        float             g_worstMiss = 0.0f;
        Pose              g_written{};
        bool              g_haveWritten = false;

        double Now()
        {
            LARGE_INTEGER c, f;
            QueryPerformanceCounter(&c);
            QueryPerformanceFrequency(&f);
            return static_cast<double>(c.QuadPart) / static_cast<double>(f.QuadPart);
        }

        bool ReadCamera(float pos[3], float fwd[3], std::uint8_t** state, bool& free)
        {
            __try {
                const auto* cam = RE::PlayerCamera::GetSingleton();
                if (!cam || !cam->currentState || !cam->cameraRoot.get()) return false;
                const auto* node = reinterpret_cast<const std::uint8_t*>(cam->cameraRoot.get());
                std::memcpy(fwd, node + 0x90, 12);
                std::memcpy(pos, node + 0xB0, 12);
                *state = static_cast<std::uint8_t*>(cam->currentState);
                free = false;
                for (std::uint32_t i = RE::CameraState::kFreeWalk; i <= RE::CameraState::kFreeTethered; ++i)
                    free = free || cam->QCameraEquals(static_cast<RE::CameraState>(i));
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        bool WriteCamera(std::uint8_t* state, const float v[5])
        {
            __try {
                std::memcpy(state + 0x70, v, 20);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        // 0.60.0: playback sets the scene up itself by typing into the console, as a player would (CommonLibSF has no call
        // that runs a console command). Nothing is typed unless the console is really open.
        bool ConsoleOpenGuarded(const RE::UI* ui, const RE::BSFixedString* name, bool& open)
        {
            __try {
                open = ui->IsMenuOpen(*name);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }
        bool MenuIsOpen(const RE::BSFixedString& name)
        {
            bool open = false;
            const auto* ui = RE::UI::GetSingleton();
            return ui && ConsoleOpenGuarded(ui, &name, open) && open;
        }
        bool ConsoleOpen()
        {
            static const RE::BSFixedString console("Console");
            return MenuIsOpen(console);
        }
        // 0.61.2: "console commands will disable achievements" (owner): a message box that waits for E
        bool MessageBoxOpen()
        {
            static const RE::BSFixedString box("MessageBoxMenu");
            return MenuIsOpen(box);
        }

        constexpr WORD kConsoleKey = 0x29;  // the key left of 1 (scan code)
        std::deque<std::pair<WORD, bool>> g_keys;  // scan code, down
        double g_nextKey = 0.0, g_stepSince = 0.0;
        void Press(WORD scan) { g_keys.push_back({ scan, true }), g_keys.push_back({ scan, false }); }
        void Type(const char* command)
        {
            for (const char* c = command; *c; ++c) Press(static_cast<WORD>(MapVirtualKeyW(VkKeyScanA(*c) & 0xFF, MAPVK_VK_TO_VSC)));
            Press(static_cast<WORD>(MapVirtualKeyW(VK_RETURN, MAPVK_VK_TO_VSC)));
        }
        bool GameInFront()
        {
            DWORD pid = 0;
            const HWND front = GetForegroundWindow();
            if (front) GetWindowThreadProcessId(front, &pid);
            return pid == GetCurrentProcessId();
        }
        void SendNextKey(double now)
        {
            if (g_keys.empty() || now < g_nextKey || !GameInFront()) return;
            INPUT in{};
            in.type = INPUT_KEYBOARD;
            in.ki.wScan = g_keys.front().first;
            in.ki.dwFlags = KEYEVENTF_SCANCODE | (g_keys.front().second ? 0 : KEYEVENTF_KEYUP);
            SendInput(1, &in, sizeof(in));
            g_keys.pop_front();
            g_nextKey = now + 0.03;
        }

        // open the console, run the commands, close it
        enum class Step { kIdle, kKeysUp, kOpening, kTyping, kClosing, kPopup };
        Step                     g_step = Step::kIdle;
        std::vector<std::string> g_commands;
        int                      g_boxPresses = 0;
        void StartConsole(std::vector<std::string> commands, double now)
        {
            g_commands = std::move(commands);
            g_boxPresses = 0;
            g_step = Step::kKeysUp;
            g_stepSince = now;
        }
        // false = it did not work (the console never opened or closed)
        bool RunConsole(double now)
        {
            SendNextKey(now);
            const bool late = now - g_stepSince > 5.0;
            const auto next = [&](Step s) { g_step = s, g_stepSince = now; };
            switch (g_step) {
            case Step::kKeysUp:  // Alt still held would turn the typing into shortcuts
                if (!((GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_NEXT)) & 0x8000)) {
                    if (!ConsoleOpen()) Press(kConsoleKey);
                    next(Step::kOpening);
                }
                break;
            case Step::kOpening:
                if (ConsoleOpen() && g_keys.empty() && now - g_stepSince > 0.5) {
                    for (const auto& c : g_commands) Type(c.c_str());
                    next(Step::kTyping);
                }
                break;
            case Step::kTyping:
                if (g_keys.empty() && now - g_nextKey > 0.3) {
                    Press(kConsoleKey);
                    next(Step::kClosing);
                }
                break;
            case Step::kClosing:
                if (g_keys.empty() && !ConsoleOpen() && now - g_stepSince > 0.3) next(Step::kPopup);
                break;
            case Step::kPopup:  // E only while the box is really there: otherwise it would use whatever is in front
                if (!g_keys.empty() || now - g_stepSince < 0.7) break;
                if (MessageBoxOpen() && g_boxPresses < 3) {
                    ++g_boxPresses;
                    REX::INFO("Starlight: [campath] a message box is open: pressing E");
                    Press(static_cast<WORD>(MapVirtualKeyW('E', MAPVK_VK_TO_VSC)));
                    next(Step::kPopup);
                } else {
                    g_step = Step::kIdle;
                }
                break;
            default: break;
            }
            if (late && g_step != Step::kIdle) {
                g_keys.clear();
                g_step = Step::kIdle;
                return false;
            }
            return true;
        }

        // what playback changed and has to put back
        enum class Phase { kNone, kEntering, kPlaying, kLeaving };
        Phase       g_phase = Phase::kNone;
        bool        g_hidHud = false, g_enteredFree = false;
        std::string g_result;

        float Near(float angle, float to)  // the same direction, within half a turn of `to`
        {
            while (angle - to > kPi) angle -= 2.0f * kPi;
            while (to - angle > kPi) angle += 2.0f * kPi;
            return angle;
        }
        float Wrap(float a)
        {
            a = std::fmod(a, 2.0f * kPi);
            return a < 0.0f ? a + 2.0f * kPi : a;
        }

        std::filesystem::path TrackFile()
        {
            PWSTR docs = nullptr;
            std::filesystem::path p;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs)))
                p = std::filesystem::path(docs) / L"My Games" / L"Starfield" / L"SFSE" / L"Logs" / L"Starlight Logs" / L"campath.txt";
            CoTaskMemFree(docs);
            return p;
        }
        void Save()
        {
            std::ofstream f(TrackFile(), std::ios::trunc);
            for (const auto& p : g_track) f << std::format("{:.4f} {:.4f} {:.4f} {:.4f} {:.5f} {:.5f}\n", p.t, p.x, p.y, p.z, p.pitch, p.yaw);
            if (!f) REX::WARN("Starlight: [campath] the track could not be saved; it lasts until the game closes");
        }
        void Load()
        {
            std::ifstream f(TrackFile());
            Pose p{};
            while (f >> p.t >> p.x >> p.y >> p.z >> p.pitch >> p.yaw) g_track.push_back(p);
        }

        // the smoothed pose at time t: the average of the interpolated track over a short window
        Pose Sample(double t)
        {
            const auto at = [](double s) {
                if (s <= g_track.front().t) return g_track.front();
                if (s >= g_track.back().t) return g_track.back();
                const auto it = std::lower_bound(g_track.begin(), g_track.end(), s, [](const Pose& p, double v) { return p.t < v; });
                const Pose &b = *it, &a = *(it - 1);
                const float k = b.t > a.t ? static_cast<float>((s - a.t) / (b.t - a.t)) : 0.0f;
                const auto mix = [k](float u, float v) { return u + (v - u) * k; };
                return Pose{ s, mix(a.x, b.x), mix(a.y, b.y), mix(a.z, b.z), mix(a.pitch, b.pitch), mix(a.yaw, b.yaw) };
            };
            // the window shrinks towards the ends, so the path starts and ends exactly where the recording did
            const double half = (std::max)(0.0, (std::min)({ kSmooth, t - g_track.front().t, g_track.back().t - t }));
            Pose sum{ t, 0, 0, 0, 0, 0 };
            constexpr int kTaps = 9;
            for (int i = 0; i < kTaps; ++i) {
                const Pose p = at(t + half * (2.0 * i / (kTaps - 1) - 1.0));
                sum.x += p.x / kTaps, sum.y += p.y / kTaps, sum.z += p.z / kTaps;
                sum.pitch += p.pitch / kTaps, sum.yaw += p.yaw / kTaps;
            }
            return sum;
        }

        // 0.61.0: walking bob. It follows the distance walked, not the clock, so both takes move exactly alike.
        constexpr float kBobUp = 0.035f, kBobSide = 0.022f;  // metres
        std::vector<float> g_phase2;  // per pose: stride phase (one stride = two steps = 2 pi)
        void BuildStrides()
        {
            g_phase2.assign(g_track.size(), 0.0f);
            for (std::size_t i = 1; i < g_track.size(); ++i) {
                const Pose &a = g_track[i - 1], &b = g_track[i];
                const float d = std::hypot(b.x - a.x, b.y - a.y), dt = static_cast<float>(b.t - a.t);
                const float step = (std::max)(0.75f, dt > 0.0f ? d / dt * 0.4f : 0.0f);  // faster = longer steps
                g_phase2[i] = g_phase2[i - 1] + (d < 1.0f ? d / step * kPi : 0.0f);      // a jump (teleport) is no walking
            }
        }
        void AddBob(Pose& p, double t)
        {
            const auto index = [](double s) {
                const auto it = std::lower_bound(g_track.begin(), g_track.end(), s, [](const Pose& q, double v) { return q.t < v; });
                return static_cast<std::size_t>((std::min<std::ptrdiff_t>)(it - g_track.begin(), static_cast<std::ptrdiff_t>(g_track.size()) - 1));
            };
            const std::size_t i = index(t);
            float phase = g_phase2[i];
            if (i > 0 && g_track[i].t > g_track[i - 1].t) {
                const float k = static_cast<float>((std::clamp)((t - g_track[i - 1].t) / (g_track[i].t - g_track[i - 1].t), 0.0, 1.0));
                phase = g_phase2[i - 1] + (g_phase2[i] - g_phase2[i - 1]) * k;
            }
            // full bob at walking pace, none while standing: from the speed over the last and next 0.4 s
            const Pose a = Sample((std::max)(t - 0.4, g_track.front().t)), b = Sample((std::min)(t + 0.4, g_track.back().t));
            const float speed = b.t > a.t ? std::hypot(b.x - a.x, b.y - a.y) / static_cast<float>(b.t - a.t) : 0.0f;
            const float weight = (std::clamp)(speed / 1.2f, 0.0f, 1.0f);
            p.z += weight * kBobUp * (std::abs(std::sin(phase)) - 0.64f);  // a lift per step, around the recorded height
            const float side = weight * kBobSide * std::sin(phase);       // a sway per stride
            p.x += side * std::cos(p.yaw);
            p.y -= side * std::sin(p.yaw);
        }

        void StopPlaying(const char* why, double now)
        {
            g_take = -1;
            g_rtRequest = 1;  // leave ray tracing on
            REX::INFO("Starlight: [campath] playback {}; the camera was at most {:.3f} m off the track", why, g_worstMiss);
            g_result = why;
            std::vector<std::string> undo;
            if (g_hidHud) undo.push_back("tm");
            if (g_enteredFree) undo.push_back("tfc");
            g_hidHud = g_enteredFree = false;
            g_keys.clear();
            g_phase = Phase::kLeaving;
            StartConsole(std::move(undo), now);
        }

        void Tick(Say say)
        {
            const double now = Now();
            const bool record = g_wantRecord.exchange(false), play = g_wantPlay.exchange(false);
            if (!record && !play && !g_recording && g_phase == Phase::kNone) return;

            float pos[3]{}, fwd[3]{};
            std::uint8_t* state = nullptr;
            bool free = false;
            const bool readable = ReadCamera(pos, fwd, &state, free);

            if (g_phase == Phase::kLeaving) {
                const bool ok = RunConsole(now);
                if (g_step == Step::kIdle) {
                    g_phase = Phase::kNone;
                    g_playing = false;
                    say(ok ? g_result.c_str() : "could not use the console: type tm and tfc yourself");
                }
                return;
            }
            if (!readable) {
                if (g_phase != Phase::kNone) StopPlaying("stopped: camera unreadable", now);
                return;
            }

            // 0.61.1: Alt+Page Down while recording did nothing at all (owner); it ends the recording like Alt+Page Up
            const bool endByPlay = play && g_recording;
            if ((record || endByPlay) && g_phase == Phase::kNone) {
                g_recording = !g_recording;
                if (g_recording) {
                    g_track.clear();
                    g_start = now;
                    say("recording; Alt+Page Up stops");
                } else if (g_track.size() > 10) {
                    Save();
                    REX::INFO("Starlight: [campath] recorded {:.1f} s, {} poses", g_track.back().t, g_track.size());
                    say(std::format("recorded {:.0f} s; Alt+Page Down plays it", g_track.back().t).c_str());
                } else {
                    g_track.clear();  // so the saved track is loaded again
                    say("too short, nothing recorded");
                }
            }

            if (g_recording) {
                const float len = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
                const double t = now - g_start;
                if (len > 0.9f && len < 1.1f && t < kMaxSeconds && (g_track.empty() || t > g_track.back().t + 0.005)) {
                    float pitch = std::asin((std::clamp)(-fwd[2] / len, -1.0f, 1.0f)), yaw = std::atan2(fwd[0], fwd[1]);
                    if (!g_track.empty()) pitch = Near(pitch, g_track.back().pitch), yaw = Near(yaw, g_track.back().yaw);
                    g_track.push_back({ t, pos[0], pos[1], pos[2], pitch, yaw });
                }
                return;
            }

            if (play && !endByPlay) {
                if (g_phase != Phase::kNone) return StopPlaying("stopped", now);
                if (g_track.empty()) Load();
                if (g_track.size() <= 10) return say("no track yet: Alt+Page Up records one");
                const float dx = pos[0] - g_track[0].x, dy = pos[1] - g_track[0].y, dz = pos[2] - g_track[0].z;
                if (dx * dx + dy * dy + dz * dz > 300.0f * 300.0f) return say("the track was recorded somewhere else");
                BuildStrides();
                g_playing = true;  // from here no on-screen messages
                g_worstMiss = 0.0f;
                g_enteredFree = !free;
                g_hidHud = true;
                std::vector<std::string> setup;
                if (g_enteredFree) setup.push_back("tfc");  // free camera; 0.61.3: the world keeps moving (frozen people looked staged)
                setup.push_back("tm");                        // no HUD, no menus
                g_phase = Phase::kEntering;
                StartConsole(std::move(setup), now);
                return;
            }

            if (g_phase == Phase::kEntering) {
                if (!RunConsole(now)) {
                    // nothing was typed if the console never opened, so there is nothing to undo
                    g_phase = Phase::kNone;
                    g_playing = false;
                    g_hidHud = g_enteredFree = false;
                    return say("could not use the console; nothing was played");
                }
                if (g_step != Step::kIdle) return;
                if (!free) {
                    g_enteredFree = false;
                    return StopPlaying("stopped: the free camera did not start", now);
                }
                g_phase = Phase::kPlaying;
                g_take = 0;
                g_start = now;
                g_haveWritten = false;
                g_rtRequest = 0;
                REX::INFO("Starlight: [campath] playing {:.1f} s: ray tracing off, then on", g_track.back().t);
            }

            if (g_take < 0) return;
            if (!free) {
                g_enteredFree = false;  // already out: tfc would go back in
                return StopPlaying("stopped: left the free camera", now);
            }
            const double length = g_track.back().t, takeLength = kLead + length + kTail;
            if (now - g_start >= takeLength) {
                if (g_take == 1) return StopPlaying("finished", now);
                g_take = 1;
                g_start = now;
                g_haveWritten = false;
                g_rtRequest = 1;
            }
            // did the camera go where the last frame put it? (collision or the state's own movement would show here)
            if (g_haveWritten && now - g_start > 1.0) {
                const float dx = pos[0] - g_written.x, dy = pos[1] - g_written.y, dz = pos[2] - g_written.z;
                const double t = now - g_start - kLead;
                if (t < 0.0 || t > length) g_worstMiss = (std::max)(g_worstMiss, std::sqrt(dx * dx + dy * dy + dz * dz));
            }
            const double along = (std::clamp)(now - g_start - kLead, 0.0, length);
            Pose p = Sample(along);
            AddBob(p, along);
            const float v[5] = { p.x, p.y, p.z, Wrap(p.pitch), Wrap(p.yaw) };
            if (!WriteCamera(state, v)) return StopPlaying("stopped: camera unwritable", now);
            g_written = p;
            g_haveWritten = true;
        }
    }

    void ToggleRecord() { g_wantRecord = true; }
    void TogglePlay() { g_wantPlay = true; }
    bool Playing() { return g_playing.load(); }
    int  TakeRtRequest() { return g_rtRequest.exchange(-1); }

    void Poll(Say say)
    {
        if (g_queued.exchange(true)) return;
        const auto* tasks = SFSE::GetTaskInterface();
        if (!tasks) {
            g_queued = false;
            return;
        }
        tasks->AddTask([say] {
            Tick(say);
            g_queued = false;
        });
    }
}
