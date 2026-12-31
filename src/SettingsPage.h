#pragma once

// 0.6.125: Starlight's page in OSF Settings (mod id "starlight", dist/SFSE/Plugins/OSF/Settings/schemas/starlight.json).
// Optional: without OSF Settings (or without the schema) the Gameplay Options from Starlight.esm are used as before.
namespace rt::osf
{
    // 0.53.0: every Starlight key as an OSF Settings key setting (schema keys, in this order)
    inline constexpr int kKeyCount = 18;
    inline constexpr const char* kKeyNames[kKeyCount] = { "masterToggleKey", "overlayKey", "benchmarkKey", "giKey", "rtLampKey", "sunToggleKey",
        "thinGlassKey", "localLightKey", "thickGlassKey", "glassSeparateKey", "glassReflKey", "sharpGlassKey", "reflectDebugKey", "probeKey",
        "pixCaptureKey", "litTestKey", "skipPassKey", "aoKey" };

    struct Values
    {
        bool rayTracing = true;
        bool startOff = false;      // 0.116.0: ray tracing stays off at the start until the on/off key or the switch above
        int  quality = 2;           // 1 low .. 5 insane (0.53.4: default Medium)
        int  reflectionAmount = 2;  // 0.46.1: 0..4 = levels 1..5, default level 3
        // reflections, bounce light, RT lamps, sun shadows, glass reflections, Ray Reconstruction, water, ambient occlusion (main.cpp's MenuEffect)
        bool effect[8] = { true, true, true, true, true, true, true, true };
        bool glassRefraction = true;  // 0.44.0: what is behind glass shifts as through a real pane
        // 0.52.0: keys chosen in the OSF Settings menu (Windows virtual-key codes, 0 = unbound, -1 = not delivered)
        int  key[kKeyCount];  // in the order of kKeyNames; filled with -1 until delivered
        Values() { for (int& k : key) k = -1; }
    };

    void Init();             // at SFSE kPostLoad
    bool Read(Values& out);  // false until OSF Settings has delivered Starlight's values
    // 0.64.3: makes the page show what the plugin did to an effect (safe start, slow-frame guard). e indexes Values::effect.
    void SetEffect(int e, bool on);
    // 0.115.1: the page's Ray Tracing switch (bStartAllOff=1 sets it Off at the start).
    void SetRayTracing(bool on);
}
