#pragma once
#include <atomic>
#include <cstdint>

namespace CustomLanding
{
    struct LandingState
    {
        std::atomic<bool>    enabled{ false };
        std::atomic<double>  lat{ 0.0 };
        std::atomic<double>  lon{ 0.0 };
        std::atomic<uint64_t> override_count{ 0 };
        std::atomic<uint64_t> call_count{ 0 };
    };

    LandingState& GetState();

    void SetTarget(double lat, double lon);
    void Enable();
    void Disable();
    void Toggle();

    void Install();
}
