#pragma once

// 0.59.0: camera tracks for before/after videos. Walk (or fly) a path to record it, then play it back in the free camera
// twice, ray tracing off and then on, with the same timing. 0.60.0: playback enters the free camera, hides the HUD and
// puts both back by itself. Development copy only.
namespace campath
{
    using Say = void (*)(const char* state);  // shows an on-screen message

    void ToggleRecord();   // any thread
    void TogglePlay();     // any thread
    void Poll(Say say);    // every presented frame; the work runs on the game's main thread
    bool Playing();        // messages stay off the screen while true
    int  TakeRtRequest();  // -1 = none, 0 = ray tracing off, 1 = on
}
