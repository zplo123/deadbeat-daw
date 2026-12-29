#include "TonalBalance.h"
#include "DynamicEq.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace deadbeat
{

namespace
{
    using Anchors = std::vector<std::pair<double, double>>;

    TonalCurve join (const Anchors& anchors)
    {
        TonalCurve c;
        for (int i = 0; i < TonalCurve::size; ++i)
        {
            const auto hz = TonalCurve::getFrequency (i);
            auto next = anchors.begin();
            while (next != anchors.end() && next->first < hz)
                ++next;
            if (next == anchors.begin())       c.db[(size_t) i] = (float) next->second;
            else if (next == anchors.end())    c.db[(size_t) i] = (float) anchors.back().second;
            else
            {
                const auto& [a, low] = *(next - 1);
                const auto& [b, high] = *next;
                c.db[(size_t) i] = (float) (low + (high - low) * std::log (hz / a) / std::log (b / a));
            }
        }
        return c;
    }
}

// Made for Deadbeat, as starting points. A target from songs you like says more.
const std::vector<TonalTarget>& TonalTarget::usual()
{
    static const auto all = []
    {
        const auto reach = join ({ { 20, 7 }, { 40, 4.5 }, { 80, 3.5 }, { 200, 3 }, { 1000, 2.8 }, { 4000, 3 }, { 10000, 3.8 }, { 16000, 6 }, { 20000, 9 } });
        const auto make = [&] (const char* name, const Anchors& a, float crestLow, float crestHigh) { return TonalTarget { name, join (a), reach, crestLow, crestHigh }; };
        return std::vector<TonalTarget> {
            make ("Modern",         { { 20, -14 }, { 30, -5 }, { 45, 0 }, { 60, 1 }, { 100, 1 }, { 200, -2 }, { 400, -4 }, { 1000, -6 }, { 2000, -8 }, { 4000, -10 }, { 8000, -13 }, { 12000, -16 }, { 16000, -21 }, { 20000, -30 } }, 7, 13),
            make ("Bass music",     { { 20, -9 }, { 30, 0 }, { 45, 4 }, { 60, 4 }, { 100, 1 }, { 200, -4 }, { 400, -5 }, { 1000, -6 }, { 2000, -7 }, { 4000, -9 }, { 8000, -12 }, { 12000, -15 }, { 16000, -19 }, { 20000, -28 } }, 5, 11),
            make ("Hip hop",        { { 20, -9 }, { 30, 0 }, { 45, 4 }, { 60, 4 }, { 100, 1 }, { 200, -4 }, { 400, -6 }, { 1000, -8 }, { 2000, -9 }, { 4000, -11 }, { 8000, -13 }, { 12000, -17 }, { 16000, -22 }, { 20000, -31 } }, 5, 11),
            make ("House",          { { 20, -16 }, { 30, -6 }, { 45, 1 }, { 60, 3 }, { 100, 2 }, { 200, -3 }, { 400, -5 }, { 1000, -7 }, { 2000, -8 }, { 4000, -10 }, { 8000, -11 }, { 12000, -14 }, { 16000, -18 }, { 20000, -28 } }, 6, 12),
            make ("Pop",            { { 20, -18 }, { 30, -8 }, { 45, -1 }, { 60, 1 }, { 100, 1 }, { 200, -2 }, { 400, -3 }, { 1000, -5 }, { 2000, -7 }, { 4000, -9 }, { 8000, -11 }, { 12000, -14 }, { 16000, -19 }, { 20000, -29 } }, 7, 14),
            make ("Rock",           { { 20, -24 }, { 30, -13 }, { 45, -4 }, { 60, 0 }, { 100, 1 }, { 200, -1 }, { 400, -2 }, { 1000, -4 }, { 2000, -5 }, { 4000, -8 }, { 8000, -12 }, { 12000, -16 }, { 16000, -22 }, { 20000, -32 } }, 8, 15),
            make ("Acoustic",       { { 20, -28 }, { 30, -17 }, { 45, -8 }, { 60, -3 }, { 100, 0 }, { 200, 0 }, { 400, -1 }, { 1000, -4 }, { 2000, -7 }, { 4000, -11 }, { 8000, -16 }, { 12000, -20 }, { 16000, -26 }, { 20000, -36 } }, 9, 17) };
    }();
    return all;
}

juce::File TonalTarget::getFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Deadbeat").getChildFile ("Tonal targets");
}

std::vector<TonalTarget> TonalTarget::all()
{
    auto list = usual();
    auto files = getFolder().findChildFiles (juce::File::findFiles, false, "*.tonal");
    files.sort();
    for (const auto& f : files)
        if (auto t = load (f))
            list.push_back (std::move (*t));
    return list;
}

TonalTarget TonalTarget::find (const juce::String& name)
{
    for (const auto& t : usual())
        if (t.name == name)
            return t;
    if (name.isNotEmpty())
        if (auto t = load (getFolder().getChildFile (juce::File::createLegalFileName (name) + ".tonal")))
            return *t;
    return usual().front();
}

bool TonalTarget::save (const juce::File& folder) const
{
    auto* o = new juce::DynamicObject();
    const juce::var root (o);
    o->setProperty ("name", name);
    const auto list = [] (const TonalCurve& c)
    {
        juce::Array<juce::var> a;
        for (const auto v : c.db)
            a.add (juce::var ((double) v));
        return a;
    };
    o->setProperty ("middle", list (middle));
    o->setProperty ("reach", list (reach));
    o->setProperty ("crestLow", crestLow);
    o->setProperty ("crestHigh", crestHigh);
    return folder.createDirectory().wasOk() && folder.getChildFile (juce::File::createLegalFileName (name) + ".tonal").replaceWithText (juce::JSON::toString (root));
}

std::optional<TonalTarget> TonalTarget::load (const juce::File& file)
{
    if (file.getSize() > 100000)
        return {};
    const auto root = juce::JSON::parse (file.loadFileAsString());
    TonalTarget t;
    t.name = file.getFileNameWithoutExtension();
    for (auto [key, curve] : { std::pair ("middle", &t.middle), { "reach", &t.reach } })
    {
        const auto* list = root[key].getArray();
        if (list == nullptr || list->size() != TonalCurve::size)
            return {};
        for (int i = 0; i < TonalCurve::size; ++i)
        {
            const auto v = (double) (*list)[i];
            curve->db[(size_t) i] = std::isfinite (v) ? (float) juce::jlimit (-100.0, 100.0, v) : 0.0f;
        }
    }
    t.crestLow = juce::jlimit (0.0f, 30.0f, (float) (double) root["crestLow"]);
    t.crestHigh = juce::jlimit (t.crestLow + 1.0f, 40.0f, (float) (double) root["crestHigh"]);
    return t;
}

std::optional<TonalTarget> TonalTarget::fromSongs (const juce::String& name, const juce::Array<juce::File>& files, const std::function<bool()>& isCancelled)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    TonalTarget result;
    result.name = name;
    std::vector<TonalCurve> curves;
    std::array<double, TonalCurve::size> moves {};
    auto crests = 0.0f;

    for (const auto& file : files)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate < 8000.0 || reader->lengthInSamples < 16384)
            continue;
        TonalMeter meter;
        meter.prepare (reader->sampleRate);
        juce::AudioBuffer<float> buffer (2, 16384);
        // All of it counts the same, however long it is. Past ten minutes it won't change much.
        for (std::int64_t at = 0; at < juce::jmin (reader->lengthInSamples, (std::int64_t) (600.0 * reader->sampleRate)); at += buffer.getNumSamples())
        {
            if (isCancelled != nullptr && isCancelled())
                return {};
            buffer.clear();
            reader->read (&buffer, 0, buffer.getNumSamples(), at, true, true);
            if (reader->numChannels > 1)
            {
                buffer.applyGain (0.5f);
                buffer.addFrom (0, 0, buffer, 1, 0, buffer.getNumSamples());
            }
            meter.add (buffer.getReadPointer (0), buffer.getNumSamples(), 1.0e9);
        }
        if (! meter.hasHeard())
            continue;
        auto curve = meter.getCurve();
        const auto level = std::accumulate (curve.db.begin() + 6, curve.db.begin() + 56, 0.0f) / 50.0f;
        for (auto& v : curve.db)
            v -= level + 6.0f;
        curves.push_back (curve);
        crests += meter.getCrest();
        for (size_t i = 0; i < moves.size(); ++i)
            moves[i] += meter.getSpread ((int) i);
    }
    if (curves.empty())
        return {};

    const auto n = (float) curves.size();
    for (size_t i = 0; i < TonalCurve::size; ++i)
    {
        auto sum = 0.0f, squares = 0.0f;
        for (const auto& c : curves)
            sum += c.db[i];
        const auto mean = sum / n;
        for (const auto& c : curves)
            squares += (c.db[i] - mean) * (c.db[i] - mean);
        result.middle.db[i] = mean;
        result.reach.db[i] = juce::jlimit (2.5f, 9.0f, juce::jmax (0.45f * (float) moves[i] / n, std::sqrt (squares / n) * 1.3f));
    }
    result.crestLow = juce::jmax (1.0f, crests / n - 2.5f);
    result.crestHigh = crests / n + 2.5f;
    return result;
}

//==============================================================================
void TonalMeter::prepare (double sampleRate)
{
    rate = sampleRate;
    history.assign ((size_t) size, 0.0f);
    work.assign ((size_t) size * 2, 0.0f);
    lows.set (false, 4, parts::bend (edges[1], rate));
    reset();
}

void TonalMeter::reset()
{
    std::fill (history.begin(), history.end(), 0.0f);
    power = mean = square = {};
    seen = {};
    heard = 0.0;
    filled = 0;
    quiet = true;
    lows.states = {};
    lowPower = 0.0;
    lowPeak = crest = 0.0f;
    lowCount = 0;
}

void TonalMeter::add (const float* mono, int count, double averageSeconds)
{
    for (int i = 0; i < count; ++i)
    {
        history[(size_t) (hop + filled)] = mono[i];
        const auto low = (float) lows.next (0, mono[i]);
        lowPower += low * low;
        lowPeak = juce::jmax (lowPeak, std::abs (low));
        ++lowCount;
        if (++filled == hop)
        {
            frame (averageSeconds);
            std::copy (history.begin() + hop, history.end(), history.begin());
            filled = 0;
        }
    }
}

void TonalMeter::frame (double averageSeconds)
{
    double sum = 0.0;
    for (int i = 0; i < size; ++i)
    {
        sum += history[(size_t) i] * history[(size_t) i];
        work[(size_t) i] = history[(size_t) i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));
    }
    quiet = sum / size < 1.0e-6;                             // -60 dB, so gaps in a song don't count
    if (quiet)
        return;

    std::fill (work.begin() + size, work.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (work.data(), true);
    const auto seconds = hop / rate;
    heard += seconds;
    const auto keep = juce::jmin (std::exp (-seconds / averageSeconds), 1.0 - seconds / heard);     // at first, everything so far counts the same

    const auto edge = std::pow (2.0, 1.0 / 12.0);
    for (int p = 0; p < TonalCurve::size; ++p)
    {
        // Parts of bins count too, as the lowest are narrower than one
        const auto hz = TonalCurve::getFrequency (p), from = hz / edge * size / rate, to = juce::jmin (size * 0.5, hz * edge * size / rate);
        double now = 0.0;
        for (auto bin = (int) std::floor (from + 0.5); bin <= (int) std::floor (to + 0.5) && bin <= size / 2; ++bin)
        {
            const auto part = juce::jmin (to, bin + 0.5) - juce::jmax (from, bin - 0.5);
            if (part > 0.0)
                now += part * work[(size_t) bin] * work[(size_t) bin];
        }
        const auto i = (size_t) p;
        const auto db = 10.0 * std::log10 (now + 1.0e-9);
        power[i] = now + keep * (power[i] - now);
        mean[i] = db + keep * (mean[i] - db);
        square[i] = db * db + keep * (square[i] - db * db);
    }

    if (lowCount >= (int) (rate * 0.8))
    {
        // Peaks against how loud they are on the whole
        const auto level = std::sqrt (lowPower / lowCount);
        if (level > 0.001)
        {
            const auto now = 20.0f * std::log10 (lowPeak / (float) level);
            const auto keepCrest = crest == 0.0f ? 0.0f : (float) std::exp (-lowCount / rate / juce::jmin (averageSeconds, 60.0));
            crest = now + keepCrest * (crest - now);
        }
        lowPower = 0.0;
        lowPeak = 0.0f;
        lowCount = 0;
    }
}

TonalCurve TonalMeter::getCurve() const
{
    // Smoothed a little, as a single note shouldn't look like a hole in the mix beside it
    TonalCurve c;
    for (int i = 0; i < TonalCurve::size; ++i)
    {
        double sum = 0.0, weights = 0.0;
        for (int d = -2; d <= 2; ++d)
            if (i + d >= 0 && i + d < TonalCurve::size)
            {
                const auto w = 3.0 - std::abs (d);
                sum += w * power[(size_t) (i + d)];
                weights += w;
            }
        c.db[(size_t) i] = (float) (10.0 * std::log10 (sum / weights + 1.0e-9));
    }
    return c;
}

float TonalMeter::getSpread (int point) const
{
    const auto i = (size_t) point;
    return (float) std::sqrt (juce::jmax (0.0, square[i] - mean[i] * mean[i]));
}

TonalCurve TonalMeter::line (TonalCurve c, const TonalTarget& target)
{
    // The middle of all the differences, so one part that's far off doesn't drag the rest with it
    std::vector<float> off;
    for (size_t i = 6; i < 56; ++i)
        off.push_back (target.middle.db[i] - c.db[i]);
    std::nth_element (off.begin(), off.begin() + 25, off.end());
    for (auto& v : c.db)
        v += off[25];
    return c;
}

float TonalMeter::getBand (const TonalCurve& c, int band)
{
    double sum = 0.0;
    for (int i = 0; i < TonalCurve::size; ++i)
        if (const auto hz = TonalCurve::getFrequency (i); hz >= edges[(size_t) band] * 0.999 && (hz < edges[(size_t) band + 1] || band == numBands - 1))
            sum += std::pow (10.0, c.db[(size_t) i] * 0.1);
    return (float) (10.0 * std::log10 (sum));
}

//==============================================================================
namespace
{
    // Leaves the sound alone, unless one part of it is being listened to
    class Tonal final : public Effect
    {
    public:
        Tonal() : Effect (EffectType::tonal) {}
        const SoundScope* getSound() const override    { return isLive ? nullptr : &scope; }

    private:
        void allocate() override                       { scope.rate = rate; }
        void clear() override
        {
            for (auto* cut : { &low, &high })
            {
                cut->states = {};
                cut->single = {};
            }
            scope.clear();
        }

        void update() override
        {
            const auto wanted = juce::roundToInt (values[tonal::listen]) - 1;
            if (wanted >= 0)
            {
                const auto b = (size_t) wanted;
                low.set (true, wanted == 0 ? 0 : 4, parts::bend (TonalMeter::edges[b], rate));
                high.set (false, wanted == TonalMeter::numBands - 1 ? 0 : 4, parts::bend (TonalMeter::edges[b + 1], rate));
            }
            band = wanted;
        }

        void run (float* left, float* right, int count) override
        {
            if (isLive)
                return;
            float mono[sliceSize];
            for (int i = 0; i < count; ++i)
                mono[i] = 0.5f * (left[i] + right[i]);
            scope.write (mono, mono, count);

            const auto step = (float) (1.0 / (0.01 * rate));
            const auto wanted = band >= 0 ? 1.0f : 0.0f;
            if (wanted == 0.0f && amount == 0.0f)
                return;
            for (int i = 0; i < count; ++i)
            {
                amount += juce::jlimit (-step, step, wanted - amount);
                left[i] += amount * ((float) high.next (0, low.next (0, left[i])) - left[i]);
                right[i] += amount * ((float) high.next (1, low.next (1, right[i])) - right[i]);
            }
        }

        parts::Cut low, high;
        int band = -1;
        float amount = 0.0f;
        SoundScope scope;
    };
}

std::shared_ptr<Effect> parts::makeTonal()    { return std::make_shared<Tonal>(); }

} // namespace deadbeat
