#include "Writer.h"

namespace deadbeat
{

namespace
{
    constexpr std::array<int, 7> minorSteps { 0, 2, 3, 5, 7, 8, 10 }, majorSteps { 0, 2, 4, 5, 7, 9, 11 };

    using Progressions = std::vector<std::array<int, 4>>;

    // By feel: dark, sad, hopeful. 0 is the home chord, so 0 5 2 6 is what musicians call 1-6-3-7.
    const std::array<Progressions, 3> inMinor { {
        { { 0, 0, 5, 4 }, { 0, 5, 3, 4 }, { 0, 3, 0, 5 }, { 0, 6, 5, 4 }, { 0, 0, 3, 5 }, { 0, 5, 0, 4 } },
        { { 0, 5, 2, 6 }, { 0, 3, 5, 4 }, { 5, 6, 0, 0 }, { 0, 4, 5, 3 }, { 5, 3, 0, 4 }, { 0, 2, 5, 3 } },
        { { 5, 2, 6, 0 }, { 2, 6, 0, 5 }, { 0, 2, 6, 3 }, { 5, 6, 2, 0 }, { 2, 5, 0, 6 }, { 3, 5, 2, 6 } } } };
    const std::array<Progressions, 3> inMajor { {
        { { 5, 3, 1, 4 }, { 5, 1, 3, 4 }, { 5, 3, 5, 4 }, { 5, 2, 3, 3 }, { 1, 5, 3, 4 } },
        { { 5, 3, 0, 4 }, { 3, 4, 5, 5 }, { 0, 2, 5, 3 }, { 5, 4, 3, 3 }, { 0, 5, 1, 4 } },
        { { 0, 4, 5, 3 }, { 0, 3, 4, 3 }, { 3, 0, 4, 5 }, { 0, 5, 3, 4 }, { 0, 3, 5, 4 } } } };

    struct Hit { int start, length; };
    using Rhythm = std::vector<Hit>;

    // Over one bar
    const std::vector<Rhythm> chordRhythms {
        { { 0, 16 } }, { { 0, 16 } }, { { 0, 16 } },                       // mostly held
        { { 0, 6 }, { 6, 6 }, { 12, 4 } }, { { 0, 10 }, { 10, 6 } }, { { 0, 3 }, { 6, 3 }, { 12, 3 } },
        { { 0, 4 }, { 6, 4 }, { 10, 6 } }, { { 0, 2 }, { 4, 2 }, { 8, 2 }, { 12, 2 } } };

    enum Tone { root, fifth, octave, passing };                             // passing leads into the next chord
    struct BassHit { int start, length; Tone tone; };
    using BassLine = std::vector<BassHit>;
    const std::array<std::vector<BassLine>, 3> bassLines { {
        { { { 0, 16, root } }, { { 0, 10, root }, { 10, 6, root } }, { { 0, 14, root }, { 14, 2, passing } }, { { 0, 8, root }, { 8, 8, fifth } }, { { 0, 6, root }, { 6, 10, root } } },
        { { { 0, 3, root }, { 3, 3, root }, { 6, 4, octave }, { 10, 4, root }, { 14, 2, passing } }, { { 0, 6, root }, { 6, 2, root }, { 8, 4, fifth }, { 12, 4, root } },
          { { 0, 4, root }, { 6, 2, root }, { 8, 4, root }, { 12, 2, octave }, { 14, 2, passing } }, { { 0, 3, root }, { 6, 3, root }, { 10, 4, fifth }, { 14, 2, root } },
          { { 0, 4, root }, { 4, 4, fifth }, { 8, 4, octave }, { 12, 4, passing } } },
        { { { 0, 2, root }, { 2, 2, root }, { 4, 2, root }, { 6, 2, root }, { 8, 2, root }, { 10, 2, root }, { 12, 2, root }, { 14, 2, passing } },
          { { 0, 2, root }, { 2, 2, octave }, { 4, 2, root }, { 6, 2, octave }, { 8, 2, root }, { 10, 2, octave }, { 12, 2, fifth }, { 14, 2, passing } },
          { { 0, 2, root }, { 3, 2, root }, { 6, 1, octave }, { 7, 1, root }, { 8, 2, root }, { 11, 1, fifth }, { 12, 2, octave }, { 14, 2, passing } },
          { { 0, 3, root }, { 3, 1, root }, { 4, 2, fifth }, { 6, 2, root }, { 8, 3, root }, { 11, 1, root }, { 12, 2, octave }, { 14, 2, fifth } } } } };

    // Where a melody's notes start in a bar
    const std::array<std::vector<std::vector<int>>, 3> melodyRhythms { {
        { { 0, 6 }, { 0, 8, 12 }, { 0, 10 }, { 2, 8 }, { 0, 6, 12 }, { 0, 4, 8 } },
        { { 0, 3, 6, 10, 12 }, { 0, 4, 6, 8, 14 }, { 0, 2, 6, 8, 12 }, { 2, 4, 8, 10, 14 }, { 0, 3, 8, 11 }, { 0, 2, 4, 8, 10 } },
        { { 0, 2, 4, 6, 8, 10, 12, 14 }, { 0, 2, 3, 6, 8, 10, 11, 14 }, { 0, 1, 2, 4, 6, 8, 9, 10, 12 }, { 0, 3, 4, 6, 7, 10, 12, 14 }, { 0, 2, 4, 5, 6, 8, 12, 14 } } } };

    template <typename Choice>
    size_t choose (Choice c, juce::Random& random)    { return (size_t) (c == Choice::any ? random.nextInt (3) : (int) c - 1); }
}

int Writer::pitchAt (int index) const
{
    const auto degree = degreeOf (index);
    return root + (index - degree) / 7 * 12 + (minor ? minorSteps : majorSteps)[(size_t) degree];
}

int Writer::indexFrom (int lowest) const
{
    auto index = 0;
    while (pitchAt (index) < lowest)
        ++index;
    return index;
}

bool Writer::isInChord (int pitch, int degree) const
{
    for (const auto above : { 0, 2, 4 })
        if ((pitch - pitchAt (degree + above)) % 12 == 0)
            return true;
    return false;
}

const Writer::Chord& Writer::at (const Chords& chords, int step)
{
    const auto found = std::find_if (chords.begin(), chords.end(), [=] (const Chord& c) { return step >= c.start && step < c.start + c.length; });
    return found != chords.end() ? *found : chords.back();
}

// A chord a bar, or two in a short clip so there's still something to it
Writer::Chords Writer::makeProgression (int steps, Feel feel)
{
    auto degrees = pick ((minor ? inMinor : inMajor)[choose (feel, random)]);

    // Now and then, a chord that shares two notes with the one it replaces
    if (random.nextInt (3) == 0)
    {
        const auto which = (size_t) (1 + random.nextInt (2));
        const auto swapped = degreeOf (degrees[which] + (random.nextBool() ? 2 : -2));
        if (swapped != getOdd() && swapped != degrees[which - 1] && swapped != degrees[which + 1])
            degrees[which] = swapped;
    }

    const auto each = steps <= 2 * stepsPerBar ? stepsPerBar / 2 : (int) stepsPerBar;
    Chords made;
    for (int start = 0; start < steps; start += each)
        made.push_back ({ start, juce::jmin (each, steps - start), degrees[(size_t) (start / each) % degrees.size()] });

    // The second time round can end by leaning back towards the start
    if (made.size() >= 8 && random.nextBool())
        if (const auto lean = random.nextBool() ? 4 : minor ? 6 : 3; made[made.size() - 2].degree != lean)
            made.back().degree = lean;
    return made;
}

Writer::Chords Writer::findChords (const Notes& playing, int steps) const
{
    // How well a chord fits what plays in a stretch: its own notes count for it and any others against it
    const auto rate = [&] (int start, int length, int degree)
    {
        auto score = degree == getOdd() ? -2.0 : 0.0;
        const Note* lowest = nullptr;
        for (const auto& n : playing)
        {
            const auto overlap = juce::jmin (n.start + n.length, start + length) - juce::jmax (n.start, start);
            if (overlap <= 0)
                continue;
            const auto is = [&] (int above) { return (n.pitch - pitchAt (degree + above)) % 12 == 0; };
            score += overlap * (is (0) ? 1.3 : is (2) || is (4) ? 1.0 : is (6) ? 0.8 : -1.0);
            if (lowest == nullptr || n.pitch < lowest->pitch)
                lowest = &n;
        }
        if (lowest != nullptr && (lowest->pitch - pitchAt (degree)) % 12 == 0)
            score += 0.6 * lowest->length;
        return score;
    };
    const auto best = [&] (int start, int length)
    {
        std::pair<double, int> found { -1.0e9, 0 };
        for (int degree = 0; degree < 7; ++degree)
            if (const auto score = rate (start, length, degree); score > found.first)
                found = { score, degree };
        return found;
    };
    const auto isSilent = [&] (int start, int length) { return std::none_of (playing.begin(), playing.end(), [=] (const Note& n) { return n.start < start + length && n.start + n.length > start; }); };

    Chords found;
    auto waiting = 0;                                                       // silence at the start belongs to the first chord
    const auto add = [&] (int start, int length, int degree)
    {
        if (! found.empty() && (degree < 0 || found.back().degree == degree))
            found.back().length += length;
        else if (degree < 0)
            waiting += length;
        else
        {
            found.push_back ({ start - waiting, length + waiting, degree });
            waiting = 0;
        }
    };
    for (int bar = 0; bar < steps; bar += stepsPerBar)
    {
        const auto length = juce::jmin ((int) stepsPerBar, steps - bar), half = length / 2;
        if (isSilent (bar, length))
        {
            add (bar, length, -1);
            continue;
        }
        // Two chords in a bar only if they fit clearly better than one
        const auto whole = best (bar, length);
        if (half > 0 && ! isSilent (bar, half) && ! isSilent (bar + half, length - half))
            if (const auto first = best (bar, half), second = best (bar + half, length - half); first.second != second.second && first.first + second.first > whole.first * 1.25 + 1.0)
            {
                add (bar, half, first.second);
                add (bar + half, length - half, second.second);
                continue;
            }
        add (bar, length, whole.second);
    }
    return found;
}

// Each chord is turned over so its notes move as little as they can from the one before
Writer::Notes Writer::writeChords (const Chords& chords, int steps)
{
    const auto& rhythm = pick (chordRhythms);
    const auto isFull = random.nextInt (3) == 0;                            // four notes to a chord, for a jazzier sound
    std::vector<int> before;
    Notes made;
    for (const auto& chord : chords)
    {
        std::vector<int> closest;
        auto least = 1.0e9;
        const auto middle = 61.0 + random.nextInt (5);
        for (int lowest = indexFrom (52); pitchAt (lowest) <= 66; ++lowest)
        {
            std::vector<int> notes;
            for (int index = lowest; index < lowest + 7; ++index)
                if (const auto above = degreeOf (index - chord.degree); above == 0 || above == 2 || above == 4 || (isFull && above == 6))
                    notes.push_back (pitchAt (index));
            if (notes.front() != pitchAt (lowest))
                continue;                                                   // the same notes as from the next one up
            auto distance = 0.0;
            for (size_t i = 0; i < notes.size(); ++i)
                distance += std::abs (notes[i] - (before.empty() ? middle : (double) before[i]));
            distance += 0.15 * std::abs (notes[1] - 62);                    // and it doesn't wander off over a long song
            if (distance < least)
            {
                least = distance;
                closest = std::move (notes);
            }
        }

        auto any = false;
        const auto add = [&] (int start, int length)
        {
            any = true;
            for (const auto pitch : closest)
                made.push_back ({ pitch, start, length, start % stepsPerBar == 0 ? 78 : 70 });
        };
        const auto end = juce::jmin (steps, chord.start + chord.length);
        for (int bar = chord.start / stepsPerBar * stepsPerBar; bar < end; bar += stepsPerBar)
            for (const auto& hit : rhythm)
                if (const auto start = bar + hit.start; start >= chord.start && start < end)
                    add (start, juce::jmin (hit.length, end - start));
        if (! any || std::none_of (made.begin(), made.end(), [&] (const Note& n) { return n.start == chord.start; }))
        {
            auto next = end;                                                // a chord is always heard where it changes
            for (const auto& n : made)
                if (n.start > chord.start)
                    next = juce::jmin (next, n.start);
            add (chord.start, juce::jmax (1, next - chord.start));
        }
        before = closest;
    }
    return made;
}

Writer::Notes Writer::writeBass (const Chords& chords, int steps, Pace pace)
{
    const auto& lines = bassLines[choose (pace, random)];
    const auto& main = pick (lines);
    const auto& other = pick (lines);                                       // for the last bar of every four
    const auto low = indexFrom (29);
    const auto getRoot = [&] (int degree) { return low + degreeOf (degree - low); };

    Notes made;
    const auto add = [&] (int start, int length, int index) { made.push_back ({ pitchAt (index), start, length, start % stepsPerBar == 0 ? 90 : start % 4 == 0 ? 82 : 74 }); };
    for (int bar = 0; bar < steps; bar += stepsPerBar)
        for (const auto& hit : (bar / stepsPerBar) % 4 == 3 ? other : main)
        {
            const auto start = bar + hit.start;
            if (start >= steps)
                continue;
            const auto& chord = at (chords, start);
            const auto chordEnd = juce::jmin (steps, chord.start + chord.length);
            const auto here = getRoot (chord.degree), next = getRoot (at (chords, chordEnd < steps ? chordEnd : 0).degree);
            auto index = here;
            if (start == chord.start)
                index = here;                                               // a new chord always starts on its root
            else if (hit.tone == fifth)
                index = here + 4;
            else if (hit.tone == octave)
                index = here + 7;
            else if (hit.tone == passing && start + hit.length >= chordEnd && next != here)
                index = next + (next > here ? -1 : 1);                      // one note of the key away from where it's going
            add (start, juce::jmin (hit.length, chordEnd - start), index);
        }

    // Whatever the rhythm, the root is there when the chord changes
    for (const auto& chord : chords)
        if (chord.start < steps && std::none_of (made.begin(), made.end(), [&] (const Note& n) { return n.start == chord.start; }))
        {
            auto next = juce::jmin (steps, chord.start + chord.length);
            for (const auto& n : made)
                if (n.start > chord.start)
                    next = juce::jmin (next, n.start);
            add (chord.start, next - chord.start, getRoot (chord.degree));
        }
    std::sort (made.begin(), made.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    return made;
}

// A short idea that comes back: A B A C, where C comes to rest
Writer::Notes Writer::writeMelody (const Chords& chords, int steps, Pace pace)
{
    const auto lowest = indexFrom (67), highest = lowest + 10;
    const auto speed = choose (pace, random);

    struct Idea { std::vector<int> starts, moves; int from = 0; };
    const auto invent = [&]
    {
        Idea idea { pick (melodyRhythms[speed]), {}, lowest + 2 + random.nextInt (6) };
        constexpr std::array<int, 10> small { 1, -1, 1, -1, 1, -1, 0, 2, -2, -1 };
        constexpr std::array<int, 6> big { 3, -3, 4, -4, 2, 5 };
        auto leapt = 0;
        for (size_t i = 0; i < idea.starts.size(); ++i)
        {
            // After a jump, it steps back the other way
            const auto move = leapt != 0 ? (leapt > 0 ? -1 : 1) : random.nextInt (6) == 0 ? pick (big) : pick (small);
            leapt = leapt == 0 && std::abs (move) > 2 ? move : 0;
            idea.moves.push_back (move);
        }
        return idea;
    };
    const auto a = invent();
    auto b = invent();
    if (random.nextBool())                                                  // often the same rhythm with another tune
    {
        b.starts = a.starts;
        b.moves.resize (b.starts.size(), 1);
    }

    const auto getNearest = [&] (int index, const Chord& chord)
    {
        for (const auto by : { 0, 1, -1, 2, -2 })
            if (index + by >= lowest && index + by <= highest && isInChord (pitchAt (index + by), chord.degree))
                return index + by;
        return index;
    };

    Notes made;
    const auto numBars = (steps + stepsPerBar - 1) / stepsPerBar;
    for (int bar = 0; bar < numBars; ++bar)
    {
        const auto isLast = bar == numBars - 1;
        const auto rests = isLast || bar % 4 == 3;
        const auto& idea = bar % 4 == 1 && ! isLast ? b : a;
        const auto from = bar * stepsPerBar, end = juce::jmin (steps, from + stepsPerBar);
        auto index = idea.from;
        for (size_t i = 0; i < idea.starts.size(); ++i)
        {
            const auto start = from + idea.starts[i];
            const auto isEnding = rests && idea.starts[i] >= 8;
            if (start >= end)
                break;
            if (i > 0)
                index += idea.moves[i];
            if (index < lowest)     index = lowest + (lowest - index);
            if (index > highest)    index = highest - (index - highest);

            auto next = i + 1 < idea.starts.size() && ! isEnding ? from + idea.starts[i + 1] : end;
            const auto& chord = at (chords, start);
            next = juce::jmin (next, start + (isEnding ? 8 : speed == 0 ? 8 : 6));
            // Strong beats and long notes are part of the chord. The ones between only have to be in the key.
            if (start % 8 == 0 || next - start >= 4 || isEnding || start == chord.start)
                index = getNearest (index, chord);
            if (const auto changes = chord.start + chord.length; next > changes && ! isInChord (pitchAt (index), at (chords, changes).degree))
                next = changes;
            made.push_back ({ pitchAt (index), start, next - start, start % 8 == 0 ? 88 : start % 4 == 0 ? 80 : 70 + random.nextInt (6) });
            if (isEnding)
                break;
        }
    }
    return made;
}

juce::String Writer::describe (const Chords& chords) const
{
    juce::StringArray names;
    auto last = -1;
    for (const auto& c : chords)
    {
        if (c.degree == last)
            continue;
        last = c.degree;
        const auto third = pitchAt (c.degree + 2) - pitchAt (c.degree), top = pitchAt (c.degree + 4) - pitchAt (c.degree);
        names.add (pitchName (pitchAt (c.degree)).trimCharactersAtEnd ("0123456789") + (top == 6 ? "dim" : third == 3 ? "m" : ""));
    }
    // Once is enough for one that goes round
    if (names.size() == 8)
    {
        auto again = true;
        for (int i = 0; i < 4; ++i)
            again = again && names[i] == names[i + 4];
        if (again)
            names.removeRange (4, 4);
    }
    if (names.size() > 6)
    {
        names.removeRange (6, names.size());
        names.add ("...");
    }
    return names.joinIntoString (" ");
}

} // namespace deadbeat
