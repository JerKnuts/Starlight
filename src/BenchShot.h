#pragma once
// 0.6.122: a picture of the game window for the settings benchmark.
#include <filesystem>

namespace rt::bench
{
    // Copies what the game window shows (after all processing) and writes it as a JPEG on a background thread.
    // False when the game is not in front or the copy fails. width/height: the window's size. half (0.6.143): save at half
    // that, so a tester's Bench folder is small enough to send.
    bool SaveWindowPicture(const std::filesystem::path& file, int& width, int& height, bool half = false);
}
