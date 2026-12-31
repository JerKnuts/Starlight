#include "SettingsPage.h"

#include <SFSE/SFSE.h>

#include "OSFSettings.h"

#include <mutex>

namespace rt::osf
{
    namespace
    {
        constexpr const char* kMod = "starlight";
        constexpr const char* kEffectKey[8] = { "reflections", "bounceLight", "rtLamps", "sunShadows", "glassReflections",
            "rayReconstruction", "waterReflections", "ambientOcclusion" };

        OSFSettings::API::Client g_client;
        std::mutex g_lock;
        Values     g_values;
        bool       g_have = false;

        // Called by OSF Settings (an SFSE task) once its values are ready and again after every change: reread them all.
        void OnChanged(const char*, const char*, void*) noexcept
        {
            using OSFSettings::API::Status;
            Values v;
            {
                const std::scoped_lock lock(g_lock);
                if (g_have) v = g_values;  // 0.48.10: a read that fails below keeps the last value, not the built-in default
            }
            // The first read decides whether the page is there at all (an OSF Settings without our schema: UnknownMod).
            if (const auto status = g_client.GetBool(kMod, "rayTracing", &v.rayTracing); status != Status::Ok) {
                REX::WARN("Starlight: OSF Settings: cannot read 'rayTracing' (status {})", static_cast<std::uint32_t>(status));
                return;
            }
            g_client.GetBool(kMod, "startOff", &v.startOff);  // 0.116.0
            for (int e = 0; e < 8; ++e) {
                if (const auto status = g_client.GetBool(kMod, kEffectKey[e], &v.effect[e]); status != Status::Ok) {
                    REX::WARN("Starlight: OSF Settings: cannot read '{}' (status {})", kEffectKey[e], static_cast<std::uint32_t>(status));
                }
            }
            g_client.GetBool(kMod, "glassRefraction", &v.glassRefraction);  // 0.44.0
            // 0.52.0: key settings; 0xFF (kUnboundKey) = cleared
            const auto readKey = [&](const char* name, int& out) {
                std::uint32_t k = 0;
                if (g_client.GetKey(kMod, name, &k) == Status::Ok) out = k == OSFSettings::API::kUnboundKey ? 0 : static_cast<int>(k);
            };
            for (int i = 0; i < kKeyCount; ++i) readKey(kKeyNames[i], v.key[i]);
            char text[32]{};
            std::uint32_t required = 0;
            if (g_client.GetEnum(kMod, "quality", text, sizeof(text), &required) == Status::Ok) {
                const std::string_view q = text;
                v.quality = q == "low" ? 1 : q == "medium" ? 2 : q == "high" ? 3 : q == "insane" ? 5 : 4;
            }
            if (g_client.GetEnum(kMod, "reflectionAmount", text, sizeof(text), &required) == Status::Ok) {
                const std::string_view a = text;
                v.reflectionAmount = 2;  // 0.46.1: 5 levels, default 3 (0.45.3: default level 5 (0.45.0: "l1".."l10" = 0..9 (starts at 10)
                if (a.size() >= 2 && a[0] == 'l') { int n = 0; for (std::size_t c = 1; c < a.size() && a[c] >= '0' && a[c] <= '9'; ++c) n = n * 10 + (a[c] - '0'); if (n >= 1 && n <= 5) v.reflectionAmount = n - 1; }
            }
            const std::scoped_lock lock(g_lock);
            if (!g_have) REX::INFO("Starlight: settings come from OSF Settings (Gameplay Options choices are ignored)");
            g_values = v;
            g_have = true;
        }
    }

    void Init()
    {
        if (!g_client.Init()) {
            REX::INFO("Starlight: OSF Settings not installed; using Gameplay Options (Starlight.esm)");
            return;
        }
        OSFSettings::API::Subscription subscription = 0;
        const auto status = g_client.Subscribe(kMod, &OnChanged, nullptr, &subscription);
        if (status != OSFSettings::API::Status::Ok)
            REX::WARN("Starlight: OSF Settings found but Starlight's page is not (status {}); using Gameplay Options",
                static_cast<std::uint32_t>(status));
    }

    void SetEffect(int e, bool on)
    {
        const auto* tasks = SFSE::GetTaskInterface();
        if (e < 0 || e >= 8 || !tasks) return;
        {
            const std::scoped_lock lock(g_lock);
            if (!g_have) return;
            g_values.effect[e] = on;  // so the next read can't see the old value
        }
        tasks->AddTask([e, on] {
            if (const auto status = g_client.SetBool(kMod, kEffectKey[e], on); status != OSFSettings::API::Status::Ok)
                REX::WARN("Starlight: OSF Settings: cannot set '{}' (status {})", kEffectKey[e], static_cast<std::uint32_t>(status));
        });
    }

    void SetRayTracing(bool on)
    {
        const auto* tasks = SFSE::GetTaskInterface();
        if (!tasks) return;
        {
            const std::scoped_lock lock(g_lock);
            if (!g_have) return;
            g_values.rayTracing = on;  // so the next read can't see the old value
        }
        tasks->AddTask([on] {
            if (const auto status = g_client.SetBool(kMod, "rayTracing", on); status != OSFSettings::API::Status::Ok)
                REX::WARN("Starlight: OSF Settings: cannot set 'rayTracing' (status {})", static_cast<std::uint32_t>(status));
        });
    }

    bool Read(Values& out)
    {
        const std::scoped_lock lock(g_lock);
        if (g_have) out = g_values;
        return g_have;
    }
}
