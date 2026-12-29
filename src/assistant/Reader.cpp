#include "Reader.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#ifdef _MSC_VER
 #pragma float_control (precise, off, push)       // sums may be done in any order, which is several times quicker
#endif

namespace deadbeat::assistant
{

std::vector<Word> split (const std::string& typed)
{
    std::vector<Word> words;
    const auto isDigit = [] (char c) { return c >= '0' && c <= '9'; };
    const auto kindOf = [&] (size_t i)
    {
        const auto c = typed[i];
        const auto next = i + 1 < typed.size() ? typed[i + 1] : ' ', last = i > 0 ? typed[i - 1] : ' ';
        if (isDigit (c) || (c == '.' && isDigit (last) && isDigit (next)))
            return 1;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (unsigned char) c >= 128 || c == '#' || c == '\'')
            return 2;
        return (c == '-' || c == '+') && isDigit (next) && ! isDigit (last) ? 1 : c == '%' || c == ',' || c == '?' || c == '&' || c == '+' || c == ';' ? 3 : 0;
    };
    for (size_t i = 0; i < typed.size();)
    {
        const auto kind = kindOf (i);
        auto end = i + 1;
        if (kind == 1 || kind == 2)
            while (end < typed.size() && kindOf (end) == kind && typed[end] != '-' && typed[end] != '+')
                ++end;
        if (kind != 0)
        {
            Word w { typed.substr (i, end - i), (int) i, (int) end };
            for (auto& c : w.text)
                if (c >= 'A' && c <= 'Z')
                    c = (char) (c + 32);
            words.push_back (std::move (w));
        }
        i = end;
    }
    return words;
}

void softmax (float* s, int count)
{
    const auto most = *std::max_element (s, s + count);
    float sum = 0.0f;
    for (int i = 0; i < count; ++i)
        sum += s[i] = std::exp (s[i] - most);
    for (int i = 0; i < count; ++i)
        s[i] /= sum;
}

//==============================================================================
Model::Model()
    : letters (buckets * wide), first (hidden * span * wide), firstBias (hidden), second (hidden * span * hidden), secondBias (hidden),
      tags (numTags * hidden), tagBias (numTags), starts (hidden), startBias (1), verbs (numVerbs * 2 * hidden), verbBias (numVerbs) {}

std::vector<std::vector<float>*> Model::all()
{
    return { &letters, &first, &firstBias, &second, &secondBias, &tags, &tagBias, &starts, &startBias, &verbs, &verbBias };
}

// The word, and every two to four letters in a row in it, so a typo still looks much like what was meant
std::vector<int> Model::getFeatures (const std::string& word)
{
    std::vector<int> all;
    const auto add = [&] (const char* text, size_t length, std::uint32_t salt)
    {
        auto h = 2166136261u ^ salt;
        for (size_t i = 0; i < length; ++i)
            h = (h ^ (unsigned char) text[i]) * 16777619u;
        h ^= h >> 15;
        all.push_back ((int) (h % (std::uint32_t) buckets));
    };
    const auto isNumber = ! word.empty() && ((word[0] >= '0' && word[0] <= '9') || (word.size() > 1 && (word[0] == '-' || word[0] == '+')));
    if (isNumber)
    {
        // What matters is about how large it is, not which one
        const auto size = std::abs (std::atof (word.c_str()));
        const auto range = size < 1 ? "0" : size <= 4 ? "few" : size <= 12 ? "ten" : size <= 32 ? "thirty" : size < 60 ? "fifty" : size <= 100 ? "hundred" : size <= 200 ? "tempo" : "large";
        add ("number", 6, 7);
        add (range, std::strlen (range), 11);
        add (word.c_str(), 1, 13);
        return all;
    }
    const auto edged = "<" + word + ">";
    add (edged.c_str(), edged.size(), 1);
    add (edged.c_str(), edged.size(), 2);                   // twice, so whole words don't get mixed up when two share a place
    for (size_t n = 2; n <= 4; ++n)
        for (size_t i = 0; i + n <= edged.size() && i < 16; ++i)
            add (edged.c_str() + i, n, 3);
    return all;
}

namespace
{
    // Each word with its neighbours, through one layer
    void join (const std::vector<float>& in, int size, int count, const std::vector<float>& weights, const std::vector<float>& bias, std::vector<float>& out)
    {
        constexpr int H = Model::hidden, R = Model::reach;
        out.assign ((size_t) (count * H), 0.0f);
        for (int t = 0; t < count; ++t)
            for (int h = 0; h < H; ++h)
            {
                auto sum = bias[(size_t) h];
                for (int k = -R; k <= R; ++k)
                {
                    if (t + k < 0 || t + k >= count)
                        continue;
                    const auto* w = weights.data() + (h * Model::span + k + R) * size;
                    const auto* x = in.data() + (t + k) * size;
                    for (int i = 0; i < size; ++i)
                        sum += w[i] * x[i];
                }
                out[(size_t) (t * H + h)] = std::max (0.0f, sum);
            }
    }
}

void Model::run (const std::vector<std::string>& words, Pass& p) const
{
    p.count = std::min ((int) words.size(), longest);
    p.features.resize ((size_t) p.count);
    p.in.assign ((size_t) (p.count * wide), 0.0f);
    for (int t = 0; t < p.count; ++t)
    {
        p.features[(size_t) t] = getFeatures (words[(size_t) t]);
        const auto& all = p.features[(size_t) t];
        const auto scale = 1.0f / std::sqrt ((float) all.size());
        for (const auto f : all)
            for (int i = 0; i < wide; ++i)
                p.in[(size_t) (t * wide + i)] += letters[(size_t) (f * wide + i)] * scale;
    }
    join (p.in, wide, p.count, first, firstBias, p.one);
    join (p.one, hidden, p.count, second, secondBias, p.two);
    for (size_t i = 0; i < p.two.size(); ++i)
        p.two[i] += p.one[i];

    // The strongest and the average of every word, for what the whole asks for
    p.pool.assign (2 * hidden, 0.0f);
    p.highest.assign (hidden, 0);
    for (int h = 0; h < hidden && p.count > 0; ++h)
    {
        auto most = p.two[(size_t) h];
        float sum = 0.0f;
        for (int t = 0; t < p.count; ++t)
        {
            const auto v = p.two[(size_t) (t * hidden + h)];
            sum += v;
            if (v > most)
            {
                most = v;
                p.highest[(size_t) h] = t;
            }
        }
        p.pool[(size_t) h] = most;
        p.pool[(size_t) (hidden + h)] = sum / (float) p.count;
    }

    const auto score = [] (const float* x, int size, const std::vector<float>& weights, const std::vector<float>& bias, float* out)
    {
        for (size_t i = 0; i < bias.size(); ++i)
        {
            out[i] = bias[i];
            for (int k = 0; k < size; ++k)
                out[i] += weights[i * (size_t) size + (size_t) k] * x[k];
        }
    };
    p.tagScores.resize ((size_t) (p.count * numTags));
    p.startScores.resize ((size_t) p.count);
    p.verbScores.resize (numVerbs);
    for (int t = 0; t < p.count; ++t)
    {
        score (p.two.data() + t * hidden, hidden, tags, tagBias, p.tagScores.data() + t * numTags);
        score (p.two.data() + t * hidden, hidden, starts, startBias, p.startScores.data() + t);
    }
    score (p.pool.data(), 2 * hidden, verbs, verbBias, p.verbScores.data());
}

//==============================================================================
std::string Model::save() const
{
    std::string out = "DBAI1";
    const int shape[] { buckets, wide, hidden, numTags, numVerbs };
    out.append (reinterpret_cast<const char*> (shape), sizeof (shape));
    for (const auto* part : const_cast<Model*> (this)->all())
    {
        float most = 1.0e-9f;
        for (const auto v : *part)
            most = std::max (most, std::abs (v));
        const auto scale = most / 127.0f;
        out.append (reinterpret_cast<const char*> (&scale), sizeof (scale));
        for (const auto v : *part)
            out += (char) (std::int8_t) std::lround (v / scale);
    }
    return out;
}

bool Model::load (const void* data, size_t size)
{
    const auto* at = static_cast<const char*> (data);
    const int shape[] { buckets, wide, hidden, numTags, numVerbs };
    size_t need = 5 + sizeof (shape);
    for (const auto* part : all())
        need += sizeof (float) + part->size();
    if (size != need || std::memcmp (at, "DBAI1", 5) != 0 || std::memcmp (at + 5, shape, sizeof (shape)) != 0)
        return false;
    at += 5 + sizeof (shape);
    for (auto* part : all())
    {
        float scale;
        std::memcpy (&scale, at, sizeof (scale));
        at += sizeof (scale);
        for (auto& v : *part)
            v = (float) (std::int8_t) *at++ * scale;
    }
    return true;
}

//==============================================================================
std::vector<Request> Reader::read (const std::string& typed) const
{
    std::vector<Request> requests;
    const auto words = split (typed);
    if (words.empty())
        return requests;

    // Once over all of it for where each request starts, then each by itself
    Model::Pass pass;
    std::vector<std::string> all;
    for (const auto& w : words)
        all.push_back (w.text);
    model.run (all, pass);
    std::vector<size_t> begins { 0 };
    for (size_t t = 1; t < (size_t) pass.count; ++t)
        if (pass.startScores[t] > 0.0f)
            begins.push_back (t);
    begins.push_back (words.size());

    for (size_t part = 0; part + 1 < begins.size(); ++part)
    {
        const auto a = begins[part], b = begins[part + 1];
        const std::vector<std::string> own (all.begin() + (std::ptrdiff_t) a, all.begin() + (std::ptrdiff_t) b);
        model.run (own, pass);
        softmax (pass.verbScores.data(), numVerbs);

        Request r;
        r.typed = typed.substr ((size_t) words[a].from, (size_t) (words[b - 1].to - words[a].from));
        const auto toVerb = [] (int i) { return (Verb) std::min (i, (int) Verb::help); };
        const auto best = (int) (std::max_element (pass.verbScores.begin(), pass.verbScores.end()) - pass.verbScores.begin());
        r.verb = toVerb (best);
        r.sure = pass.verbScores[(size_t) best];
        if (r.verb == Verb::help)
            r.topic = (Topic) (best - (int) Verb::help);
        pass.verbScores[(size_t) best] = 0.0f;
        r.other = toVerb ((int) (std::max_element (pass.verbScores.begin(), pass.verbScores.end()) - pass.verbScores.begin()));

        // Words next to each other that stand for the same thing go together. The first lot counts.
        auto last = Tag::none;
        std::array<bool, numTags> done {};
        for (int t = 0; t < pass.count; ++t)
        {
            const auto* scores = pass.tagScores.data() + t * numTags;
            const auto tag = (Tag) (std::max_element (scores, scores + numTags) - scores);
            if (last != Tag::none && tag != last)
                done[(size_t) last] = true;
            last = tag;
            if (tag == Tag::none || done[(size_t) tag])
                continue;
            auto& text = r.words[(size_t) tag];
            text += (text.empty() ? "" : " ") + own[(size_t) t];
        }
        requests.push_back (std::move (r));
    }
    return requests;
}

} // namespace deadbeat::assistant

#ifdef _MSC_VER
 #pragma float_control (pop)
#endif
