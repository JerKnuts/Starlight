#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct ID3D12Device;

// 0.6.68: lines that make a tester's log readable without asking them questions.
namespace rt::report
{
    // 0.6.144: a path (or any text) with the Windows user name replaced: "...\\Users\\<user>\\...". Use it for every
    // folder that goes into a log: testers send these files to other people.
    std::string NoUser(std::string text);
    bool NotNvidia();  // 0.6.145: the game's graphics card is known and is not an NVIDIA one
    std::vector<std::string> SystemLines(ID3D12Device* device);  // 0.6.143: the same facts, for the benchmark's info.txt
    void LogSystem(ID3D12Device* device);  // once: graphics card, driver, video memory, CPU, RAM, Windows
    void LogModules();                     // once, in game: DLLs loaded from outside Windows (plugins, overlays, injectors)
    void FrameTick(bool loading);          // every frame: a session summary line after 1 minute, then every 5 minutes
}
