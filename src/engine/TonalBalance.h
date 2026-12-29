#pragma once

#include "Filters.h"

namespace deadbeat
{

// How loud each sixth of an octave is, from 20 Hz up, in dB. Only the shape matters, not how loud all of it is.
struct TonalCurve
{
    static constexpr int size = 61;
    static double getFrequency (int i)                     { return 20.0 * std::pow (2.0, i / 6.0); }
    std::array<float, size> db {};
    bool operator== (const TonalCurve&) const = default;
};

// What a mix is held up against: a middle, and how far either side of it is still fine
struct TonalTarget
{
    juce::String name;
    TonalCurve middle, reach;
    float crestLow = 7.0f, crestHigh = 14.0f;              // how punchy the lows are

    static const std::vector<TonalTarget>& usual();
    static juce::File getFolder();                         // where the user's own are kept
    static std::vector<TonalTarget> all();                 // both, the user's own last
    static TonalTarget find (const juce::String& name);    // the first one if it isn't there

    // From songs, which can take a while. Nothing if none of them could be read. Stops early if told to.
    static std::optional<TonalTarget> fromSongs (const juce::String& name, const juce::Array<juce::File>&, const std::function<bool()>& isCancelled = {});
    bool save (const juce::File& folder) const;
    static std::optional<TonalTarget> load (const juce::File&);
};

// Listens to a mix, for the screen. Not for the audio thread.
class TonalMeter
{
public:
    static constexpr int numBands = 4;
    static constexpr std::array<const char*, numBands> bandNames { "Low", "Low mid", "High mid", "High" };
    static constexpr std::array<double, numBands + 1> edges { 20, 250, 2000, 8000, 20000 };

    void prepare (double sampleRate);
    void reset();
    void add (const float* mono, int count, double averageSeconds);
    bool hasHeard() const                                  { return heard > 0.0; }
    bool isQuiet() const                                   { return quiet; }

    TonalCurve getCurve() const;                           // averaged
    float getCrest() const                                 { return crest; }
    float getSpread (int point) const;                     // how much it moves about over time, in dB

    // The curve moved up or down to where it lies closest to the target
    static TonalCurve line (TonalCurve, const TonalTarget&);
    static float getBand (const TonalCurve&, int band);    // all of a band together

private:
    static constexpr int order = 13, size = 1 << order, hop = size / 2;
    void frame (double averageSeconds);

    double rate = 48000.0, heard = 0.0;
    juce::dsp::FFT fft { order };
    std::vector<float> history, work;
    std::array<double, TonalCurve::size> power {}, mean {}, square {};
    std::array<double, 2> seen {};
    int filled = 0;
    bool quiet = true;
    parts::Cut lows;
    double lowPower = 0.0;
    float lowPeak = 0.0f, crest = 0.0f;
    int lowCount = 0;
};

namespace tonal    // parameter numbers
{
    enum { view, average, listen };
    inline constexpr std::array<double, 3> averages { 3.0, 10.0, 30.0 };
}

} // namespace deadbeat
