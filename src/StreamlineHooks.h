#pragma once
#include <string>
// 0.4.11: Streamline (sl.interposer.dll) hooks on Starfield.exe's import table. Step 1 toward DLSS Ray Reconstruction:
// log only, every call is passed through unchanged.

namespace rt
{
    // Call once at plugin load (before the game calls slInit, so the loaded features are logged too).
    // 0.5.0: rayReconstruction = load DLSS-RR and run it in place of DLSS-SR once its inputs are ready.
    void InstallStreamlineLogging(bool rayReconstruction);
    bool DlssMissing();  // 0.109.0: Streamline dropped the DLSS upscaler at this start
    void RequestDlssHistoryReset();  // 0.6.76: the next few slSetConstants calls carry reset = true (scene reset on a load)
    bool RayReconstructionWanted();
    // 0.5.156: why RR was switched off at start-up (wrong or mixed Streamline files), or empty.
    const std::string& RayReconstructionBlockedReason();
    // 0.5.13: pause Ray Reconstruction live (the game's DLSS-SR runs instead). Returns true when now paused.
    void SetRrPaused(bool paused);  // 0.5.28: baseline off = paused
    bool RrPaused();                // 0.5.77 (F8 master switch)
    int FrameGenMode();             // 0.5.90: -1 unknown, 0 off, 1 on, 2 auto (the game's slDLSSGSetOptions)
    // 0.5.4: the game ran DLSS within the last 2 seconds (the RR guide pass is skipped otherwise).
    bool DlssRunning();
    // 0.25.3: how many times the game has switched DLSS off on the main view (maps and full-screen menus do).
    unsigned DlssOffCount();
    bool DlssJustSwitchedOff();  // 0.57.7: menus do this; all RT GPU work waits (at most 3 s)
    // 0.6.143 (benchmark): the game's latest DLSS mode (sl::DLSSMode, -1 = never set) and its output and render sizes.
    struct DlssInfo { int mode = -1; unsigned outWidth = 0, outHeight = 0, inWidth = 0, inHeight = 0; };
    DlssInfo GetDlssInfo();
    // 0.5.7: DLSS Ray Reconstruction ran in place of DLSS-SR on the latest DLSS frame.
    bool RayReconstructionRunning();
}
