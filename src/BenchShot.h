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

    // 0.101.5: a message for the player in the same place (the game's own corner messages leave fast and share the corner
    // with the game's tips). Up to 5 are stacked, one line each; a new one with the same key takes the old one's line. The
    // time stands still while the game is not in front. The benchmark's banner and results go before them. False when the
    // banner cannot be seen (exclusive full screen, Wine, no window): show it another way.
    bool Message(const std::string& key, const std::wstring& text, unsigned seconds);
}
