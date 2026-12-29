#include "Song.h"
#include "Mixer.h"

namespace deadbeat
{

std::uint32_t Note::newId()
{
    static std::atomic<std::uint32_t> last { 0 };
    return ++last;
}

bool DrumRow::plays (int tick, int swing) const
{
    // Swing makes the first of each two steps longer and the second shorter, rolls and all. Triplets have a lilt of their own.
    const auto length = getTicks(), late = steps == 16 ? swing : 0;
    const auto pair = tick / (2 * length), into = tick % (2 * length);
    const auto isSecond = into >= length + late;
    const auto from = isSecond ? into - length - late : into, room = isSecond ? length - late : length + late;
    const auto times = get (2 * pair + (isSecond ? 1 : 0));
    for (int n = 0; n < times; ++n)
        if (from == n * room / times)
            return true;
    return false;
}

void DrumRow::set (int step, int times)
{
    if (step >= (int) hits.size())
        hits.resize ((size_t) step + 1);
    hits[(size_t) step] = (std::uint8_t) juce::jlimit (0, maxRoll, times);
    while (! hits.empty() && hits.back() == 0)
        hits.pop_back();
}

void DrumRow::setSteps (int newSteps)
{
    const auto old = *this;
    steps = newSteps;
    hits = {};
    for (int i = 0; i < (int) old.hits.size(); ++i)
        if (const auto times = old.get (i); times > 0)
        {
            const auto to = i / old.steps * steps + (i % old.steps * steps + old.steps / 2) / old.steps % steps;
            set (to, juce::jmax (get (to), times));
        }
}

void Pattern::repeatTo (int end)
{
    const auto before = getSteps();
    if (end <= before || kind == Kind::audio || kind == Kind::automation)
        return;

    bars = juce::jmin ((int) maxBars, (end + stepsPerBar - 1) / stepsPerBar);
    const auto once = notes;
    for (int from = before; from < end; from += before)
        for (auto n : once)
            if (from + n.start < juce::jmin (end, getSteps()))
            {
                n.id = Note::newId();
                n.start += from;
                n.length = juce::jmin (n.length, juce::jmin (end, getSteps()) - n.start);
                notes.push_back (n);
            }
    for (auto& row : rows)
        for (int i = before / stepsPerBar * row.steps; i * stepsPerBar < juce::jmin (end, getSteps()) * row.steps; ++i)
            if (const auto times = row.get (i % (before / stepsPerBar * row.steps)); times > 0)
                row.set (i, times);
}

bool Pattern::addBars (int front, int back)
{
    const auto before = bars;
    if (front + back == 0)
        return true;
    if (kind == Kind::audio || bars + front + back > maxBars)
        return false;
    if (kind == Kind::automation)
    {
        auto points = curve.points;
        const auto total = (float) (before + front + back);
        for (auto& p : points)
            p.x = (p.x * (float) before + (float) front) / total;
        if (front > 0)
            points.insert (points.begin(), { 0.0f, points.front().y });
        if (back > 0)
            points.push_back ({ 1.0f, points.back().y });
        if (points.size() > LfoShape::maxPoints)
            return false;
        curve.points = std::move (points);
    }
    bars += front + back;
    for (auto& n : notes)
        n.start += front * stepsPerBar;
    for (auto& row : rows)
        if (! row.isEmpty())
            row.hits.insert (row.hits.begin(), (size_t) (front * row.steps), (std::uint8_t) 0);
    return true;
}

int Pattern::getLength (double bpm) const
{
    return kind != Kind::audio ? getSteps() : juce::jmax (1, (int) std::ceil (juce::jmax (0.0, audio.seconds - audio.skip) * audio.getTempo (bpm) / 15.0 - 0.01));
}

bool Pattern::sounds (const Pattern& other) const
{
    return kind == other.kind && name == other.name && bars == other.bars && rows == other.rows && audio == other.audio && target == other.target && curve == other.curve
        && std::equal (notes.begin(), notes.end(), other.notes.begin(), other.notes.end(), [] (const Note& a, const Note& b)
           { return a.pitch == b.pitch && a.start == b.start && a.length == b.length && a.volume == b.volume; });
}

Song Song::starter()
{
    Song song;
    using Kind = Pattern::Kind;
    song.addTrack (Kind::drums);
    for (int i = 0; i < 3; ++i)
        song.addTrack (Kind::notes);
    return song;
}

const Track* Song::findTrack (std::uint32_t track) const
{
    const auto found = std::find_if (tracks.begin(), tracks.end(), [=] (const Track& t) { return t.id == track; });
    return found == tracks.end() ? nullptr : &*found;
}

const Track* Song::findSlot (Pattern::Kind kind, int slot) const
{
    const auto found = std::find_if (tracks.begin(), tracks.end(), [=] (const Track& t) { return t.kind == kind && t.slot == slot; });
    return found == tracks.end() ? nullptr : &*found;
}

int Song::getFreeSlot (Pattern::Kind kind) const
{
    constexpr std::array<int, 4> most { maxDrums, maxSynths, maxAudio, maxAutomation };
    for (int slot = 0; slot < most[(size_t) kind]; ++slot)
        if (findSlot (kind, slot) == nullptr)
            return slot;
    return -1;
}

Track* Song::addTrack (Pattern::Kind kind, const juce::String& name)
{
    const auto slot = getFreeSlot (kind);
    if (slot < 0)
        return nullptr;

    constexpr std::array<const char*, 4> names { "Drums", "Synth", "Audio", "Automation" };
    Track t;
    t.kind = kind;
    t.slot = slot;
    t.name = name.isNotEmpty() ? name : freeTrackName (names[(size_t) kind]);
    tracks.push_back (t);
    return &tracks.back();
}

const Track* Song::getLine (std::uint32_t id, int start, int length)
{
    const auto* found = findTrack (id);
    if (found == nullptr || found->kind != Pattern::Kind::audio || isFree (id, start, length))
        return found;

    const auto slot = found->slot;
    size_t under = 0;
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].kind == Pattern::Kind::audio && tracks[i].slot == slot)
        {
            if (isFree (tracks[i].id, start, length))
                return &tracks[i];
            under = i + 1;
        }

    Track line;
    line.kind = Pattern::Kind::audio;
    line.slot = slot;
    const auto name = findSlot (line.kind, slot)->name;
    for (int n = 2; line.name.isEmpty(); ++n)
        if (const auto wanted = name + " (" + juce::String (n) + ")"; std::none_of (tracks.begin(), tracks.end(), [&] (const Track& t) { return t.name == wanted; }))
            line.name = wanted;
    return &*tracks.insert (tracks.begin() + (std::ptrdiff_t) under, line);
}

void Song::removeTrack (std::uint32_t track)
{
    std::erase_if (clips, [=] (const Clip& c) { return c.track == track; });
    std::erase_if (tracks, [=] (const Track& t) { return t.id == track; });
    tidy();
}

void Song::moveTrack (std::uint32_t track, int by)
{
    const auto* found = findTrack (track);
    if (found == nullptr)
        return;
    const auto from = (int) (found - tracks.data()), to = juce::jlimit (0, (int) tracks.size() - 1, from + by);
    const auto moving = *found;
    tracks.erase (tracks.begin() + from);
    tracks.insert (tracks.begin() + to, moving);
}

const Pattern* Song::find (std::uint32_t pattern) const
{
    const auto found = std::find_if (patterns.begin(), patterns.end(), [=] (const Pattern& p) { return p.id == pattern; });
    return found == patterns.end() ? nullptr : &*found;
}

const Clip* Song::findClip (std::uint32_t clip) const
{
    const auto found = std::find_if (clips.begin(), clips.end(), [=] (const Clip& c) { return c.id == clip; });
    return found == clips.end() ? nullptr : &*found;
}

const Clip* Song::findClipNear (std::uint32_t track, int start, int length) const
{
    // Nothing between them counts as being there. Of those, the one playing at the start is best, and then the first after it.
    const Clip* best = nullptr;
    const auto rank = [=] (const Clip& c)
    {
        const auto apart = juce::jmax (0, c.start - (start + length - 1), start - (c.getEnd() - 1));
        return std::pair (apart, juce::jmax (0, c.start - start));
    };
    for (const auto& c : clips)
        if (c.track == track && (best == nullptr || rank (c) < rank (*best)))
            best = &c;
    return best;
}

static juce::String getFreeName (const juce::String& like, const std::function<bool (const juce::String&)>& isTaken)
{
    // "Melody 2" is followed by "Melody 3", whichever one it came from
    const auto base = like.trimCharactersAtEnd ("0123456789").trimEnd(), stem = base.isEmpty() ? juce::String ("Pattern") : base;
    for (int n = 1;; ++n)
        if (const auto name = stem + " " + juce::String (n); ! isTaken (name))
            return name;
}

juce::String Song::freeName (const juce::String& like) const
{
    return getFreeName (like, [this] (const juce::String& name) { return std::any_of (patterns.begin(), patterns.end(), [&] (const Pattern& p) { return p.name == name; }); });
}

juce::String Song::freeTrackName (const juce::String& like) const
{
    return getFreeName (like, [this] (const juce::String& name) { return std::any_of (tracks.begin(), tracks.end(), [&] (const Track& t) { return t.name == name; }); });
}

juce::String Song::getCopyName (const juce::String& like) const
{
    // Only a small number after a space counts it. "Bass 808" isn't the 808th one.
    auto stem = like.trimEnd();
    if (stem.endsWithChar (')') && stem.contains (" (") && stem.fromLastOccurrenceOf ("(", false, false).dropLastCharacters (1).containsOnly ("0123456789"))
        stem = stem.upToLastOccurrenceOf (" (", false, false);        // the line of a take, such as "Vocals (2)"
    if (const auto end = stem.fromLastOccurrenceOf (" ", false, false); end.length() < 3 && end.length() < stem.length() && end.isNotEmpty() && end.containsOnly ("0123456789"))
        stem = stem.dropLastCharacters (end.length()).trimEnd();
    for (int n = 2;; ++n)
        if (const auto name = stem + " " + juce::String (n); std::none_of (tracks.begin(), tracks.end(), [&] (const Track& t) { return t.name == name; }))
            return name;
}

Pattern& Song::add (const Track& track)
{
    Pattern p;
    p.kind = track.kind;
    if (p.kind == Pattern::Kind::automation)
        p.name = track.name;
    p.bars = p.kind == Pattern::Kind::drums ? 1 : 4;
    return patterns.emplace_back (std::move (p));
}

Clip& Song::place (std::uint32_t pattern, std::uint32_t track, int start, int length)
{
    auto& c = clips.emplace_back();
    c.pattern = pattern;
    c.track = track;
    c.start = start;
    c.length = length;
    return c;
}

// How much of that length fits before the next clip
int Song::getRoomFrom (std::uint32_t track, int start, int length) const
{
    length = juce::jmin (length, maxBars * stepsPerBar - start);
    for (const auto& c : clips)
        if (c.track == track && c.getEnd() > start)
            length = juce::jmin (length, c.start - start);
    return length;
}

const Clip* Song::paste (const Pattern& pattern, std::uint32_t id, int start, int length)
{
    const auto* track = findTrack (id);
    length = getRoomFrom (id, start, length);
    if (track == nullptr || track->kind != pattern.kind || length <= 0)
        return nullptr;

    auto copy = pattern;
    copy.id = Note::newId();
    for (auto& n : copy.notes)
        n.id = Note::newId();
    patterns.push_back (copy);
    return &place (copy.id, id, start, length);
}

const Clip* Song::addClip (std::uint32_t id, int start, int length)
{
    const auto* track = findTrack (id);
    if (track == nullptr || track->kind == Pattern::Kind::audio)
        return nullptr;

    length = getRoomFrom (id, start, length);
    if (length <= 0)
        return nullptr;

    // Automation carries on with the same knob
    const auto* nearest = track->kind == Pattern::Kind::automation ? findClipNear (id, start, length) : nullptr;
    const auto* like = nearest != nullptr ? find (nearest->pattern) : nullptr;
    auto made = like != nullptr ? *like : Pattern();
    if (like != nullptr)
    {
        made.id = Note::newId();
        patterns.push_back (made);
    }
    else
    {
        // As long as the clip, within reason, so nothing repeats that wasn't asked to
        auto& added = add (*track);
        if (added.kind != Pattern::Kind::drums)
            added.bars = juce::jlimit (1, 4, (length + stepsPerBar - 1) / stepsPerBar);
        made = added;
    }
    return &place (made.id, id, start, length);
}

int Song::findRoom (std::uint32_t track, int start, int length) const
{
    for (;;)
    {
        const auto clash = std::find_if (clips.begin(), clips.end(), [=] (const Clip& c) { return c.track == track && c.start < start + length && c.getEnd() > start; });
        if (clash == clips.end())
            return start + length <= maxBars * stepsPerBar ? start : -1;
        start = clash->getEnd();
    }
}

const Clip* Song::duplicateClip (std::uint32_t id)
{
    const auto* from = findClip (id);
    const auto made = from != nullptr ? paste (copy ({ id }), from->getEnd()) : std::vector<std::uint32_t>();
    return made.empty() ? nullptr : findClip (made[0]);
}

std::vector<Copied> Song::copy (const std::set<std::uint32_t>& ids) const
{
    std::vector<Copied> made;
    for (const auto& c : clips)
        if (const auto* p = find (c.pattern); p != nullptr && ids.contains (c.id))
            made.push_back ({ c, *p });
    return made;
}

std::vector<std::uint32_t> Song::paste (const std::vector<Copied>& copied, int start)
{
    if (copied.empty())
        return {};
    const auto first = std::min_element (copied.begin(), copied.end(), [] (const Copied& a, const Copied& b) { return a.clip.start < b.clip.start; })->clip.start;
    for (auto clash = true; clash;)
    {
        clash = false;
        for (const auto& each : copied)
        {
            const auto at = start + each.clip.start - first, room = findRoom (each.clip.track, at, each.clip.length);
            if (room < 0)
                return {};
            start += room - at;
            clash = clash || room > at;
        }
    }

    std::vector<std::uint32_t> made;
    for (auto [clip, pattern] : copied)
    {
        clip.id = Note::newId();
        clip.start += start - first;
        clip.pattern = pattern.id = Note::newId();
        for (auto& n : pattern.notes)
            n.id = Note::newId();
        patterns.push_back (std::move (pattern));
        clips.push_back (clip);
        made.push_back (clip.id);
    }
    return made;
}

void Song::resize (std::uint32_t id, int start, int end, bool repeats)
{
    auto* c = findClip (id);
    auto* p = c != nullptr ? find (c->pattern) : nullptr;
    if (p == nullptr || p->kind == Pattern::Kind::audio || start < 0 || end <= start)
        return;

    auto steps = p->getSteps(), offset = c->offset + start - c->start;
    if (! repeats && (start < c->start || end > c->getEnd()) && (offset < 0 || offset + end - start > steps))
    {
        // What it repeats already is written out first, so that still sounds the same
        const auto front = (juce::jmax (0, -offset) + stepsPerBar - 1) / stepsPerBar;
        const auto last = c->offset + c->length, bars = (juce::jmax (last, offset + end - start) + stepsPerBar - 1) / stepsPerBar;
        const auto isCurve = p->kind == Pattern::Kind::automation;
        auto longer = *p;
        if (front + juce::jmax (bars, p->bars) <= Pattern::maxBars && ! (isCurve && last > steps))
        {
            longer.repeatTo (last);
            if (longer.addBars (front, juce::jmax (0, bars - longer.bars)))
            {
                *p = longer;
                steps = p->getSteps();
                offset += front * stepsPerBar;
            }
        }
    }
    c->start = start;
    c->length = end - start;
    c->offset = (offset % steps + steps) % steps;
}

void Song::resizeSound (std::uint32_t id, double start, double end, double bpm)
{
    auto* c = findClip (id);
    auto* p = c != nullptr ? find (c->pattern) : nullptr;
    if (p == nullptr || p->kind != Pattern::Kind::audio)
        return;

    auto& audio = p->audio;
    auto anchor = c->start - c->offset;                   // where the sound would start if all of it was there
    const auto before = (int) std::floor (audio.skip / audio.toSeconds (1.0, bpm) + 1.0e-6);
    start = juce::jmax (start, 0.0, (double) (anchor - before));
    const auto whole = audio.seconds > 0.0 ? anchor + p->getLength (bpm) : Song::maxBars * stepsPerBar;
    end = juce::jmin (end, (double) juce::jmax (whole, c->getEnd()), (double) (maxBars * stepsPerBar));
    if (end - start < 0.1)
        return;

    c->start = (int) std::floor (start + 1.0e-3);
    c->trimStart = juce::jmax (0.0, start - c->start);
    const auto last = (int) std::ceil (end - 1.0e-3);
    c->trimEnd = juce::jmax (0.0, last - end);
    c->length = last - c->start;
    if (c->start < anchor)
    {
        audio.skip = juce::jmax (0.0, audio.skip - audio.toSeconds (anchor - c->start, bpm));
        anchor = c->start;
    }
    c->offset = c->start - anchor;
}

void Song::repeatSound (std::uint32_t id, int end)
{
    const auto* from = findClip (id);
    const auto* p = from != nullptr ? find (from->pattern) : nullptr;
    if (p == nullptr)
        return;
    const auto original = *from;
    const auto pattern = *p;
    constexpr int most = 64;
    end = juce::jmin (end, maxBars * stepsPerBar);
    for (int n = 1; n <= most && original.start + n * original.length < end; ++n)
    {
        auto next = original;
        auto its = pattern;
        next.id = Note::newId();
        next.pattern = its.id = Note::newId();
        next.start += n * original.length;
        if (next.getEnd() > end)
        {
            next.length = end - next.start;
            next.trimEnd = 0.0;
        }
        patterns.push_back (std::move (its));
        clips.push_back (next);
    }
}

void Song::stretchSound (std::uint32_t id, int start, int end, double bpm)
{
    auto* c = findClip (id);
    auto* p = c != nullptr ? find (c->pattern) : nullptr;
    if (p == nullptr || p->kind != Pattern::Kind::audio || start < 0 || end <= start)
        return;

    auto& audio = p->audio;
    const auto now = audio.getTempo (bpm), next = now * (end - start) / c->length;
    if (bpm / next < AudioFile::slowest || bpm / next > AudioFile::fastest)
        return;
    audio.skip += c->offset * 15.0 / now;                 // so it still starts at the same place in the file
    audio.stretch *= next / now;
    c->trimStart = juce::jmin (0.95, c->trimStart * next / now);
    c->trimEnd = juce::jmin (0.95, c->trimEnd * next / now);
    c->offset = 0;
    c->start = start;
    c->length = end - start;
}

void Song::setStretch (std::uint32_t id, double stretch, double bpm)
{
    auto* c = findClip (id);
    auto* p = c != nullptr ? find (c->pattern) : nullptr;
    if (p == nullptr || p->kind != Pattern::Kind::audio || stretch <= 0.0)
        return;

    auto& audio = p->audio;
    const auto now = audio.getTempo (bpm), plain = now / audio.stretch;
    stretch = juce::jlimit (bpm / plain / AudioFile::fastest, bpm / plain / AudioFile::slowest, stretch);
    const auto next = plain * stretch;

    // The first and last moments that are heard stay the same ones
    const auto heardFrom = audio.skip + (c->offset + c->trimStart) * 15.0 / now;
    const auto heard = (c->length - c->trimStart - c->trimEnd) * next / now;
    audio.stretch = std::abs (stretch - 1.0) < 1.0e-9 ? 1.0 : stretch;
    audio.skip = juce::jmax (0.0, heardFrom - c->trimStart * 15.0 / next);
    c->trimStart = juce::jmin (c->trimStart, heardFrom * next / 15.0);
    c->offset = 0;
    const auto end = juce::jmin (c->trimStart + heard, (double) (maxBars * stepsPerBar - c->start));
    c->length = juce::jmax (1, (int) std::ceil (end - 1.0e-6));    // finely, as a knob does this over and over
    c->trimEnd = juce::jlimit (0.0, 0.999999, c->length - end);
}

void Song::turnSound (std::uint32_t id, double bpm)
{
    auto* c = findClip (id);
    auto* p = c != nullptr ? find (c->pattern) : nullptr;
    if (p == nullptr || p->kind != Pattern::Kind::audio)
        return;

    auto& audio = p->audio;
    const auto from = audio.skip + audio.toSeconds (c->offset, bpm);
    audio.skip = juce::jmax (0.0, audio.seconds - from - audio.toSeconds (c->length, bpm));
    audio.backwards = ! audio.backwards;
    c->offset = 0;
    std::swap (c->trimStart, c->trimEnd);
}

void Song::revertSound (std::uint32_t id, double bpm)
{
    setStretch (id, 1.0, bpm);
    if (const auto* clip = findClip (id))
        if (const auto* sound = find (clip->pattern); sound != nullptr && sound->audio.backwards)
            turnSound (id, bpm);
    auto* c = findClip (id);
    auto* p = c != nullptr ? find (c->pattern) : nullptr;
    if (p == nullptr || p->kind != Pattern::Kind::audio)
        return;

    auto& audio = p->audio;
    audio.gainDb = audio.clean = audio.noiseFrom = audio.noiseTo = audio.pitch = audio.fadeIn = audio.fadeOut = 0.0;
    audio.tape = false;
    audio.shape = {};

    // Where it would start if none had been cut off, which may fall between steps after a stretch
    const auto perStep = audio.toSeconds (1.0, bpm);
    const auto start = juce::jmax (0.0, c->start - c->offset - (audio.skip - audio.firstSkip) / perStep);
    c->start = (int) std::floor (start + 1.0e-3);
    c->trimStart = start - c->start < 2.0e-3 ? 0.0 : start - c->start;
    audio.skip = juce::jmax (0.0, audio.firstSkip - c->trimStart * perStep);
    c->offset = 0;
    c->trimEnd = 0.0;
    c->length = juce::jlimit (1, maxBars * stepsPerBar - c->start, p->getLength (bpm));
}

void Song::split (std::uint32_t id, int step)
{
    auto* first = findClip (id);
    const auto* pattern = first != nullptr ? find (first->pattern) : nullptr;
    if (pattern == nullptr || step <= first->start || step >= first->getEnd())
        return;

    auto second = *first;
    second.id = Note::newId();
    second.start = step;
    second.length = first->getEnd() - step;
    second.offset = first->offset + step - first->start;
    first->length = step - first->start;
    first->trimEnd = second.trimStart = 0.0;
    if (pattern->kind != Pattern::Kind::audio)            // a recording never repeats, so its place isn't wrapped round
        second.offset %= pattern->getSteps();

    // Its own copy starts with what it plays, rather than bars it never gets to
    auto copy = *pattern;
    copy.id = second.pattern = Note::newId();
    copy.audio.fadeIn = find (first->pattern)->audio.fadeOut = 0.0;      // nothing fades where it's cut
    if (copy.kind == Pattern::Kind::notes && second.offset > 0 && second.offset % stepsPerBar == 0 && second.offset + second.length <= copy.getSteps())
    {
        const auto from = std::exchange (second.offset, 0);
        std::erase_if (copy.notes, [=] (const Note& n) { return n.start < from; });
        for (auto& n : copy.notes)
            n.start -= from;
        copy.bars -= from / stepsPerBar;
    }
    for (auto& n : copy.notes)
        n.id = Note::newId();
    patterns.push_back (std::move (copy));
    clips.push_back (second);
}

void Song::tidy()
{
    // A curve is all there is to an automation track
    std::erase_if (tracks, [this] (const Track& t) { return t.kind == Pattern::Kind::automation && std::none_of (clips.begin(), clips.end(), [&] (const Clip& c) { return c.track == t.id; }); });

    std::set<std::uint32_t> used;
    std::erase_if (clips, [this] (const Clip& c) { return find (c.pattern) == nullptr; });
    for (auto& c : clips)
        if (! used.insert (c.pattern).second)
        {
            auto copy = *find (c.pattern);
            copy.id = c.pattern = Note::newId();
            for (auto& n : copy.notes)
                n.id = Note::newId();
            used.insert (copy.id);
            patterns.push_back (std::move (copy));
        }
    std::erase_if (patterns, [&] (const Pattern& p) { return ! used.contains (p.id); });

    // A sound that went to a channel that's gone goes back to its own track's
    for (auto& p : patterns)
        if (p.audio.channel >= 0 && std::none_of (tracks.begin(), tracks.end(), [&] (const Track& t) { return tracks::getChannel (t) == p.audio.channel; }))
            p.audio.channel = -1;
}

void Song::setPatternBars (std::uint32_t id, int bars)
{
    auto* p = find (id);
    if (p == nullptr || p->kind == Pattern::Kind::audio)
        return;

    const auto before = p->getSteps();
    bars = juce::jlimit (1, Pattern::maxBars, bars);
    if (p->kind == Pattern::Kind::drums)
        p->repeatTo (bars * stepsPerBar);
    p->bars = bars;
    for (auto& row : p->rows)
        while ((int) row.hits.size() > bars * row.steps)
            row.set ((int) row.hits.size() - 1, 0);
    std::erase_if (p->notes, [=] (const Note& n) { return n.start >= p->getSteps(); });
    for (auto& n : p->notes)
        n.length = juce::jmin (n.length, p->getSteps() - n.start);
    for (auto& c : clips)
        if (c.pattern == id)
        {
            c.offset %= p->getSteps();
            if (c.length != before || c.offset != 0)
                continue;
            c.length = juce::jmin (p->getSteps(), maxBars * stepsPerBar - c.start);
            for (const auto& next : clips)
                if (next.track == c.track && next.start > c.start)
                    c.length = juce::jmin (c.length, juce::jmax (1, next.start - c.start));
        }
}

double Song::findStep (std::uint32_t id, double step) const
{
    if (const auto* p = find (id))
        for (const auto& c : clips)
            if (c.pattern == id && step >= c.start && step < c.getEnd())
                return std::fmod (step - c.start + c.offset, p->getSteps());
    return -1.0;
}

int Song::getEnd (bool withMuted) const
{
    int end = 0;
    for (const auto& clip : clips)
        if (withMuted || ! clip.muted)
            end = juce::jmax (end, clip.getEnd());
    return end;
}

int Song::getBars() const
{
    const auto end = getEnd (false);
    return end == 0 ? barsWhenEmpty : (end + stepsPerBar - 1) / stepsPerBar;
}

bool Song::isFree (std::uint32_t track, int start, int length) const
{
    return std::none_of (clips.begin(), clips.end(), [=] (const Clip& c) { return c.track == track && c.start < start + length && c.getEnd() > start; });
}

bool Song::isInKey (int pitch) const
{
    constexpr int minor = 0b010110101101, major = 0b101010110101;   // bit 0 is the root
    return (((keyMinor ? minor : major) >> ((pitch - keyRoot + 120) % 12)) & 1) != 0;
}

juce::String Song::getKeyName() const    { return pitchName (keyRoot).dropLastCharacters (1) + (keyMinor ? " minor" : " major"); }

void Song::changeKey (int root, bool minor, bool moveNotes)
{
    if (root == keyRoot && minor == keyMinor)
        return;

    constexpr std::array<int, 7> inMinor { 0, 2, 3, 5, 7, 8, 10 }, inMajor { 0, 2, 4, 5, 7, 9, 11 };
    const auto old = *this;
    keyRoot = root;
    keyMinor = minor;
    if (! moveNotes)
        return;

    // Whichever way is shorter, without ending up an octave from where it all began
    auto by = root - old.keyRoot;
    if (std::abs (by) > 6)
        by += by > 0 ? -12 : 12;
    if (std::abs (keyMoved + by) > 11)
        by += by > 0 ? -12 : 12;
    keyMoved += by;

    const auto& from = old.keyMinor ? inMinor : inMajor;
    const auto& to = minor ? inMinor : inMajor;
    for (auto& p : patterns)
    {
        const auto isIn = [&] (const Song& key) { return std::all_of (p.notes.begin(), p.notes.end(), [&] (const Note& n) { return key.isInKey (n.pitch); }); };
        if (isIn (*this) && ! isIn (old))
            continue;
        for (auto& n : p.notes)
        {
            // Its place in the scale stays the same. One between two places stays just above the lower one.
            const auto above = (n.pitch - old.keyRoot + 120) % 12;
            size_t place = 6;
            while (from[place] > above)
                --place;
            n.pitch += by + to[place] - from[place];
            // One that Deadbeat wrote is never meant to be outside the key
            if (n.by != Note::By::you && ! isInKey (n.pitch))
                --n.pitch;
            while (n.pitch < 0)                 n.pitch += 12;
            while (n.pitch > Note::maxPitch)    n.pitch -= 12;
        }
    }
}

juce::String pitchName (int pitch)
{
    constexpr std::array<const char*, 12> names { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[(size_t) (pitch % 12)] + juce::String (pitch / 12);
}

//==============================================================================
static bool needsTicks (const Pattern& p)
{
    return p.kind == Pattern::Kind::drums && std::any_of (p.rows.begin(), p.rows.end(), [] (const DrumRow& r)
    {
        return r.steps != 16 || std::any_of (r.hits.begin(), r.hits.end(), [] (int times) { return times > 1; });
    });
}

SongPlanPtr SongPlan::forSong (const Song& song, const SoundFinder& find)    { return forPlace (song, 0, song.getBars(), find); }

SongPlanPtr SongPlan::forPlace (const Song& song, int firstBar, int numBars, const SoundFinder& find)
{
    auto plan = std::make_shared<SongPlan>();
    plan->patterns = song.patterns;
    plan->bars = numBars;
    plan->key = 0;
    for (int note = 0; note < 12; ++note)
        plan->key |= song.isInKey (note) ? 1 << note : 0;

    for (const auto& p : song.patterns)
        plan->sounds.push_back (p.kind == Pattern::Kind::audio && find != nullptr ? find (p.audio) : nullptr);

    for (const auto& clip : song.clips)
        if (const auto *pattern = song.find (clip.pattern); pattern != nullptr)
        {
            const auto* track = song.findTrack (clip.track);
            if (track == nullptr || track->kind != pattern->kind || track->off || clip.muted)
                continue;
            const Part part { (size_t) (pattern - song.patterns.data()), clip.start - firstBar * stepsPerBar, clip.length, clip.offset, clip.id, track->slot, clip.trimStart, clip.trimEnd, track->getSwingTicks() };
            if (pattern->kind != Pattern::Kind::automation)
            {
                if (part.start < numBars * stepsPerBar && part.start + part.length > 0)
                    plan->parts.push_back (part);
                continue;
            }
            if (pattern->target.what == Target::What::none)
                continue;
            auto move = std::find_if (plan->moves.begin(), plan->moves.end(), [&] (const Move& m) { return m.target == pattern->target; });
            if (move == plan->moves.end())
                move = plan->moves.insert (move, { pattern->target, {} });
            move->parts.push_back (part);
        }

    for (auto& m : plan->moves)
        std::stable_sort (m.parts.begin(), m.parts.end(), [] (const Part& a, const Part& b) { return a.start < b.start; });

    plan->hasFineHits = std::any_of (song.patterns.begin(), song.patterns.end(), needsTicks)
                     || std::any_of (plan->parts.begin(), plan->parts.end(), [] (const Part& p) { return p.swing > 0; });
    return plan;
}

float SongPlan::getValue (const Move& move, double step) const
{
    const Part* found = nullptr;
    for (const auto& p : move.parts)
    {
        if (p.start > step)
            break;
        // One that's still going beats one that's over
        const auto goes = [step] (const Part& a) { return step < a.start + a.length; };
        if (found == nullptr || goes (p) || (! goes (*found) && p.start + p.length >= found->start + found->length))
            found = &p;
    }
    if (found == nullptr)
        return -1.0f;

    const auto& pattern = patterns[found->pattern];
    const auto steps = (double) pattern.getSteps(), into = juce::jmin (step - found->start, (double) found->length) + found->offset;
    const auto at = std::fmod (into, steps);
    return pattern.curve.at ((float) (at == 0.0 && into > found->offset && step >= found->start + found->length ? 1.0 : at / steps));
}

} // namespace deadbeat
