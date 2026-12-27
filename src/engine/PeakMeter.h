#pragma once

#include <atomic>

namespace deadbeat
{

// Loudest value since the UI last looked.
class PeakMeter
{
public:
    void push (float value)
    {
        auto old = peak.load();
        while (value > old && ! peak.compare_exchange_weak (old, value)) {}
    }

    float take()    { return peak.exchange (0.0f); }

private:
    std::atomic<float> peak { 0.0f };
};

} // namespace deadbeat
