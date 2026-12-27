#pragma once
// 0.49.10: the graphics card's clocks, power, temperature and load, for the benchmark's results (the same build at the same
// spot measured 19 and 21.5 fps in different launches). Read through NVML, the library NVIDIA's driver installs in System32.
// Without it (another maker's card) Read returns false. Needs Windows.h before it.

namespace rt::gpustats
{
    struct Sample
    {
        unsigned coreMHz = 0, memMHz = 0, tempC = 0, loadPct = 0;
        double   watts = 0.0;
        unsigned long long throttle = 0;                // 0.81.3: NVML clocks throttle reasons (bit mask)
        unsigned long long cardUsed = 0, cardTotal = 0;  // 0.81.3: video memory used by every program, bytes
    };

    inline bool Read(Sample& out)
    {
        struct Utilization { unsigned gpu, memory; };
        struct Memory { unsigned long long total, free, used; };
        using Device = void*;
        struct Api
        {
            Device device = nullptr;
            int (*clock)(Device, int, unsigned*) = nullptr;
            int (*power)(Device, unsigned*) = nullptr;
            int (*temperature)(Device, int, unsigned*) = nullptr;
            int (*utilization)(Device, Utilization*) = nullptr;
            int (*throttle)(Device, unsigned long long*) = nullptr;
            int (*memory)(Device, Memory*) = nullptr;
        };
        static const Api api = [] {
            Api a;
            const HMODULE dll = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!dll) return a;
            const auto init = reinterpret_cast<int (*)()>(GetProcAddress(dll, "nvmlInit_v2"));
            const auto byIndex = reinterpret_cast<int (*)(unsigned, Device*)>(GetProcAddress(dll, "nvmlDeviceGetHandleByIndex_v2"));
            a.clock = reinterpret_cast<decltype(a.clock)>(GetProcAddress(dll, "nvmlDeviceGetClockInfo"));
            a.power = reinterpret_cast<decltype(a.power)>(GetProcAddress(dll, "nvmlDeviceGetPowerUsage"));
            a.temperature = reinterpret_cast<decltype(a.temperature)>(GetProcAddress(dll, "nvmlDeviceGetTemperature"));
            a.utilization = reinterpret_cast<decltype(a.utilization)>(GetProcAddress(dll, "nvmlDeviceGetUtilizationRates"));
            a.throttle = reinterpret_cast<decltype(a.throttle)>(GetProcAddress(dll, "nvmlDeviceGetCurrentClocksThrottleReasons"));
            a.memory = reinterpret_cast<decltype(a.memory)>(GetProcAddress(dll, "nvmlDeviceGetMemoryInfo"));
            // The first card: the benchmark's machines have one NVIDIA card.
            if (!init || !byIndex || init() != 0 || byIndex(0, &a.device) != 0) a.device = nullptr;
            return a;
        }();
        if (!api.device) return false;
        Sample s;
        unsigned milliwatts = 0;
        Utilization u{};
        if (api.clock) { api.clock(api.device, 0 /* graphics */, &s.coreMHz); api.clock(api.device, 2 /* memory */, &s.memMHz); }
        if (api.power && api.power(api.device, &milliwatts) == 0) s.watts = milliwatts / 1000.0;
        if (api.temperature) api.temperature(api.device, 0 /* GPU */, &s.tempC);
        if (api.utilization && api.utilization(api.device, &u) == 0) s.loadPct = u.gpu;
        if (api.throttle) api.throttle(api.device, &s.throttle);
        Memory m{};
        if (api.memory && api.memory(api.device, &m) == 0) { s.cardUsed = m.used; s.cardTotal = m.total; }
        out = s;
        return true;
    }
}
