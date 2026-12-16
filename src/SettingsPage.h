#pragma once

// 0.6.125: Starlight's page in OSF Settings (mod id "starlight", dist/SFSE/Plugins/OSF/Settings/schemas/starlight.json).
// Optional: without OSF Settings (or without the schema) the Gameplay Options from Starlight.esm are used as before.
namespace rt::osf
{
    struct Values
    {
        bool rayTracing = true;
        int  quality = 4;           // 1 low .. 5 insane
        int  reflectionAmount = 1;  // 0 low, 1 normal (0.43.16: default), 2 maximum
        // reflections, bounce light, RT lamps, sun shadows, glass reflections, Ray Reconstruction, water (main.cpp's MenuEffect)
        bool effect[7] = { true, true, true, true, true, true, true };
        bool glassRefraction = true;  // 0.44.0: what is behind glass shifts as through a real pane
    };

    void Init();             // at SFSE kPostLoad
    bool Read(Values& out);  // false until OSF Settings has delivered Starlight's values
}
