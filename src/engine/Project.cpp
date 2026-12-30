#include "Project.h"
#include "SampleLibrary.h"
#include <map>
#include <set>

namespace deadbeat
{

namespace
{
    double number (const juce::var& root, const char* key, double fallback, double low, double high)
    {
        const auto& value = root[key];
        return value.isDouble() || value.isInt() || value.isInt64() ? juce::jlimit (low, high, (double) value) : fallback;
    }

    // Before format 7 the live input had a channel to itself, and recordings played through it. That's an audio track now.
    constexpr int oldInput = 4;
    int findChannel (const juce::String& key)    { return key == "input" ? tracks::firstAudio + oldInput : tracks::fromKey (key); }

    constexpr std::array<const char*, 7> targetKeys { "none", "volume", "pan", "sendA", "sendB", "effect", "synth" };

    // Effects are named by their place on the track, as their ids only last until Deadbeat closes
    juce::var writeTarget (const Target& target, const MixerSettings& mixer)
    {
        auto* o = new juce::DynamicObject();
        juce::var result (o);
        o->setProperty ("what", targetKeys[(size_t) target.what]);
        if (target.what == Target::What::synth)
        {
            o->setProperty ("synth", target.index);
            o->setProperty ("param", ParamInfo::get (target.param).key);
            return result;
        }
        if (target.what == Target::What::none)
            return result;

        o->setProperty ("track", tracks::getKey (target.index));
        if (target.what == Target::What::effect)
            for (size_t t = 0; t < mixer.tracks.size(); ++t)
                for (size_t i = 0; i < mixer.tracks[t].effects.size(); ++i)
                    if (const auto& e = mixer.tracks[t].effects[i]; e.id == target.effect)
                    {
                        o->setProperty ("track", tracks::getKey ((int) t));
                        o->setProperty ("effect", (int) i);
                        o->setProperty ("param", EffectInfo::get (e.type).params[(size_t) target.param].key);
                    }
        return result;
    }

    Target readTarget (const juce::var& item, const MixerSettings& mixer)
    {
        Target target;
        const auto what = std::find_if (targetKeys.begin(), targetKeys.end(), [&] (const char* k) { return item["what"].toString() == k; });
        if (what == targetKeys.end())
            return {};
        target.what = (Target::What) std::distance (targetKeys.begin(), what);

        const auto param = item["param"].toString();
        if (target.what == Target::What::synth)
        {
            target.index = juce::jlimit (0, maxSynths - 1, (int) item["synth"]);
            for (target.param = 0; target.param < param::count; ++target.param)
                if (ParamInfo::get (target.param).key == param)
                    return target;
            return {};
        }

        target.index = findChannel (item["track"].toString());
        if (target.what == Target::What::none || target.index < 0)
            return {};
        if (target.what != Target::What::effect)
            return target;

        const auto& effects = mixer.tracks[(size_t) target.index].effects;
        const auto place = item["effect"].isInt() ? (int) item["effect"] : -1;
        if (place < 0 || place >= (int) effects.size())
            return {};
        const auto& effect = effects[(size_t) place];
        target.effect = effect.id;
        const auto& params = EffectInfo::get (effect.type).params;
        for (target.param = 0; target.param < (int) params.size(); ++target.param)
            if (param == params[(size_t) target.param].key)
                return target;
        return {};
    }

    constexpr std::array<const char*, 4> kindKeys { "drums", "notes", "audio", "automation" };

    juce::var writeSong (const Song& song, const MixerSettings& mixer)
    {
        const auto object = [] (std::initializer_list<std::pair<const char*, juce::var>> values)
        {
            auto* o = new juce::DynamicObject();
            for (const auto& [key, value] : values)
                o->setProperty (key, value);
            return juce::var (o);
        };
        const auto row = [] (std::initializer_list<int> values)
        {
            juce::Array<juce::var> list;
            for (const auto v : values)
                list.add (v);
            return juce::var (list);
        };

        juce::Array<juce::var> trackList, patterns, clips, sections;
        const auto place = [&song] (std::uint32_t track) { const auto* t = song.findTrack (track); return t != nullptr ? (int) (t - song.tracks.data()) : -1; };
        for (const auto& t : song.tracks)
            trackList.add (object ({ { "kind", kindKeys[(size_t) t.kind] }, { "name", t.name }, { "slot", t.slot }, { "off", t.off }, { "swing", t.swing } }));

        // Patterns are in the order their clips are
        std::vector<const Pattern*> used;
        const auto indexOf = [&used] (const Pattern* p) { return (int) (std::find (used.begin(), used.end(), p) - used.begin()); };
        for (const auto& c : song.clips)
            if (const auto* p = song.find (c.pattern); p != nullptr && indexOf (p) == (int) used.size())
                used.push_back (p);
        for (const auto* each : used)
        {
            const auto& p = *each;
            if (p.kind == Pattern::Kind::audio)
            {
                patterns.add (object ({ { "kind", "audio" }, { "name", p.name }, { "file", p.audio.path }, { "seconds", p.audio.seconds }, { "skip", p.audio.skip }, { "firstSkip", p.audio.firstSkip }, { "stretch", p.audio.stretch },
                                        { "gainDb", p.audio.gainDb }, { "side", p.audio.side }, { "tempo", p.audio.tempo }, { "clean", p.audio.clean },
                                        { "noiseFrom", p.audio.noiseFrom }, { "noiseTo", p.audio.noiseTo }, { "pitch", p.audio.pitch }, { "tape", p.audio.tape },
                                        { "backwards", p.audio.backwards }, { "fadeIn", p.audio.fadeIn }, { "fadeOut", p.audio.fadeOut }, { "shape", p.audio.shape.toVar() },
                                        { "channel", p.audio.channel >= 0 ? tracks::getKey (p.audio.channel) : juce::String() } }));
                continue;
            }
            if (p.kind == Pattern::Kind::automation)
            {
                juce::Array<juce::var> points;
                for (const auto& point : p.curve.points)
                    points.add (juce::Array<juce::var> { (double) point.x, (double) point.y });
                patterns.add (object ({ { "kind", "automation" }, { "name", p.name }, { "bars", p.bars }, { "target", writeTarget (p.target, mixer) }, { "smooth", p.curve.smooth }, { "points", points } }));
                continue;
            }

            const auto isDrums = p.kind == Pattern::Kind::drums;
            juce::Array<juce::var> content;
            if (isDrums)
                for (int pad = 0; pad < numPads; ++pad)
                {
                    // As many letters as the row has steps: a dot for nothing, or how many times it plays
                    juce::String steps;
                    for (int step = 0; step < p.rows[(size_t) pad].steps * p.bars; ++step)
                        steps << (p.hasHit (pad, step) ? juce::String (p.getHit (pad, step)) : ".");
                    content.add (steps);
                }
            else
                for (const auto& n : p.notes)
                    content.add (n.by == Note::By::you ? row ({ n.pitch, n.start, n.length, n.volume }) : row ({ n.pitch, n.start, n.length, n.volume, (int) n.by }));

            patterns.add (isDrums ? object ({ { "kind", "drums" }, { "name", p.name }, { "bars", p.bars }, { "steps", content } })
                                  : object ({ { "kind", "notes" }, { "name", p.name }, { "bars", p.bars }, { "notes", content } }));
        }

        // Clips name their pattern and track by their places in the lists
        for (const auto& c : song.clips)
            if (const auto* p = song.find (c.pattern))
            {
                auto item = row ({ indexOf (p), place (c.track), c.start, c.length, c.offset, c.muted ? 1 : 0 });
                if (c.trimStart > 0.0 || c.trimEnd > 0.0)
                {
                    item.append (c.trimStart);
                    item.append (c.trimEnd);
                }
                clips.add (item);
            }
        for (const auto& s : song.sections)
            sections.add (object ({ { "name", s.name }, { "bar", s.bar } }));

        return object ({ { "tracks", trackList }, { "patterns", patterns }, { "clips", clips }, { "sections", sections },
                         { "keyRoot", song.keyRoot }, { "keyMinor", song.keyMinor }, { "keyMoved", song.keyMoved } });
    }

    // An item of a list, or nothing if a damaged file has no such list or item
    juce::var itemOf (const juce::var& list, int index)    { return index < list.size() ? list[index] : juce::var(); }

    int whole (const juce::var& value, int fallback, int low, int high)
    {
        return value.isInt() || value.isInt64() || value.isDouble() ? (int) juce::jlimit ((double) low, (double) high, (double) value) : fallback;
    }

    void readSteps (Pattern& pattern, int pad, const juce::String& steps)
    {
        auto& row = pattern.rows[(size_t) pad];
        row = {};
        if (std::find (DrumRow::grids.begin(), DrumRow::grids.end(), steps.length() / pattern.bars) != DrumRow::grids.end())
            row.steps = steps.length() / pattern.bars;
        for (int step = 0; step < juce::jmin (row.steps * pattern.bars, steps.length()); ++step)
            pattern.setHit (pad, step, steps[step] == 'x' ? 1 : steps[step] >= '1' && steps[step] <= '9' ? (int) (steps[step] - '0') : 0);
    }

    // Before format 7, and in format 8, lanes could hold any mix of clips. Here each sound has a track, and takes what it plays along.
    struct OldSong
    {
        const juce::var& root;
        Song& song;

        std::uint32_t want (Pattern::Kind kind, int slot, const juce::String& name) const
        {
            if (const auto* found = song.findSlot (kind, slot))
                return found->id;
            song.tracks.push_back ({ Note::newId(), kind, name, slot });
            return song.tracks.back().id;
        }

        // Curves for the same knob share a track. If there are more knobs than there can be tracks, the last takes the rest.
        std::uint32_t getKnobTrack (const Pattern& pattern) const
        {
            if (pattern.target.what != Target::What::none)
                for (const auto& [track, target] : knobs)
                    if (target == pattern.target)
                        return track;
            const auto slot = song.getFreeSlot (Pattern::Kind::automation);
            const auto track = want (Pattern::Kind::automation, slot < 0 ? maxAutomation - 1 : slot, pattern.name);
            knobs.emplace_back (track, pattern.target);
            return track;
        }

        // Before format 7 each pattern said which sound it was for
        std::uint32_t getTrack (const Pattern& pattern, const juce::var& item) const
        {
            if (pattern.kind == Pattern::Kind::drums)
                return want (pattern.kind, 0, "Drums 1");
            if (pattern.kind == Pattern::Kind::automation)
                return getKnobTrack (pattern);
            const auto isNotes = pattern.kind == Pattern::Kind::notes;
            const auto slot = isNotes ? whole (item["synth"], 0, 0, maxSynths - 1) : whole (item["track"], 0, -1, oldInput - 1);
            return slot < 0 ? want (pattern.kind, oldInput, "Recordings") : want (pattern.kind, slot, (isNotes ? "Synth " : "Audio ") + juce::String (slot + 1));
        }

        // The place in the list was the lane, until format 8 left out the ones with nothing to say
        juce::var getLane (int lane) const
        {
            const auto& all = root["lanes"];
            for (int i = 0; i < all.size(); ++i)
                if (whole (all[i]["lane"], i, 0, 1 << 20) == lane)
                    return all[i];
            return {};
        }

        bool isHeard (int lane) const
        {
            auto anySolo = false;
            for (int i = 0; i < root["lanes"].size(); ++i)
                anySolo = anySolo || (bool) itemOf (root["lanes"], i)["solo"];
            return ! (bool) getLane (lane)["mute"] && (! anySolo || (bool) getLane (lane)["solo"]);
        }

        mutable std::vector<std::pair<std::uint32_t, Target>> knobs {};
    };

    // Names that were only there to tell patterns apart
    juce::String readName (const juce::var& item)
    {
        const auto name = item["name"].toString(), stem = name.trimCharactersAtEnd ("0123456789").trimEnd();
        return stem == "Pattern" || stem == "Beat" || stem == "Melody" ? juce::String() : name;
    }

    Song readSong (const juce::var& root, MixerSettings& mixer, double bpm, int format, int numSynths)
    {
        using Kind = Pattern::Kind;
        Song song;
        const OldSong old { root, song };
        const auto hadLanes = format < 7 || format == 8;
        if (format < 7)
        {
            old.want (Kind::drums, 0, "Drums 1");
            for (int i = 0; i < numSynths; ++i)
                old.want (Kind::notes, i, "Synth " + juce::String (i + 1));
        }

        const auto& trackList = root[format == 8 ? "channels" : "tracks"];
        std::vector<std::uint32_t> ids;                   // by place in the file, as damaged ones are left out
        for (int i = 0; i < trackList.size() && format >= 7; ++i)
        {
            const auto& item = trackList[i];
            const auto kind = std::find_if (kindKeys.begin(), kindKeys.end(), [&] (const char* k) { return item["kind"].toString() == k; });
            ids.push_back (0);
            if (kind == kindKeys.end())
                continue;
            Track t;
            t.kind = (Kind) std::distance (kindKeys.begin(), kind);
            t.slot = whole (item["slot"], 0, 0, maxAutomation - 1);
            const auto free = song.getFreeSlot (t.kind);
            constexpr std::array<int, 4> most { maxDrums, maxSynths, maxAudio, maxAutomation };
            const auto isShared = t.kind == Kind::audio && song.findSlot (t.kind, t.slot) != nullptr;       // for takes that overlap
            if (free < 0 && ! isShared)
                continue;
            if (t.slot >= most[(size_t) t.kind] || (song.findSlot (t.kind, t.slot) != nullptr && ! isShared))
                t.slot = free;
            t.name = item["name"].toString();
            t.off = (bool) item["off"];
            t.swing = t.kind == Kind::drums ? whole (item["swing"], 0, 0, 100) : 0;
            ids.back() = t.id;
            song.tracks.push_back (t);
        }
        const auto trackAt = [&] (const juce::var& index, Kind kind) -> std::uint32_t
        {
            const auto i = whole (index, -1, -1, 1 << 20);
            const auto* t = i >= 0 && i < (int) ids.size() ? song.findTrack (ids[(size_t) i]) : nullptr;
            return t != nullptr && t->kind == kind ? t->id : 0;
        };

        // What each pattern in the file plays on which track. In format 8 that could be many, and otherwise it's one.
        struct Content { std::uint32_t track; Pattern pattern; };
        std::vector<std::vector<Content>> contents;
        const auto readHits = [] (Pattern& p, const juce::var& steps)
        {
            for (int pad = 0; pad < juce::jmin (numPads, steps.size()); ++pad)
                readSteps (p, pad, steps[pad].toString());
        };
        const auto readNotes = [] (Pattern& p, const juce::var& notes)
        {
            for (int n = 0; n < notes.size(); ++n)
            {
                auto& note = p.notes.emplace_back();
                note.pitch = whole (itemOf (notes[n], 0), 60, 0, Note::maxPitch);
                note.start = whole (itemOf (notes[n], 1), 0, 0, p.getSteps() - 1);
                note.length = whole (itemOf (notes[n], 2), 1, 1, p.getSteps() - note.start);
                note.volume = whole (itemOf (notes[n], 3), 80, 1, 100);
                note.by = (Note::By) whole (itemOf (notes[n], 4), 0, 0, 3);
            }
        };

        const auto& patterns = root["patterns"];
        for (int i = 0; i < patterns.size(); ++i)
        {
            const auto& item = patterns[i];
            auto& to = contents.emplace_back();
            const auto bars = whole (item["bars"], 4, 1, Pattern::maxBars);

            if (item["kind"].toString() == "music")
            {
                for (int n = 0; n < item["parts"].size(); ++n)
                {
                    const auto& part = item["parts"][n];
                    for (const auto kind : { Kind::drums, Kind::notes })
                        if (const auto track = trackAt (part["channel"], kind); track != 0)
                        {
                            Pattern p;
                            p.kind = kind;
                            p.name = readName (item);
                            p.bars = kind == Kind::drums ? 1 : bars;
                            kind == Kind::drums ? readHits (p, part["steps"]) : readNotes (p, part["notes"]);
                            if (! p.isEmpty())
                                to.push_back ({ track, std::move (p) });
                        }
                }
                continue;
            }

            Pattern p;
            p.name = readName (item);
            for (size_t k = 0; k < kindKeys.size(); ++k)
                if (item["kind"].toString() == kindKeys[k])
                    p.kind = (Kind) k;

            if (p.kind == Kind::drums)
            {
                p.bars = whole (item["bars"], 1, 1, Pattern::maxBars);
                readHits (p, item["steps"]);
            }
            else if (p.kind == Kind::audio)
            {
                p.audio.path = item["file"].toString();
                p.audio.seconds = number (item, "seconds", 0.0, 0.0, longestClip);
                p.audio.skip = number (item, "skip", 0.0, 0.0, p.audio.seconds);
                p.audio.gainDb = number (item, "gainDb", 0.0, AudioFile::minGainDb, AudioFile::maxGainDb);
                p.audio.side = whole (item["side"], 0, 0, 2);
                p.audio.tempo = number (item, "tempo", bpm, 0.0, 10000.0);        // before format 10, in time with the song as it was saved
                p.audio.firstSkip = number (item, "firstSkip", p.audio.skip, 0.0, p.audio.seconds);
                p.audio.stretch = number (item, "stretch", 1.0, 0.001, 1000.0);
                if (item["stretch"].isVoid() && p.audio.tempo > 0.0)          // before format 11 stretching changed the tempo it was locked to
                {
                    p.audio.stretch = p.audio.tempo / bpm;
                    p.audio.tempo = bpm;
                }
                p.audio.clean = number (item, "clean", 0.0, 0.0, 1.0);
                p.audio.noiseFrom = number (item, "noiseFrom", 0.0, 0.0, p.audio.seconds);
                p.audio.noiseTo = number (item, "noiseTo", 0.0, 0.0, p.audio.seconds);
                p.audio.pitch = number (item, "pitch", 0.0, -AudioFile::maxPitch, AudioFile::maxPitch);
                p.audio.tape = (bool) item["tape"];
                p.audio.backwards = (bool) item["backwards"];
                p.audio.fadeIn = number (item, "fadeIn", 0.0, 0.0, AudioFile::maxFade);
                p.audio.fadeOut = number (item, "fadeOut", 0.0, 0.0, AudioFile::maxFade);
                p.audio.shape = SoundShape::fromVar (item["shape"]);
                if (const auto channel = tracks::fromKey (item["channel"].toString()); channel >= 0 && tracks::canTakeAudio (channel))
                    p.audio.channel = channel;
            }
            else
                p.bars = bars;

            if (p.kind == Kind::automation)
            {
                p.target = readTarget (item["target"], mixer);
                p.curve.smooth = ! item["smooth"].isBool() || (bool) item["smooth"];
                std::vector<LfoShape::Point> points;
                for (int n = 0; n < juce::jmin ((int) LfoShape::maxPoints, item["points"].size()); ++n)
                {
                    const auto place = [&] (int which, double low) { const auto v = itemOf (item["points"][n], which); return v.isDouble() || v.isInt() ? (float) juce::jlimit (low, 1.0, (double) v) : (float) low; };
                    points.push_back ({ place (0, points.empty() ? 0.0 : (double) points.back().x), place (1, 0.0) });
                }
                if (points.size() >= 2)
                {
                    points.front().x = 0.0f;
                    points.back().x = 1.0f;
                    p.curve.points = std::move (points);
                }
            }
            if (p.kind == Kind::notes)
                readNotes (p, item["notes"]);

            const auto track = format < 7 ? old.getTrack (p, item) : format > 8 ? 0u
                             : format == 8 && p.kind == Kind::automation ? old.getKnobTrack (p) : trackAt (item[format == 8 ? "channel" : "track"], p.kind);
            to.push_back ({ track, std::move (p) });
        }

        constexpr int lastStep = Song::maxBars * stepsPerBar;
        const auto& clips = root["clips"];
        std::vector<int> lanes;                           // for each clip in the song
        std::set<const Content*> placed;
        for (int i = 0; i < clips.size(); ++i)
        {
            const auto index = whole (itemOf (clips[i], 0), -1, -1, 1 << 20), line = whole (itemOf (clips[i], 1), 0, 0, 1 << 20);
            if (index < 0 || index >= (int) contents.size())
                continue;
            for (const auto& c : contents[(size_t) index])
            {
                const auto track = hadLanes ? c.track : trackAt (line, c.pattern.kind);
                if (track == 0)
                    continue;
                if (placed.insert (&c).second)
                    song.patterns.push_back (c.pattern);
                Clip clip;
                clip.pattern = c.pattern.id;
                clip.track = track;
                clip.start = whole (itemOf (clips[i], 2), 0, 0, lastStep - 1);
                clip.length = whole (itemOf (clips[i], 3), stepsPerBar, 1, lastStep - clip.start);
                clip.offset = whole (itemOf (clips[i], 4), 0, 0, (1 << 20) - 1) % c.pattern.getSteps();
                clip.muted = whole (itemOf (clips[i], 5), 0, 0, 1) != 0;
                if (const auto from = itemOf (clips[i], 6), to = itemOf (clips[i], 7); c.pattern.kind == Kind::audio && from.isDouble() && to.isDouble())
                {
                    clip.trimStart = juce::jlimit (0.0, 0.99, (double) from);
                    clip.trimEnd = juce::jlimit (0.0, 0.99, (double) to);
                }
                song.clips.push_back (clip);
                lanes.push_back (line);
            }
        }

        if (hadLanes)
            for (auto& t : song.tracks)
            {
                std::set<int> on;
                auto anyHeard = false;
                for (size_t i = 0; i < song.clips.size(); ++i)
                    if (song.clips[i].track == t.id)
                    {
                        on.insert (lanes[i]);
                        anyHeard = anyHeard || old.isHeard (lanes[i]);
                    }
                if (on.size() == 1 && format < 7)
                    if (const auto name = old.getLane (*on.begin())["name"].toString(); name.isNotEmpty() && ! name.startsWith ("Track "))
                        t.name = name;

                // A silent lane made no sound. If that's all this track has, muting the track says so best.
                if (! anyHeard && ! on.empty())
                    t.kind == Kind::automation ? t.off = true : mixer.tracks[(size_t) tracks::getChannel (t)].mute = true;
                else
                    for (size_t i = 0; i < song.clips.size(); ++i)
                        if (song.clips[i].track == t.id && ! old.isHeard (lanes[i]))
                            song.clips[i].muted = true;
            }

        // Clips nobody hears must not hide the ones they do, and patterns that were never on the playlist go there now. Both wait after the
        // end, muted, unless there was no song yet: then what was being worked on starts it.
        const auto wait = [&song, end = (song.getEnd (true) + stepsPerBar - 1) / stepsPerBar * stepsPerBar] (Clip& clip)
        {
            clip.length = juce::jmin (clip.length, lastStep);
            clip.start = juce::jmin (end, lastStep - clip.length);
            for (const auto& c : song.clips)
                if (c.id != clip.id && c.track == clip.track && c.start >= end)
                    clip.start = juce::jmin (juce::jmax (clip.start, c.getEnd()), lastStep - clip.length);
        };
        if (hadLanes)
            for (auto& c : song.clips)
                if (c.muted && std::any_of (song.clips.begin(), song.clips.end(), [&] (const Clip& o) { return o.id != c.id && o.track == c.track && o.start < c.getEnd() && o.getEnd() > c.start; }))
                    wait (c);
        const auto noSong = song.clips.empty();
        for (const auto& all : contents)
        {
            const auto starts = noSong && song.clips.empty();
            for (const auto& c : all)
            {
                if (placed.contains (&c) || c.track == 0 || ((c.pattern.kind == Kind::drums || c.pattern.kind == Kind::notes) && c.pattern.isEmpty()))
                    continue;
                Clip clip;
                clip.pattern = c.pattern.id;
                clip.track = c.track;
                clip.length = c.pattern.getLength (bpm);
                if (! (format == 8 ? starts : noSong && song.findClipNear (c.track, 0, 1) == nullptr))
                {
                    clip.muted = true;
                    wait (clip);
                }
                song.patterns.push_back (c.pattern);
                song.clips.push_back (clip);
            }
        }
        song.tidy();

        const auto& sections = root["sections"];
        for (int i = 0; i < sections.size(); ++i)
            song.sections.push_back ({ sections[i]["name"].toString(), whole (sections[i]["bar"], 0, 0, Song::maxBars - 1) });
        std::stable_sort (song.sections.begin(), song.sections.end(), [] (const Section& a, const Section& b) { return a.bar < b.bar; });

        song.keyRoot = whole (root["keyRoot"], 0, 0, 11);
        song.keyMinor = ! root["keyMinor"].isBool() || (bool) root["keyMinor"];
        song.keyMoved = whole (root["keyMoved"], 0, -11, 11);

        if (format < 7)
        {
            const auto rank = [] (const Track& t) { return std::pair ((int) t.kind, t.slot); };
            std::stable_sort (song.tracks.begin(), song.tracks.end(), [&] (const Track& a, const Track& b) { return rank (a) < rank (b); });
        }
        return song;
    }

    juce::var writeMixer (const MixerSettings& mixer)
    {
        juce::Array<juce::var> list;
        for (size_t t = 0; t < mixer.tracks.size(); ++t)
        {
            const auto& track = mixer.tracks[t];
            if (track == TrackSettings())
                continue;
            auto* item = new juce::DynamicObject();
            item->setProperty ("track", tracks::getKey ((int) t));
            item->setProperty ("gainDb", track.gainDb);
            item->setProperty ("pan", track.pan);
            item->setProperty ("sendA", track.sendDb[0]);
            item->setProperty ("sendB", track.sendDb[1]);
            if (track.duck > 0.0)
                item->setProperty ("duck", track.duck);
            item->setProperty ("mute", track.mute);
            item->setProperty ("solo", track.solo);

            item->setProperty ("effects", effectsToVar (track.effects));
            list.add (juce::var (item));
        }
        return list;
    }

    MixerSettings readMixer (const juce::var& list)
    {
        MixerSettings mixer;

        for (int n = 0; n < list.size(); ++n)
        {
            const auto& item = list[n];
            const auto channel = findChannel (item["track"].toString());
            if (channel < 0)
                continue;

            auto& track = mixer.tracks[(size_t) channel];
            track.gainDb = number (item, "gainDb", 0.0, TrackSettings::minDb, TrackSettings::maxDb);
            track.pan = number (item, "pan", 0.0, -1.0, 1.0);
            track.sendDb = { number (item, "sendA", TrackSettings::minDb, TrackSettings::minDb, TrackSettings::maxDb),
                             number (item, "sendB", TrackSettings::minDb, TrackSettings::minDb, TrackSettings::maxDb) };
            track.duck = tracks::canDuck (channel) ? number (item, "duck", 0.0, 0.0, 1.0) : 0.0;
            track.mute = (bool) item["mute"];
            track.solo = (bool) item["solo"];
            track.effects = effectsFromVar (item["effects"]);
        }
        return mixer;
    }
}

namespace
{
    // What an effect is goes under "type", so a knob of that name needs another one
    const char* getSavedKey (const char* key)    { return juce::StringRef (key) == juce::StringRef ("type") ? "typeKnob" : key; }

    // Before format 14 the knob was written over it. The effect can still be told by the rest of its knobs.
    std::optional<EffectType> findOverwritten (const juce::var& effect)
    {
        if (effect["type"].isString() || effect["type"].isVoid())
            return {};
        for (const auto type : { EffectType::distortion, EffectType::filter })
            if (const auto& params = EffectInfo::get (type).params; std::all_of (params.begin(), params.end(), [&] (const EffectParam& p) { return effect.hasProperty (p.key); }))
                return type;
        return {};
    }
}

juce::var effectsToVar (const std::vector<EffectSettings>& list)
{
    juce::Array<juce::var> effects;
    for (const auto& e : list)
    {
        const auto& info = EffectInfo::get (e.type);
        auto* effect = new juce::DynamicObject();
        effect->setProperty ("type", info.key);
        effect->setProperty ("on", e.on);
        for (size_t i = 0; i < info.params.size(); ++i)
            effect->setProperty (getSavedKey (info.params[i].key), (double) e.values[i]);
        if (e.type == EffectType::shaper)
            effect->setProperty ("shapers", e.rack.get().toVar());
        if (e.text.isNotEmpty())
            effect->setProperty ("text", e.text);
        effects.add (juce::var (effect));
    }
    return effects;
}

std::vector<EffectSettings> effectsFromVar (const juce::var& effects)
{
    std::vector<EffectSettings> list;
    for (int i = 0; i < juce::jmin (tracks::maxEffects, effects.size()); ++i)
    {
        const auto lost = findOverwritten (effects[i]);
        if (const auto type = lost ? lost : EffectInfo::fromKey (effects[i]["type"].toString()))
        {
            EffectSettings effect (*type);
            effect.on = ! effects[i]["on"].isBool() || (bool) effects[i]["on"];
            const auto& params = EffectInfo::get (*type).params;
            for (size_t p = 0; p < params.size(); ++p)
                effect.values[p] = (float) number (effects[i], lost ? params[p].key : getSavedKey (params[p].key), params[p].initial, params[p].low, params[p].high);
            if (*type == EffectType::shaper && effects[i]["shapers"].isArray())
                effect.rack.set (ShaperSettings::fromVar (effects[i]["shapers"]));
            effect.text = effects[i]["text"].toString().substring (0, 200);
            list.push_back (effect);
        }
    }
    return list;
}

const std::array<const char*, numPads> Project::padNames { "Kick", "Snare", "Clap", "Hat", "Open hat", "Perc" };

Project::Pads Project::defaultPads()
{
    Pads pads;
    pads[3].cutGroup = pads[4].cutGroup = 1;   // a closed hat cuts off an open one
    return pads;
}

std::array<Project::Pads, maxDrums> Project::defaultKits()
{
    std::array<Pads, maxDrums> kits;
    kits.fill (defaultPads());
    return kits;
}

std::vector<SynthPatch> Project::starterSynths()
{
    return { SynthPatch::factory ("Rent Money"), SynthPatch::factory ("Broke Choir"), SynthPatch::factory ("Final Notice") };
}

Project Project::fresh()
{
    Project p;
    p.song = {};
    p.synths.clear();
    p.addTrack (Pattern::Kind::drums);
    p.addTrack (Pattern::Kind::notes);
    return p;
}

juce::String Project::getTrackName (int channel) const
{
    if (channel >= tracks::firstSend)
        return channel == tracks::master ? "Master" : channel == tracks::firstSend ? "Send A" : "Send B";

    // With one drum machine there's no need to say whose kick it is
    if (tracks::isPad (channel))
    {
        const juce::String pad (padNames[(size_t) (channel % numPads)]);
        const auto machines = std::count_if (song.tracks.begin(), song.tracks.end(), [] (const Track& t) { return t.kind == Pattern::Kind::drums; });
        return machines < 2 ? pad : getTrackName (tracks::getMachine (channel)) + " " + pad.toLowerCase();
    }

    for (const auto& t : song.tracks)
        if (tracks::getChannel (t) == channel)
            return t.name;
    return "Unused";
}

MixerSettings Project::getPlayedMixer() const
{
    auto played = mixer;
    for (size_t i = 0; i < juce::jmin (synths.size(), (size_t) maxSynths); ++i)
    {
        auto own = synths[i].effects;
        for (auto& e : own)
            e.on = e.on && synths[i].effectsOn;
        auto& all = played.tracks[(size_t) tracks::firstSynth + i].effects;
        all.insert (all.begin(), own.begin(), own.end());
    }
    return played;
}

Track* Project::addTrack (Pattern::Kind kind, const juce::String& name, const SynthPatch& patch, int start, int length)
{
    auto* track = song.addTrack (kind, name);
    if (track == nullptr)
        return nullptr;

    const auto slot = (size_t) track->slot;
    if (kind == Pattern::Kind::automation)
        return track;
    if (kind == Pattern::Kind::drums)
        kits[slot] = defaultPads();
    if (kind == Pattern::Kind::notes)
    {
        synths.resize (juce::jmax (synths.size(), slot + 1));
        synths[slot] = patch;
        synths[slot].label.clear();
        synths[slot].renewEffects();
    }
    song.addClip (track->id, start, length);
    return track;
}

void Project::removeAutomation (const std::function<bool (const Target&)>& isGone)
{
    std::set<std::uint32_t> moved;
    std::erase_if (song.clips, [&] (const Clip& c)
    {
        const auto* p = song.find (c.pattern);
        return p != nullptr && p->kind == Pattern::Kind::automation && isGone (p->target) && (moved.insert (c.track), true);
    });
    for (const auto t : moved)
        if (std::none_of (song.clips.begin(), song.clips.end(), [t] (const Clip& c) { return c.track == t; }))
            song.removeTrack (t);
}

int Project::addSend (std::optional<EffectType> type)
{
    const auto free = std::find (mixer.sends.begin(), mixer.sends.end(), false);
    if (free == mixer.sends.end())
        return -1;

    *free = true;
    const auto channel = tracks::firstSend + (int) (free - mixer.sends.begin());
    auto& strip = mixer.tracks[(size_t) channel] = {};
    if (type)
    {
        // Only the effect comes out of it, as the sound itself is already on its own track
        auto& e = strip.effects.emplace_back (*type);
        if (const auto mix = EffectInfo::get (*type).mixParam; mix >= 0)
            e.values[(size_t) mix] = 100.0f;
    }
    return channel;
}

void Project::removeSend (int channel)
{
    const auto send = (size_t) (channel - tracks::firstSend);
    const auto& effects = mixer.tracks[(size_t) channel].effects;
    removeAutomation ([&] (const Target& t)
    {
        using What = Target::What;
        if (t.what == What::effect)
            return std::any_of (effects.begin(), effects.end(), [&] (const EffectSettings& e) { return e.id == t.effect; });
        return t.what == (send == 0 ? What::sendA : What::sendB) || ((t.what == What::volume || t.what == What::pan) && t.index == channel);
    });
    for (auto& t : mixer.tracks)
        t.sendDb[send] = TrackSettings::minDb;
    mixer.tracks[(size_t) channel] = {};
    mixer.sends[send] = false;
}

const Track* Project::duplicateTrack (std::uint32_t id, bool withClips)
{
    using Kind = Pattern::Kind;
    using What = Target::What;
    const auto* found = song.findTrack (id);
    if (found == nullptr || found->kind == Kind::automation)
        return nullptr;
    const auto from = *found;
    const auto* added = song.addTrack (from.kind, song.getCopyName (from.name));
    if (added == nullptr)
        return nullptr;
    const auto to = *added;

    // Under it, and under any other lines of the same recordings
    song.tracks.pop_back();
    auto under = song.tracks.begin();
    for (auto t = song.tracks.begin(); t != song.tracks.end(); ++t)
        if (t->kind == from.kind && t->slot == from.slot)
            under = t + 1;
    song.tracks.insert (under, to);

    if (from.kind == Kind::drums)
    {
        kits[(size_t) to.slot] = kits[(size_t) from.slot];
        song.findTrack (to.id)->swing = from.swing;
    }
    if (from.kind == Kind::notes)
    {
        const auto patch = (size_t) from.slot < synths.size() ? synths[(size_t) from.slot] : SynthPatch();
        synths.resize (juce::jmax (synths.size(), (size_t) to.slot + 1));
        synths[(size_t) to.slot] = patch;
        synths[(size_t) to.slot].label.clear();
        synths[(size_t) to.slot].renewEffects();
    }

    // Its place on the mixer, and each drum's. Effects are told apart by their ids, so the copies need their own.
    std::map<int, int> channels { { tracks::getChannel (from), tracks::getChannel (to) } };
    if (from.kind == Kind::drums)
        for (int pad = 0; pad < numPads; ++pad)
            channels[tracks::getPad (from.slot, pad)] = tracks::getPad (to.slot, pad);
    std::map<std::uint32_t, std::uint32_t> effects;
    for (const auto& [old, now] : channels)
    {
        auto& strip = mixer.tracks[(size_t) now] = mixer.tracks[(size_t) old];
        for (auto& e : strip.effects)
            e.id = effects[e.id] = EffectSettings::newId();
    }
    if (! withClips)
        return song.findTrack (to.id);

    const auto copyClips = [this] (std::uint32_t source, std::uint32_t onto, const std::function<bool (Pattern&)>& change)
    {
        for (const auto& clip : std::vector<Clip> (song.clips))
        {
            const auto* pattern = clip.track == source ? song.find (clip.pattern) : nullptr;
            if (pattern == nullptr)
                continue;
            auto copy = *pattern;
            if (! change (copy))
                continue;
            copy.id = Note::newId();
            for (auto& n : copy.notes)
                n.id = Note::newId();
            auto placed = clip;
            placed.id = Note::newId();
            placed.pattern = copy.id;
            placed.track = onto;
            song.patterns.push_back (std::move (copy));
            song.clips.push_back (placed);
        }
    };
    copyClips (from.id, to.id, [&] (Pattern& p)
    {
        if (p.audio.channel == tracks::getChannel (from))      // sent to where it was going anyway
            p.audio.channel = -1;
        return true;
    });

    // Knobs that move have to move on the copy as well, or it wouldn't sound the same
    const auto retarget = [&] (Target& t)
    {
        if (t.what == What::synth)
        {
            if (from.kind != Kind::notes || t.index != from.slot)
                return false;
            t.index = to.slot;
            return true;
        }
        if (t.what == What::effect)
        {
            const auto effect = effects.find (t.effect);
            if (effect == effects.end())
                return false;
            t.effect = effect->second;
            if (const auto channel = channels.find (t.index); channel != channels.end())
                t.index = channel->second;
            return true;
        }
        const auto channel = channels.find (t.index);
        if (t.what == What::none || channel == channels.end())
            return false;
        t.index = channel->second;
        return true;
    };
    for (const auto& mover : std::vector<Track> (song.tracks))
    {
        const auto moves = [&] (const Clip& c)
        {
            const auto* p = c.track == mover.id ? song.find (c.pattern) : nullptr;
            auto target = p != nullptr ? p->target : Target();
            return p != nullptr && retarget (target);
        };
        if (mover.kind != Kind::automation || std::none_of (song.clips.begin(), song.clips.end(), moves))
            continue;
        const auto name = mover.name.startsWith (from.name + " ") ? to.name + mover.name.substring (from.name.length()) : song.getCopyName (mover.name);
        auto* copy = song.addTrack (Kind::automation, name);
        if (copy == nullptr)
            break;
        copy->off = mover.off;
        copyClips (mover.id, copy->id, [&] (Pattern& p)
        {
            if (! retarget (p.target))
                return false;
            if (p.name == mover.name)
                p.name = name;
            return true;
        });
    }
    return song.findTrack (to.id);
}

void Project::removeTrack (std::uint32_t id)
{
    const auto* found = song.findTrack (id);
    if (found == nullptr)
        return;

    const auto track = *found;
    if (std::count_if (song.tracks.begin(), song.tracks.end(), [&] (const Track& t) { return t.kind == track.kind && t.slot == track.slot; }) > 1)
        return song.removeTrack (id);                     // another line still uses its place on the mixer

    const auto slot = (size_t) track.slot;
    std::vector<int> channels;
    if (track.kind != Pattern::Kind::automation)
        channels.push_back (tracks::getChannel (track));
    if (track.kind == Pattern::Kind::drums)
        for (int pad = 0; pad < numPads; ++pad)
            channels.push_back (tracks::getPad (track.slot, pad));

    // Automation of something that's gone goes with it
    const auto isGone = [&] (const Target& t)
    {
        if (t.what == Target::What::none)
            return false;
        if (t.what == Target::What::synth)
            return track.kind == Pattern::Kind::notes && t.index == track.slot;
        return std::any_of (channels.begin(), channels.end(), [&] (int c)
        {
            const auto& effects = mixer.tracks[(size_t) c].effects;
            return t.what != Target::What::effect ? t.index == c : std::any_of (effects.begin(), effects.end(), [&] (const EffectSettings& e) { return e.id == t.effect; });
        });
    };
    removeAutomation (isGone);
    song.removeTrack (id);

    for (const auto c : channels)
        mixer.tracks[(size_t) c] = {};
    if (track.kind == Pattern::Kind::drums)
        kits[slot] = defaultPads();
    if (track.kind == Pattern::Kind::notes && slot < synths.size())
        synths[slot] = {};
}

juce::String Project::toJson() const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("app", "Deadbeat");
    root->setProperty ("format", formatVersion);
    root->setProperty ("bpm", bpm);
    root->setProperty ("metronome", metronome);

    juce::Array<juce::var> list;
    for (const auto& kit : kits)
    {
        juce::Array<juce::var> padList;
        for (const auto& pad : kit)
        {
            auto* item = new juce::DynamicObject();
            item->setProperty ("sample", pad.path);
            item->setProperty ("start", pad.start);
            item->setProperty ("end", pad.end);
            item->setProperty ("pitch", pad.pitch);
            item->setProperty ("fadeMs", pad.fadeMs);
            item->setProperty ("gainDb", pad.gainDb);
            item->setProperty ("reverse", pad.reverse);
            item->setProperty ("cutsItself", pad.cutsItself);
            item->setProperty ("cutGroup", pad.cutGroup);
            if (pad.shape != SoundShape())
                item->setProperty ("shape", pad.shape.toVar());
            padList.add (juce::var (item));
        }
        list.add (padList);
    }
    root->setProperty ("kits", list);
    root->setProperty ("mixer", writeMixer (mixer));
    root->setProperty ("sends", juce::Array<juce::var> { mixer.sends[0], mixer.sends[1] });
    root->setProperty ("song", writeSong (song, mixer));

    juce::Array<juce::var> patches;
    for (const auto& s : synths)
        patches.add (s.toVar());
    root->setProperty ("synths", patches);
    return juce::JSON::toString (juce::var (root));
}

juce::Result Project::fromJson (const juce::String& text, Project& project)
{
    juce::var root;

    if (juce::JSON::parse (text, root).failed() || root["app"].toString() != "Deadbeat")
        return juce::Result::fail ("This isn't a Deadbeat project, or the file is damaged.");

    if ((int) root["format"] > formatVersion)
        return juce::Result::fail ("This project was saved by a newer version of Deadbeat.");

    const Project defaults;
    Project loaded;
    loaded.bpm = number (root, "bpm", defaults.bpm, minBpm, maxBpm);
    loaded.metronome = root["metronome"].isBool() ? (bool) root["metronome"] : defaults.metronome;

    // Before format 7 there was one drum machine
    const auto format = (int) root["format"];
    const auto bundledDrums = SampleLibrary::findBundledFolder();
    for (int n = 0; n < maxDrums * numPads; ++n)
    {
        const auto machine = n / numPads, i = n % numPads;
        const auto& item = format >= 7 ? itemOf (itemOf (root["kits"], machine), i) : machine == 0 ? itemOf (root["pads"], i) : juce::var();
        if (! item.isObject())
            continue;
        auto& pad = loaded.kits[(size_t) machine][(size_t) i];
        pad.path = SampleLibrary::findMoved (item["sample"].toString(), bundledDrums);
        pad.start = number (item, "start", 0.0, 0.0, 1.0 - PadSettings::shortest);
        pad.end = number (item, "end", 1.0, pad.start + PadSettings::shortest, 1.0);
        pad.pitch = number (item, "pitch", 0.0, -PadSettings::maxPitch, PadSettings::maxPitch);
        pad.fadeMs = number (item, "fadeMs", 0.0, 0.0, PadSettings::maxFadeMs);
        pad.gainDb = number (item, "gainDb", 0.0, PadSettings::minGainDb, PadSettings::maxGainDb);
        pad.reverse = (bool) item["reverse"];
        pad.cutsItself = ! item["cutsItself"].isBool() || (bool) item["cutsItself"];
        pad.cutGroup = (int) number (item, "cutGroup", pad.cutGroup, 0, PadSettings::maxCutGroup);
        pad.shape = SoundShape::fromVar (item["shape"]);
    }

    loaded.mixer = readMixer (root["mixer"]);

    // Before format 3 the master volume was the only mixer setting
    if ((int) root["format"] < 3)
        loaded.mixer.tracks[tracks::master].gainDb = number (root, "masterDb", 0.0, TrackSettings::minDb, TrackSettings::maxDb);

    // Before format 5 every synth was the same plain tone, so those projects get the starting sounds
    const auto numSynths = format < 5 ? (int) loaded.synths.size() : juce::jlimit (format < 7 ? 1 : 0, maxSynths, root["synths"].size());
    loaded.synths.resize ((size_t) numSynths);
    for (int i = 0; i < juce::jmin (numSynths, root["synths"].size()); ++i)
        loaded.synths[(size_t) i] = SynthPatch::fromVar (root["synths"][i]);

    if (format >= 4)
        loaded.song = readSong (root["song"], loaded.mixer, loaded.bpm, format, numSynths);
    else
    {
        // Before format 4 there was one drum pattern, repeated for the whole song
        const auto track = loaded.song.tracks.front();
        auto& drums = loaded.song.add (track);
        for (int i = 0; i < juce::jmin (numPads, root["pads"].size()); ++i)
            readSteps (drums, i, root["pads"][i]["steps"].toString());
        loaded.song.place (drums.id, track.id, 0, stepsPerBar * whole (root["bars"], Song::barsWhenEmpty, 1, Song::maxBars));
    }

    // Every synth track needs a synth that's there, and used to keep its name with its sound
    for (auto& t : loaded.song.tracks)
        if (t.kind == Pattern::Kind::notes)
        {
            if (t.slot >= (int) loaded.synths.size())
                loaded.synths.resize ((size_t) t.slot + 1);
            if (auto& label = loaded.synths[(size_t) t.slot].label; label.isNotEmpty())
                t.name = std::exchange (label, {});
        }

    // Every project used to have two sends. They only stay if they were used.
    for (size_t i = 0; i < loaded.mixer.sends.size(); ++i)
    {
        auto& strip = loaded.mixer.tracks[tracks::firstSend + i];
        auto exists = (bool) itemOf (root["sends"], (int) i);
        for (const auto& t : loaded.mixer.tracks)
            exists = exists || t.sendDb[i] > TrackSettings::minDb;
        for (const auto& p : loaded.song.patterns)
            exists = exists || (p.kind == Pattern::Kind::automation
                                && (p.target.what == (i == 0 ? Target::What::sendA : Target::What::sendB)
                                    || (p.target.what != Target::What::none && p.target.what != Target::What::synth && p.target.index == tracks::firstSend + (int) i)));
        if (! root["sends"].isArray() && ! exists)
        {
            // Not used, but worth keeping if it's been changed from the reverb or delay it came with
            const auto came = i == 0 ? EffectSettings (EffectType::reverb, { { 6, 100.0f } }) : EffectSettings (EffectType::delay, { { 4, 100.0f } });
            auto rest = strip;
            rest.effects.clear();
            exists = rest != TrackSettings() || strip.effects.size() > 1 || (strip.effects.size() == 1 && (strip.effects[0].type != came.type || ! strip.effects[0].on || strip.effects[0].values != came.values));
        }
        loaded.mixer.sends[i] = exists;
        if (! exists)
            strip = {};
    }

    project = loaded;
    return juce::Result::ok();
}

juce::Result Project::save (const juce::File& file) const
{
    // Writes a temporary file and swaps it in, so a crash mid-save can't destroy the old version
    return file.replaceWithText (toJson()) ? juce::Result::ok()
                                           : juce::Result::fail ("Couldn't write to " + file.getFullPathName());
}

juce::Result Project::load (const juce::File& file, Project& project)
{
    if (! file.existsAsFile())
        return juce::Result::fail (file.getFullPathName() + " doesn't exist.");

    return fromJson (file.loadFileAsString(), project);
}

} // namespace deadbeat
