#include "SoundShape.h"
#include "EffectParts.h"
#include "Treatment.h"

namespace deadbeat
{

using namespace parts;

const EffectParam& SoundShape::get (int param)
{
    using U = EffectParam::Unit;
    static const std::array<EffectParam, count> all { {
        { "fine",       "Fine",       -100, 100, 0, 0, U::plain },
        { "bend",       "Bend",       -48, 48, 0, 0, U::semitones },
        { "bendTime",   "Bend time",  5, 1000, 60, 100, U::ms },
        { "length",     "Length",     25, 400, 100, 100, U::percent },
        { "attack",     "Attack",     0, 2000, 0, 200, U::ms },
        { "hold",       "Hold",       0, 2000, 0, 200, U::ms },
        { "decay",      "Decay",      10, 4000, 4000, 400, U::ms },
        { "sustain",    "Sustain",    0, 100, 0, 50, U::percent },
        { "pan",        "Pan",        -100, 100, 0, 0, U::percent },
        { "filter",     "Filter",     0, 3, 0, 1.5f, U::choice, { "Off", "Low pass", "High pass", "Band pass" } },
        { "cutoff",     "Cutoff",     20, 20000, 1200, 800, U::hz },
        { "reso",       "Resonance",  0, 100, 15, 50, U::percent },
        { "filterEnv",  "Sweep",      -100, 100, 0, 0, U::percent },
        { "filterTime", "Sweep time", 5, 2000, 120, 200, U::ms },
        { "lfo",        "LFO",        0, 3, 0, 1.5f, U::choice, { "Off", "Volume", "Pitch", "Filter" } },
        { "lfoSpeed",   "Speed",      0.1f, 40, 6, 6, U::hz },
        { "lfoAmount",  "Amount",     0, 100, 30, 50, U::percent },
        { "boost",      "Boost",      0, 36, 0, 12, U::dB },
        { "tone",       "Tone",       -100, 100, 0, 0, U::percent },
        { "ring",       "Ring",       0, 100, 0, 50, U::percent },
        { "ringFreq",   "Ring freq",  20, 5000, 440, 400, U::hz },
        { "room",       "Reverb",     0, 100, 0, 40, U::percent },
        { "roomSize",   "Size",       0, 100, 35, 50, U::percent },
        { "delay",      "Stereo",     -30, 30, 0, 0, U::ms },
        { "normalize",  "Normalize",  0, 1, 0, 0.5f, U::choice, { "Off", "On" } } } };
    return all[(size_t) param];
}

SoundShape::SoundShape()
{
    for (int i = 0; i < count; ++i)
        values[(size_t) i] = get (i).initial;
}

bool SoundShape::changesTone() const
{
    const auto& v = *this;
    return v[attack] > 0.0f || v[decay] < get (decay).high || v[pan] != 0.0f || v[filter] > 0.5f || juce::roundToInt (v[lfo]) == toVolume || v[boost] > 0.0f
            || v[tone] != 0.0f || v[ring] > 0.0f || v[room] > 0.0f || v[delay] != 0.0f || isOn (normalize);
}

bool SoundShape::isPlain() const
{
    const auto& v = *this;
    return ! changesTone() && v[fine] == 0.0f && v[bend] == 0.0f && v[length] == 100.0f && juce::roundToInt (v[lfo]) != toPitch;
}

juce::String SoundShape::getKey() const
{
    juce::String key;
    for (int i = 0; i < count; ++i)
        if (values[(size_t) i] != get (i).initial)
            key << get (i).key << "=" << values[(size_t) i] << " ";
    return key;
}

juce::var SoundShape::toVar() const
{
    auto* o = new juce::DynamicObject();
    for (int i = 0; i < count; ++i)
        if (values[(size_t) i] != get (i).initial)
            o->setProperty (get (i).key, (double) values[(size_t) i]);
    return juce::var (o);
}

SoundShape SoundShape::fromVar (const juce::var& from)
{
    SoundShape shape;
    for (int i = 0; i < count; ++i)
    {
        const auto& p = get (i);
        if (const auto v = from[p.key]; v.isDouble() || v.isInt() || v.isInt64())
            if (const auto f = (float) (double) v; std::isfinite (f))
                shape.values[(size_t) i] = p.unit == EffectParam::Unit::choice ? std::round (juce::jlimit (p.low, p.high, f)) : juce::jlimit (p.low, p.high, f);
    }
    return shape;
}

//==============================================================================
namespace
{
    constexpr double longestShaped = 30.0;                 // seconds a drum can last once it's been slowed down

    std::shared_ptr<SampleData> makeSound (const SampleData& from, int channels, int length)
    {
        auto made = std::make_shared<SampleData>();
        made->path = from.path;
        made->name = from.name;
        made->rate = from.rate;
        made->speed = from.speed;
        made->audio.setSize (channels, juce::jmax (1, length));
        made->audio.clear();
        return made;
    }

    bool isStopped (const IsCancelled& isCancelled)    { return isCancelled != nullptr && isCancelled(); }

    // Falls quickly and then more slowly, from 1 to 0
    float fall (float along)    { const auto left = 1.0f - juce::jlimit (0.0f, 1.0f, along); return left * left; }

    // Leaves quiet sound alone, and rounds off anything that would go past full
    float clip (float x)
    {
        constexpr auto knee = 0.7f;
        const auto size = std::abs (x);
        return size <= knee ? x : std::copysign (knee + (1.0f - knee) * std::tanh ((size - knee) / (1.0f - knee)), x);
    }

    // A filter that can be moved at any speed without complaint (Andrew Simper's)
    struct Sweeper
    {
        void aim (float hz, float q, double rate)
        {
            const auto g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (15.0f, (float) (rate * 0.45), hz) / (float) rate);
            k = 1.0f / q;
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        float next (float in, int kind)
        {
            const auto v3 = in - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            return kind == SoundShape::lowPass ? v2 : kind == SoundShape::highPass ? in - k * v1 - v2 : k * v1;
        }

        float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f, s1 = 0.0f, s2 = 0.0f;
    };

    // One of the mixer's effects over a whole sound
    bool runEffect (juce::AudioBuffer<float>& audio, double rate, EffectType type, std::initializer_list<std::pair<int, float>> changes, const IsCancelled& isCancelled)
    {
        const EffectSettings settings (type, changes);
        const auto effect = Effect::create (type, rate);
        std::array<float, 512> spare;
        for (int at = 0; at < audio.getNumSamples(); at += (int) spare.size())
        {
            if (at % (1 << 17) == 0 && isStopped (isCancelled))
                return false;
            const auto count = juce::jmin ((int) spare.size(), audio.getNumSamples() - at);
            auto* left = audio.getWritePointer (0, at);
            auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer (1, at) : spare.data();
            if (audio.getNumChannels() == 1)
                std::copy_n (left, count, right);
            effect->process (left, right, count, settings.values, true, 120.0);
        }
        return true;
    }

    float lfoAt (const SoundShape& s, double seconds)    { return std::sin ((float) (2.0 * pi * std::fmod (seconds * s[SoundShape::lfoSpeed], 1.0))); }
}

SamplePtr reverse (const SampleData& from)
{
    auto made = makeSound (from, from.audio.getNumChannels(), from.audio.getNumSamples());
    made->audio.makeCopyOf (from.audio);
    made->audio.reverse (0, made->audio.getNumSamples());
    made->drawOutline();
    return made;
}

Resampler::Resampler (double fastest)
{
    const auto widen = juce::jmax (1.0, fastest);
    half = (int) std::ceil (12.0 * widen);
    taps = 2 * half;
    weights.resize ((size_t) ((places + 1) * taps));
    for (int p = 0; p <= places; ++p)
    {
        auto sum = 0.0;
        for (int t = 0; t < taps; ++t)
        {
            const auto x = t - half + 1 - (double) p / places;
            const auto w = std::cos (0.5 * pi * juce::jlimit (-1.0, 1.0, x / half));
            const auto z = pi * x * 0.94 / widen;
            const auto value = (std::abs (z) < 1.0e-9 ? 1.0 : std::sin (z) / z) * w * w;
            weights[(size_t) (p * taps + t)] = (float) value;
            sum += value;
        }
        for (int t = 0; t < taps; ++t)
            weights[(size_t) (p * taps + t)] /= (float) sum;
    }
}

float Resampler::read (const float* in, int length, double at) const
{
    const auto whole = (int) at;
    const auto place = (at - whole) * places;
    const auto row = juce::jmin (places - 1, (int) place);
    const auto blend = (float) (place - row);
    const auto* a = weights.data() + row * taps;
    const auto* b = a + taps;
    const auto first = whole - half + 1;
    auto sum = 0.0f;
    for (int t = juce::jmax (0, -first); t < juce::jmin (taps, length - first); ++t)
        sum += in[first + t] * (a[t] + blend * (b[t] - a[t]));
    return sum;
}

SamplePtr resample (const SampleData& from, double ratio, const IsCancelled& isCancelled)
{
    const auto length = from.audio.getNumSamples(), channels = from.audio.getNumChannels();
    auto made = makeSound (from, channels, juce::roundToInt (length / ratio));
    made->speed = from.speed * ratio;
    const Resampler reader (ratio);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < made->audio.getNumSamples(); ++i)
        {
            if (i % (1 << 16) == 0 && isStopped (isCancelled))
                return nullptr;
            made->audio.getWritePointer (c)[i] = reader.read (from.audio.getReadPointer (c), length, i * ratio);
        }
    made->drawOutline();
    return made;
}

// In place, and only as long as it is. The seconds are counted from its start.
static bool shape (juce::AudioBuffer<float>& audio, double rate, const SoundShape& s, const IsCancelled& isCancelled)
{
    using S = SoundShape;
    const auto length = audio.getNumSamples(), channels = audio.getNumChannels();
    if (s.isOn (S::normalize))
        if (const auto peak = audio.getMagnitude (0, length); peak > 1.0e-4f)
            audio.applyGain (0.99f / peak);

    const auto lfo = juce::roundToInt (s[S::lfo]), kind = juce::roundToInt (s[S::filter]);
    const auto sway = s[S::lfoAmount] * 0.01f;
    if (const auto amount = s[S::ring] * 0.01f; amount > 0.0f)
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < length; ++i)
                audio.getWritePointer (c)[i] *= 1.0f - amount + amount * std::sin ((float) (2.0 * pi * std::fmod (i * (double) s[S::ringFreq] / rate, 1.0)));

    if (isStopped (isCancelled))
        return false;
    if (const auto push = decibels (s[S::boost]); s[S::boost] > 0.0f)
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < length; ++i)
                audio.getWritePointer (c)[i] = clip (push * audio.getReadPointer (c)[i]);

    if (s[S::tone] != 0.0f && ! runEffect (audio, rate, EffectType::tilt, { { 0, s[S::tone] * 0.12f } }, isCancelled))
        return false;

    if (kind != S::filterOff)
    {
        constexpr int block = 16;
        const auto q = 0.6f * std::pow (20.0f, s[S::reso] * 0.01f);
        const auto reach = s[S::filterEnv] * 0.06f, over = (float) (s[S::filterTime] * 0.001 * rate);     // up to 6 octaves
        std::array<Sweeper, 2> filters;
        for (int at = 0; at < length; at += block)
        {
            if (at % (1 << 17) == 0 && isStopped (isCancelled))
                return false;
            const auto octaves = reach * fall ((float) at / over) + (lfo == S::toFilter ? 3.0f * sway * lfoAt (s, at / rate) : 0.0f);
            for (int c = 0; c < channels; ++c)
            {
                auto& f = filters[(size_t) c];
                f.aim (s[S::cutoff] * std::exp2 (octaves), q, rate);
                auto* data = audio.getWritePointer (c);
                for (int i = at; i < juce::jmin (at + block, length); ++i)
                    data[i] = f.next (data[i], kind);
            }
        }
    }

    const auto rise = (float) (s[S::attack] * 0.001 * rate), stay = (float) (s[S::hold] * 0.001 * rate), down = (float) (s[S::decay] * 0.001 * rate);
    const auto falls = s[S::decay] < S::get (S::decay).high, moves = lfo == S::toVolume;
    if (rise > 0.0f || falls || moves)
    {
        const auto rest = s[S::sustain] * 0.01f;
        for (int i = 0; i < length; ++i)
        {
            const auto t = (float) i;
            auto gain = t < rise ? t / rise : falls ? rest + (1.0f - rest) * fall ((t - rise - stay) / down) : 1.0f;
            if (moves)
                gain *= 1.0f - sway * (0.5f - 0.5f * lfoAt (s, i / rate));
            for (int c = 0; c < channels; ++c)
                audio.getWritePointer (c)[i] *= gain;
        }
    }

    // The far side comes a moment later, which is what makes it sound wide
    if (const auto late = juce::roundToInt (std::abs (s[S::delay]) * 0.001 * rate); late > 0 && channels > 1)
    {
        auto* data = audio.getWritePointer (s[S::delay] > 0.0f ? 0 : 1);
        for (int i = length; --i >= 0;)
            data[i] = i >= late ? data[i - late] : 0.0f;
    }

    if (const auto amount = s[S::room] * 0.01f; amount > 0.0f)
    {
        juce::AudioBuffer<float> wet;
        wet.makeCopyOf (audio);
        const auto size = s[S::roomSize];
        if (! runEffect (wet, rate, EffectType::reverb, { { 0, 0.25f * std::pow (16.0f, size * 0.01f) }, { 1, 10.0f + 0.8f * size }, { 2, 0.0f }, { 3, 120.0f }, { 4, 9000.0f }, { 6, 100.0f } }, isCancelled))
            return false;
        for (int c = 0; c < channels; ++c)
            audio.addFrom (c, 0, wet, c, 0, length, amount);
    }

    if (const auto pan = s[S::pan] * 0.01f; pan != 0.0f && channels > 1)
        audio.applyGain (pan > 0.0f ? 0 : 1, 0, length, 1.0f - std::abs (pan));
    return true;
}

static bool needsTwoSides (const SoundShape& s)    { return s[SoundShape::pan] != 0.0f || s[SoundShape::delay] != 0.0f || s[SoundShape::room] > 0.0f; }

static void copySides (juce::AudioBuffer<float>& to, const juce::AudioBuffer<float>& from, int start, int length)
{
    for (int c = 0; c < to.getNumChannels(); ++c)
        to.copyFrom (c, 0, from, juce::jmin (c, from.getNumChannels() - 1), start, length);
}

SamplePtr shapeTone (const SampleData& from, const SoundShape& s, const IsCancelled& isCancelled)
{
    auto made = makeSound (from, needsTwoSides (s) ? 2 : from.audio.getNumChannels(), from.audio.getNumSamples());
    copySides (made->audio, from.audio, 0, from.audio.getNumSamples());
    if (! shape (made->audio, made->rate, s, isCancelled))
        return nullptr;
    made->drawOutline();
    return made;
}

SamplePtr shapeHit (const SampleData& from, const HitShape& hit, const IsCancelled& isCancelled)
{
    using S = SoundShape;
    const auto& s = hit.shape;
    const auto whole = from.audio.getNumSamples();
    const auto first = juce::jlimit (0, whole - 1, juce::roundToInt (hit.start * whole)), last = juce::jlimit (first + 1, whole, juce::roundToInt (hit.end * whole));

    SamplePtr sound = [&]
    {
        auto part = makeSound (from, needsTwoSides (s) ? 2 : from.audio.getNumChannels(), last - first);
        copySides (part->audio, from.audio, first, last - first);
        if (hit.backwards)
            part->audio.reverse (0, last - first);
        return part;
    }();
    if (s[S::length] != 100.0f)
        sound = stretch (*sound, 100.0 / s[S::length], isCancelled, Material::voice);
    if (sound == nullptr || isStopped (isCancelled))
        return nullptr;

    // Where each sample comes from, as its pitch may be moving
    const auto rate = from.rate;
    const auto length = sound->audio.getNumSamples();
    const auto usual = hit.pitch + s[S::fine] * 0.01;
    const auto waves = juce::roundToInt (s[S::lfo]) == S::toPitch ? 0.12f * s[S::lfoAmount] : 0.0f;      // up to 12 semitones
    const auto over = (float) (s[S::bendTime] * 0.001 * rate);
    std::vector<double> places;
    if (usual != 0.0 || s[S::bend] != 0.0f || waves > 0.0f)
    {
        const auto most = (size_t) (longestShaped * rate);
        places.reserve (juce::jmin (most, (size_t) (length / std::exp2 (usual / 12.0) * 1.2) + 16));
        auto speed = std::exp2 (usual / 12.0);
        for (double at = 0.0; at < length && places.size() < most; at += speed)
        {
            if (places.size() % 16 == 0 && (s[S::bend] != 0.0f || waves > 0.0f))
                speed = std::exp2 ((usual + s[S::bend] * fall ((float) places.size() / over) + waves * lfoAt (s, (double) places.size() / rate)) / 12.0);
            places.push_back (at);
        }
    }

    // One for every quarter of an octave it reaches, so nothing too high comes through on the way up and nothing's dulled on the way down
    std::vector<std::unique_ptr<Resampler>> readers;
    std::vector<std::uint8_t> which (places.size(), 0);
    for (size_t i = 0; i < places.size(); ++i)
    {
        const auto speed = i + 1 < places.size() ? places[i + 1] - places[i] : i > 0 ? places[i] - places[i - 1] : 1.0;
        const auto kind = (size_t) juce::jlimit (0, 32, (int) std::ceil (4.0 * std::log2 (juce::jmax (1.0, speed)) - 0.02));
        which[i] = (std::uint8_t) kind;
        if (readers.size() <= kind)
            readers.resize (kind + 1);
        if (readers[kind] == nullptr)
            readers[kind] = std::make_unique<Resampler> (std::exp2 ((double) kind * 0.25));
    }

    const auto dry = places.empty() ? length : (int) places.size();
    const auto tail = s[S::room] > 0.0f ? (int) (rate * juce::jmin (4.0f, 0.3f * std::pow (16.0f, s[S::roomSize] * 0.01f))) : 0;
    const auto late = (int) std::ceil (std::abs (s[S::delay]) * 0.001 * rate);
    auto made = makeSound (from, sound->audio.getNumChannels(), dry + juce::jmax (tail, late));
    for (int c = 0; c < made->audio.getNumChannels(); ++c)
    {
        const auto* in = sound->audio.getReadPointer (c);
        auto* out = made->audio.getWritePointer (c);
        if (places.empty())
            std::copy_n (in, length, out);
        else
            for (size_t i = 0; i < places.size(); ++i)
            {
                if (i % (1 << 16) == 0 && isStopped (isCancelled))
                    return nullptr;
                out[i] = readers[which[i]]->read (in, length, places[i]);
            }

        // Its ends, so nothing clicks
        const auto fade = juce::jlimit (0, dry, juce::roundToInt (juce::jmax (hit.fadeMs, last < whole || hit.backwards ? 2.0 : 0.0) * 0.001 * rate));
        for (int i = 0; i < fade; ++i)
            out[dry - 1 - i] *= (float) i / (float) fade;
        if (first > 0 || hit.backwards)
            for (int i = 0, in2 = juce::jmin (dry, (int) (0.001 * rate)); i < in2; ++i)
                out[i] *= (float) i / (float) in2;
    }
    if (! shape (made->audio, rate, s, isCancelled))
        return nullptr;
    made->speed = 1.0;
    made->drawOutline();
    return made;
}

} // namespace deadbeat
