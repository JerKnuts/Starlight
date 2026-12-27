#pragma once
// 0.6.122: a picture of the game window for the settings benchmark.
#include <filesystem>
#include <string>

namespace rt::bench
{
    // Copies what the game window shows (after all processing) and writes it as a JPEG on a background thread.
    // False when the game is not in front or the copy fails. width/height: the window's size. half (0.6.143): save at half
    // that, so a tester's Bench folder is small enough to send.
    bool SaveWindowPicture(const std::filesystem::path& file, int& width, int& height, bool half = false);

    // 0.68.0: a banner at the top of the game window while the benchmark runs; empty text hides it. It takes no input
    // and no focus, and is left out of screen captures. pictures: the run takes pictures, so if Windows cannot leave the
    // banner out of them it is not shown at all.
    void Notice(const std::wstring& text, bool pictures);

    // 0.72.0: the results panel in the middle of the game window after a run; empty text hides it. Unlike the banner it
    // shows up in screenshots, so it can be sent on.
    void Results(const std::wstring& text);
}
