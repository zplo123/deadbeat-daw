#include "Doer.h"
#include "engine/DrumPatterns.h"
#include "engine/Writer.h"
#include <map>
#include <set>

namespace deadbeat::assistant
{

using Kind = Pattern::Kind;
using juce::String;

namespace
{
    bool has (const String& words, const char* any)
    {
        const auto all = juce::StringArray::fromTokens (words, " -", "");
        for (const auto& w : juce::StringArray::fromTokens (String (any), "|", ""))
            if (w.containsChar (' ') ? words.contains (w) : all.contains (w))
                return true;
        return false;
    }

    // Letters that have to change to get from one to the other. Two swapped count once.
    int distance (const String& a, const String& b)
    {
        std::vector<int> before, last ((size_t) b.length() + 1), now (last.size());
        for (size_t j = 0; j < last.size(); ++j)
            last[j] = (int) j;
        for (int i = 1; i <= a.length(); ++i)
        {
            now[0] = i;
            for (int j = 1; j <= b.length(); ++j)
            {
                const auto same = a[i - 1] == b[j - 1];
                now[(size_t) j] = juce::jmin (last[(size_t) j] + 1, now[(size_t) j - 1] + 1, last[(size_t) j - 1] + (same ? 0 : 1));
                if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
                    now[(size_t) j] = juce::jmin (now[(size_t) j], before[(size_t) j - 2] + 1);
            }
            before = last;
            std::swap (last, now);
        }
        return last.back();
    }

    String text (const std::string& s)    { return String::fromUTF8 (s.c_str(), (int) s.size()).trim().toLowerCase(); }
    String percent (double v)             { return String (juce::roundToInt (v)) + "%"; }

    // The best of a list, or nothing if none is close
    template <typename T>
    const T* closest (const String& words, const std::vector<std::pair<const char*, T>>& all, double least = 0.72)
    {
        const T* best = nullptr;
        for (const auto& [name, what] : all)
            if (const auto a = Doer::alike (words, name); a > least)
            {
                least = a;
                best = &what;
            }
        return best;
    }
}

double Doer::alike (const String& first, const String& second)
{
    const auto a = first.trim().toLowerCase().removeCharacters (" -'"), b = second.trim().toLowerCase().removeCharacters (" -'");
    if (a.isEmpty() || b.isEmpty())
        return 0.0;
    if (a == b)
        return 1.0;
    const auto most = juce::jmax (a.length(), b.length()), wrong = distance (a.substring (0, 40), b.substring (0, 40));
    return most < 4 ? 0.0 : 1.0 - (double) wrong / most;
}

//==============================================================================
std::optional<double> Doer::findNumber (const std::string& words)
{
    const auto t = text (words);
    if (t.isEmpty())
        return {};
    if (has (t, "half|halfway"))                              return 50.0;
    if (has (t, "max|maximum|full|all the way|hundred"))      return 100.0;
    if (has (t, "min|minimum|zero|nothing|none|off"))         return 0.0;
    const auto digits = t.indexOfAnyOf ("0123456789");
    if (digits >= 0)
    {
        const auto v = t.substring (digits).getDoubleValue();
        return t.substring (0, digits).contains ("-") || t.contains ("minus") ? -v : v;
    }
    constexpr std::array<const char*, 17> names { "", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen" };
    for (size_t i = 1; i < names.size(); ++i)
        if (has (t, names[i]))
            return (double) i;
    return {};
}

double Doer::getSize (const std::string& words)
{
    const auto t = text (words);
    if (has (t, "hair|tiny|touch|tad|slightly"))                                        return 0.35;
    if (has (t, "bit|little|lil|some"))                                                 return 0.6;
    if (has (t, "lot|way|much|ton|tons|loads|heaps|really|significantly|hard|super"))    return 2.0;
    return 1.0;
}

std::optional<std::pair<int, bool>> Doer::findKey (const std::string& words, bool minorNow)
{
    auto t = text (words).replace ("sharp", "#").replace ("flat", "b").removeCharacters (" ");
    if (t.isEmpty() || t[0] < 'a' || t[0] > 'g')
        return {};
    constexpr std::array<int, 7> notes { 9, 11, 0, 2, 4, 5, 7 };
    auto root = notes[(size_t) (t[0] - 'a')];
    t = t.substring (1);
    if (t.startsWith ("#"))
    {
        ++root;
        t = t.substring (1);
    }
    else if (t.startsWith ("b"))
    {
        --root;
        t = t.substring (1);
    }
    const auto isMinor = t.startsWith ("mi") || t == "m" ? true : t.startsWith ("ma") ? false : minorNow;
    return std::pair ((root + 12) % 12, isMinor);
}

std::optional<EffectType> Doer::findEffect (const std::string& words)
{
    using E = EffectType;
    static const std::vector<std::pair<const char*, E>> others {
        { "verb", E::reverb }, { "echo", E::delay }, { "dist", E::distortion }, { "fuzz", E::distortion }, { "overdrive", E::distortion }, { "saturation", E::saturator }, { "comp", E::compressor }, { "compression", E::compressor }, { "eq", E::eq }, { "equalizer", E::eq }, { "equaliser", E::eq },
        { "autotune", E::autoTune }, { "tune", E::autoTune }, { "pitch correction", E::autoTune }, { "bitcrush", E::bitcrusher }, { "bit crusher", E::bitcrusher }, { "low pass", E::filter }, { "lowpass", E::filter }, { "high pass", E::filter }, { "highpass", E::filter }, { "highpass filter", E::filter },
        { "comb", E::comb }, { "noise gate", E::gate }, { "shaper", E::shaper }, { "shaperbox", E::shaper }, { "ott", E::ott }, { "altar boy", E::altarBoy }, { "alter boy", E::altarBoy }, { "little altar boy", E::altarBoy }, { "ring modulator", E::ringMod }, { "autopan", E::autoPan }, { "panner", E::autoPan }, { "tonal balance", E::tonal }, { "balance", E::tonal },
        { "loudness", E::loudness }, { "loudness meter", E::loudness }, { "lufs meter", E::loudness }, { "ping pong delay", E::pingPong }, { "tilt", E::tilt }, { "transient shaper", E::transient }, { "clip", E::clipper }, { "impulse", E::convolver }, { "pitch", E::pitchShift }, { "nova", E::dynamicEq }, { "limit", E::limiter } };
    const auto t = text (words);
    if (t.isEmpty())
        return {};
    std::optional<E> best;
    auto least = 0.72;
    for (const auto& g : EffectGroup::all())
        for (const auto type : g.types)
            if (const auto a = alike (t, EffectInfo::get (type).name); a > least)
            {
                least = a;
                best = type;
            }
    if (least < 1.0)
        if (const auto* other = closest (t, others, least))
            return *other;
    return best;
}

int Doer::findBeat (const std::string& genre, juce::Random& dice, int except)
{
    static const std::vector<std::pair<const char*, const char*>> others { { "dnb", "drum and bass" }, { "d&b", "drum and bass" }, { "d & b", "drum and bass" }, { "garage", "uk garage" }, { "ukg", "uk garage" }, { "rap", "hip hop" }, { "hiphop", "hip hop" }, { "lofi", "lo-fi" }, { "r & b", "r&b" }, { "rnb", "r&b" }, { "riddim", "dubstep" }, { "brostep", "dubstep" }, { "afrobeat", "afrobeats" }, { "breakbeat", "breaks" }, { "deep house", "house" }, { "edm", "house" }, { "jersey", "jersey club" } };
    const auto t = text (genre);
    const auto& all = DrumChoice::all();
    std::vector<int> found;
    const auto look = [&] (const String& name)
    {
        auto best = 0.72;
        const DrumGenre* wanted = nullptr;
        for (const auto& g : DrumGenre::all())
            if (const auto a = juce::jmax (alike (name, g.name), String (g.name).toLowerCase().contains (name) && name.length() > 3 ? 0.9 : 0.0); a > best)
            {
                best = a;
                wanted = &g;
            }
        for (size_t i = 0; i < all.size(); ++i)
            if (wanted == all[i].genre && (int) i != except)
                found.push_back ((int) i);
    };
    if (t.isNotEmpty())
    {
        look (t);
        if (found.empty())
            if (const auto* other = closest (t, others, 0.7))
                look (*other);
        if (found.empty())
            return -1;
    }
    else
        for (size_t i = 0; i < all.size(); ++i)
            if ((int) i != except && (except < 0 || all[i].genre == all[(size_t) except].genre))
                found.push_back ((int) i);
    return found.empty() ? -1 : found[(size_t) dice.nextInt ((int) found.size())];
}

//==============================================================================
Place Doer::findPlace (const std::string& words, const Project& p, std::uint32_t chosen)
{
    auto t = text (words);
    const auto& all = p.song.tracks;
    const auto from = [] (const Track& track) { return Place { track.id, tracks::getChannel (track), -1 }; };
    if (has (t, "master|mix|everything|whole mix|all"))
        return { 0, tracks::master, -1 };
    if (t.isEmpty() || has (t, "it|this|that|them") || t == "track" || t == "channel")
    {
        const auto* now = p.song.findTrack (chosen);
        return now != nullptr ? from (*now) : Place {};
    }

    // By its name, or the name of its sound
    const Track* best = nullptr;
    auto least = 0.74;
    for (const auto& track : all)
        for (const auto& name : { track.name, track.kind == Kind::notes ? p.synths[(size_t) track.slot].name : String() })
            if (const auto a = alike (t, name) - (name == track.name ? 0.0 : 0.05); a > least && track.kind != Kind::automation)
            {
                least = a;
                best = &track;
            }
    if (best != nullptr)
        return from (*best);

    std::vector<const Track*> drums, synths, audio, any;
    for (const auto& track : all)
        if (track.kind != Kind::automation)
        {
            any.push_back (&track);
            (track.kind == Kind::drums ? drums : track.kind == Kind::notes ? synths : audio).push_back (&track);
        }

    // The one that was used last, when there are a few that would do
    const auto pick = [&] (const std::vector<const Track*>& list) -> Place
    {
        if (list.empty())
            return {};
        auto which = -1;
        constexpr std::array<const char*, 6> counted { "1|one|first", "2|two|second", "3|three|third", "4|four|fourth", "5|five|fifth", "6|six|sixth" };
        for (size_t i = 0; i < counted.size(); ++i)
            if (has (t, counted[i]))
                which = (int) i;
        if (has (t, "last"))
            which = (int) list.size() - 1;
        if (which >= (int) list.size())
            return {};
        if (which >= 0)
            return from (*list[(size_t) which]);
        for (const auto* track : list)
            if (track->id == chosen)
                return from (*track);
        return from (*list.front());
    };

    // One drum
    constexpr std::array<const char*, numPads> pads { "kick|kicks|bass drum", "snare|snares", "clap|claps", "hat|hats|hihat|hihats|closed hat", "open hat|open hats|open hihat", "perc|percs|percussion" };
    for (size_t i = pads.size(); i-- > 0;)
        if (has (t, pads[i]) && ! drums.empty())
        {
            const auto machine = p.song.findTrack (pick (drums).track);
            if (machine != nullptr)
                return { machine->id, tracks::getPad (machine->slot, (int) i), (int) i };
        }
    if (has (t, "drums|drum|beat|drumz|machine") || alike (t, "drum machine") > 0.75)
        return pick (drums);
    if (has (t, "vocals|vocal|vox|voice|mic|audio|recording|adlibs|libs|singing|rap|acapella|take") || alike (t, "vocals") > 0.75)
        return pick (audio);
    if (has (t, "synth"))
        return pick (synths);
    if (has (t, "track"))
        return pick (any);

    // By the part it plays: from the name of its sound, the sort of sound it is, and what's written on it
    struct Part { const char* words; const char* groups; Note::By by; };
    constexpr std::array<Part, 4> parts { { { "bass|bassline|sub|808|growl|wobble|reese|yoy|riddim|low end", "808s and subs|Basses|House basses|Bass house|Future house and bounce|Acid|Growls and wobbles|Riddim", Note::By::bass }, { "lead|melody|pluck|bell|bells|arp|top", "Leads|Club stabs and leads|Plucks|Bells|Arps and rhythms", Note::By::melody },
                                            { "chords|pad|pads|keys|piano|strings|organ", "Pads|Keys|Strings and brass", Note::By::chords }, { "riser|fx|impact|sweep|noise", "Risers, hits and noise", Note::By::you } } };
    for (const auto& part : parts)
        if (has (t, part.words))
        {
            std::vector<const Track*> list;
            for (const auto* track : synths)
            {
                auto suits = false;
                const auto& patch = p.synths[(size_t) track->slot];
                for (const auto& g : SynthPatch::groups())
                    suits = suits || (juce::StringArray::fromTokens (part.groups, "|", "").contains (g.name) && std::any_of (g.patches.begin(), g.patches.end(), [&] (const SynthPatch& x) { return x.name == patch.name; }));
                for (const auto& c : p.song.clips)
                    if (const auto* what = c.track == track->id ? p.song.find (c.pattern) : nullptr; what != nullptr && part.by != Note::By::you)
                        suits = suits || std::any_of (what->notes.begin(), what->notes.end(), [&] (const Note& n) { return n.by == part.by; });
                if (suits || has (track->name.toLowerCase(), part.words))
                    list.push_back (track);
            }
            if (! list.empty())
                return pick (list);
            return synths.size() == 1 ? from (*synths.front()) : Place {};
        }
    return {};
}

//==============================================================================
int Doer::findPatch (const std::string& words, const std::vector<SynthPatch>& all, const String& now)
{
    const auto t = text (words);

    // The sorts of sound there are, by what they're called
    static const std::vector<std::pair<const char*, const char*>> kinds {
        { "acid|303", "Acid" }, { "bass house", "Bass house" }, { "future house|future bounce|bounce|bouncy", "Future house and bounce" }, { "house bass|deep house|tech house|slap house", "House basses" }, { "hoover|rave|stab|stabs", "Club stabs and leads" },
        { "riddim|yoy|growl|screech|comb|dubstep|talking", "Riddim|Growls and wobbles" }, { "wobble|wob|wobbly", "Growls and wobbles" }, { "808|sub", "808s and subs" }, { "bass|reese|bassline", "Basses" }, { "pluck|plucky|plucks", "Plucks" }, { "pad|pads|atmosphere|ambient", "Pads" },
        { "keys|piano|organ|rhodes", "Keys" }, { "bell|bells|glassy", "Bells" }, { "strings|brass|horns|string", "Strings and brass" }, { "arp|rhythm|sequence", "Arps and rhythms" }, { "riser|impact|sweep|noise|hit|fx", "Risers, hits and noise" }, { "lead|supersaw|saw", "Leads" } };
    const auto isKind = std::any_of (kinds.begin(), kinds.end(), [&] (const auto& kind) { return juce::StringArray::fromTokens (kind.first, "|", "").contains (t); });

    // By name. A sort of sound has to match all of it: "bass house" isn't Glass House.
    int best = -1;
    auto least = isKind ? 0.99 : 0.78;
    for (size_t i = 0; i < all.size(); ++i)
        if (const auto a = alike (t, all[i].name); a > least)
        {
            least = a;
            best = (int) i;
        }
    if (best >= 0)
        return best;

    // By the sort of sound, with a word or two about it
    String groups;
    for (const auto& [any, names] : kinds)
        if (groups.isEmpty() && has (t, any))
            groups = names;
    if (groups.isEmpty())
        for (const auto& w : juce::StringArray::fromTokens (t, " ", ""))
            if (groups.isEmpty())
                for (const auto& [any, names] : kinds)
                    for (const auto& k : juce::StringArray::fromTokens (any, "|", ""))
                        if (alike (w, k) > 0.74)
                            groups = names;
    const auto isHeavy = has (t, "dark|fat|phat|heavy|nasty|dirty|gritty|filthy|mean|aggressive|distorted|gnarly|evil|sick|disgusting");
    if (groups.isEmpty() && t.isNotEmpty() && ! isHeavy && ! has (t, "warm|soft|bright|clean|smooth|deep|metallic|lush|airy|wide|punchy|mellow|big|huge|detuned|squelchy|hollow|classic|synth|robotic"))
        return -1;
    if (groups.isEmpty())
        groups = isHeavy ? "Basses|Growls and wobbles" : has (t, "warm|soft|lush|airy") ? "Pads" : "Leads|Plucks|Keys|Pads|Basses";

    // How it's set says what it's like
    const auto wanted = juce::StringArray::fromTokens (groups, "|", "");
    std::vector<std::pair<double, int>> scored;
    for (const auto& g : SynthPatch::groups())
        if (wanted.contains (g.name))
            for (const auto& each : g.patches)
            {
                const auto at = std::find_if (all.begin(), all.end(), [&] (const SynthPatch& x) { return x.name == each.name; });
                if (at == all.end() || each.name == now)
                    continue;
                const auto v = [&] (int i) { return (double) each.values[(size_t) i]; };
                const auto cut = v (param::filter (0, param::cutoff)), dirt = v (param::filter (0, param::drive)) + (each.effects.empty() ? 0.0 : 0.5), wide = v (param::osc (0, param::unison)) + v (param::osc (0, param::detune));
                const auto isMetal = each.table[0] == Wave::metal || each.table[1] == Wave::metal || each.table[0] == Wave::bell || each.warp[0] == Warp::fm || isNewComb (each.filter[0]);
                double score = random.nextDouble() * 0.35;
                if (has (t, "dark|deep|warm|mellow|soft|smooth"))                                              score += 1.2 * (1.0 - cut);
                if (has (t, "bright|airy|glassy|punchy|crisp"))                                                score += 1.2 * cut;
                if (isHeavy)                                                                                   score += dirt;
                if (has (t, "clean|soft|smooth|warm|mellow"))                                                  score -= dirt;
                if (has (t, "fat|phat|big|huge|wide|detuned|lush|thick"))                                      score += wide;
                if (has (t, "metallic|robotic|hollow|comb"))                                                   score += isMetal ? 1.0 : 0.0;
                if (has (t, "yoy|talking"))                                                                    score += each.name.containsIgnoreCase ("yo") || each.table[0] == Wave::yoy || each.table[0] == Wave::vowel || each.filter[0] == FilterType::vowel || each.filter[0] == FilterType::combVowel ? 1.0 : 0.0;
                if (has (t, "sub") && each.name.containsIgnoreCase ("sub"))                                    score += 1.0;
                if (has (t, "808") && each.name.contains ("808"))                                              score += 1.0;
                if (has (t, "reese|organ|piano|brass|strings|supersaw") && std::any_of (each.macros.begin(), each.macros.end(), [&] (const String& m) { return has (t, m.toLowerCase().toRawUTF8()); }))    score += 0.5;
                scored.push_back ({ score, (int) (at - all.begin()) });
            }
    if (scored.empty())
        return -1;
    return std::max_element (scored.begin(), scored.end())->second;
}

//==============================================================================
String Doer::describe (const Request& r)
{
    static const std::map<Verb, const char*> names {
        { Verb::play, "Play" }, { Verb::stop, "Stop" }, { Verb::record, "Record" }, { Verb::undo, "Undo" }, { Verb::redo, "Redo" }, { Verb::addSynth, "Add a synth" }, { Verb::addDrums, "Add drums" }, { Verb::addAudio, "Add an audio track" }, { Verb::removeTrack, "Remove a track" },
        { Verb::duplicateTrack, "Duplicate a track" }, { Verb::renameTrack, "Rename a track" }, { Verb::mute, "Mute" }, { Verb::unmute, "Unmute" }, { Verb::solo, "Solo" }, { Verb::unsolo, "Solo off" }, { Verb::louder, "Louder" }, { Verb::quieter, "Quieter" }, { Verb::setVolume, "Set the volume" },
        { Verb::panLeft, "Pan left" }, { Verb::panRight, "Pan right" }, { Verb::panCentre, "Pan to the middle" }, { Verb::addEffect, "Add an effect" }, { Verb::removeEffect, "Remove an effect" }, { Verb::effectOff, "Effect off" }, { Verb::effectOn, "Effect on" }, { Verb::turnUp, "Turn up" }, { Verb::turnDown, "Turn down" },
        { Verb::setKnob, "Set a knob" }, { Verb::pickSound, "Change the sound" }, { Verb::nextSound, "Another sound" }, { Verb::writeChords, "Write chords" }, { Verb::writeBass, "Write a bassline" }, { Verb::writeMelody, "Write a melody" }, { Verb::pickBeat, "Pick a beat" }, { Verb::randomBeat, "Random beat" },
        { Verb::clearNotes, "Clear the notes" }, { Verb::pickKit, "Change the drum sounds" }, { Verb::setTempo, "Set the tempo" }, { Verb::faster, "Faster" }, { Verb::slower, "Slower" }, { Verb::setKey, "Change the key" }, { Verb::sidechain, "Sidechain to kick" }, { Verb::sidechainOff, "Sidechain off" },
        { Verb::openWindow, "Open a window" }, { Verb::closeWindow, "Close the window" }, { Verb::metronome, "Metronome" }, { Verb::songMode, "Play the song" }, { Verb::clipMode, "Loop this clip" }, { Verb::setLength, "Set the length" }, { Verb::transposeUp, "Notes up" }, { Verb::transposeDown, "Notes down" },
        { Verb::save, "Save" }, { Verb::exportSong, "Export" }, { Verb::checkLoudness, "Check the loudness" }, { Verb::checkBalance, "Check the balance" }, { Verb::whatCanYouDo, "What can you do?" }, { Verb::help, "Show me how" } };
    const auto at = names.find (r.verb);
    if (at == names.end())
        return {};
    String about;
    for (const auto tag : { Tag::effect, Tag::knob, Tag::track, Tag::sound, Tag::genre, Tag::key })
        if (about.isEmpty() && r.verb < Verb::whatCanYouDo && ! r[tag].empty())
            about = ": " + text (r[tag]);
    return at->second + about;
}

//==============================================================================
Outcome Doer::perform (const Request& r, Project& p, const Setting& s)
{
    auto before = p;
    auto asked = r;
    // A track that's called by the whole of its name is the one that's meant
    if (r.verb != Verb::renameTrack)
    {
        const auto typed = " " + text (r.typed) + " ", said = text (r[Tag::track]);
        const Track* named = nullptr;
        for (const auto& t : p.song.tracks)
            if (const auto name = t.name.toLowerCase(); name.length() > 2 && typed.contains (" " + name + " ") && (said.isEmpty() || name.contains (said) || ! findPlace (r[Tag::track], p, s.chosen).isFound())
                                                        && (named == nullptr || name.length() > named->name.length()))
                named = &t;
        if (named != nullptr)
            asked.words[(size_t) Tag::track] = named->name.toLowerCase().toStdString();
    }
    auto o = change (asked, p, s);
    if (! o.done && ! (p == before))
        p = std::move (before);                                 // it's all or nothing
    return o;
}

namespace
{
    Outcome ask (const String& say, std::vector<Outcome::Choice> choices = {})
    {
        Outcome o;
        o.say = say;
        o.choices = std::move (choices);
        return o;
    }

    Outcome done (const String& say, Act act = Act::none, std::uint32_t track = 0)
    {
        Outcome o;
        o.say = say;
        o.done = true;
        o.act = act;
        o.track = track;
        return o;
    }

    // Asks which track was meant, putting each one into what was typed
    Outcome askWhich (const Request& r, const Project& p, const std::function<bool (const Track&)>& suits = {})
    {
        std::vector<Outcome::Choice> choices;
        const auto typed = String::fromUTF8 (r.typed.c_str());
        const auto was = text (r[Tag::track]);
        for (const auto& t : p.song.tracks)
            if (t.kind != Kind::automation && (! suits || suits (t)) && choices.size() < 5)
            {
                const auto at = was.isEmpty() ? -1 : typed.toLowerCase().indexOf (was);
                choices.push_back ({ t.name, at >= 0 ? typed.substring (0, at) + t.name + typed.substring (at + was.length()) : typed + " on " + t.name });
            }
        return ask (choices.empty() ? "There's no track for that yet" : "Which one?", choices);
    }

    std::vector<EffectSettings>* findEffects (Project& p, const Place& place)    { return place.channel >= 0 ? &p.mixer.tracks[(size_t) place.channel].effects : nullptr; }
}

Outcome Doer::change (const Request& r, Project& p, const Setting& s)
{
    auto& song = p.song;
    const auto& patches = s.patches != nullptr ? *s.patches : SynthPatch::factory();
    const auto place = findPlace (r[Tag::track], p, s.chosen);
    const auto name = [&] { return place.pad >= 0 || place.track == 0 ? p.getTrackName (place.channel) : song.findTrack (place.track)->name; };
    auto* strip = place.channel >= 0 ? &p.mixer.tracks[(size_t) place.channel] : nullptr;
    const auto* track = song.findTrack (place.track);
    const auto number = findNumber (r[Tag::value]);
    const auto size = getSize (r[Tag::size]);
    const auto wasNamed = ! r[Tag::track].empty();
    const auto start = s.bar * stepsPerBar, length = juce::jmax (4, s.bars) * stepsPerBar;

    // The clip being worked on, on some track
    const auto findPattern = [&] (std::uint32_t id) -> Pattern*
    {
        const auto* c = song.findClipNear (id, start, length);
        return c != nullptr ? song.find (c->pattern) : nullptr;
    };

    switch (r.verb)
    {
        case Verb::play:         return done ("Playing", Act::play);
        case Verb::stop:         return done ("Stopped", Act::stop);
        case Verb::record:       return done ("", Act::record, place.track != 0 && track->kind == Kind::audio ? place.track : 0);
        case Verb::undo:         return done ("Undone", Act::undo);
        case Verb::redo:         return done ("Back again", Act::redo);
        case Verb::songMode:     return done ("Playing the whole song", Act::playSong);
        case Verb::clipMode:     return done ("Looping this clip", Act::playClip);
        case Verb::save:         return done ("", Act::save);
        case Verb::exportSong:   return done ("", Act::exportSong);
        case Verb::closeWindow:
        {
            auto o = done ("", Act::closeWindow);
            o.find = text (r[Tag::window]);
            return o;
        }
        case Verb::metronome:
        {
            const auto t = text (r.typed);
            p.metronome = has (t, "off|stop|disable|mute|no") ? false : has (t, "on|enable|start|need") ? true : ! p.metronome;
            return done (p.metronome ? "Metronome on" : "Metronome off", Act::metronome);
        }

        case Verb::addSynth:
        {
            if (song.getFreeSlot (Kind::notes) < 0)
                return ask ("There's no room for another synth");
            const auto& sound = r[Tag::sound];
            const auto patch = sound.empty() ? -1 : findPatch (sound, patches);
            const auto* made = p.addTrack (Kind::notes, {}, patch >= 0 ? patches[(size_t) patch] : SynthPatch::factory ("Blank"), start, length);
            return done ("Added " + made->name + (patch >= 0 ? " with " + patches[(size_t) patch].name : String()), sound.empty() ? Act::showSound : Act::showNotes, made->id);
        }
        case Verb::addDrums:
        {
            if (song.getFreeSlot (Kind::drums) < 0)
                return ask ("There's no room for another drum machine");
            const auto* made = p.addTrack (Kind::drums, {}, SynthPatch::factory ("Blank"), start, length);
            const auto id = made->id;
            if (s.useKit)
                s.useKit (p, made->slot, "starter");
            auto o = done ("Added " + made->name, Act::loadKit, id);
            return o;
        }
        case Verb::addAudio:
        {
            if (song.getFreeSlot (Kind::audio) < 0)
                return ask ("There's no room for another audio track");
            const auto* made = p.addTrack (Kind::audio);
            return done ("Added " + made->name, Act::showNotes, made->id);
        }
        case Verb::removeTrack:
        {
            if (track == nullptr || place.pad >= 0)
                return askWhich (r, p);
            const auto was = track->name;
            p.removeTrack (place.track);
            return done ("Removed " + was);
        }
        case Verb::duplicateTrack:
        {
            if (track == nullptr)
                return askWhich (r, p);
            const auto was = track->name;
            const auto* made = p.duplicateTrack (place.track, true);
            return made != nullptr ? done (made->name + " is a copy of " + was, Act::none, made->id) : ask ("There's no room for another track");
        }
        case Verb::renameTrack:
        {
            if (track == nullptr)
                return askWhich (r, p);
            // As it was typed, capitals and all
            const auto wanted = text (r[Tag::name]);
            const auto typed = String::fromUTF8 (r.typed.c_str());
            const auto at = typed.toLowerCase().lastIndexOf (wanted);
            if (wanted.isEmpty())
                return ask ("What should " + track->name + " be called?");
            auto called = (at >= 0 ? typed.substring (at, at + wanted.length()) : wanted).substring (0, 40);
            called = called.substring (0, 1).toUpperCase() + called.substring (1);
            const auto was = track->name;
            song.findTrack (place.track)->name = called;
            return done (was + " is now " + called, Act::none, place.track);
        }

        case Verb::mute: case Verb::unmute: case Verb::solo: case Verb::unsolo:
        {
            if (r.verb == Verb::unsolo && (! wasNamed || place.channel == tracks::master))
            {
                for (auto& t : p.mixer.tracks)
                    t.solo = false;
                return done ("Everything plays again");
            }
            if (strip == nullptr)
                return askWhich (r, p);
            const auto isMute = r.verb == Verb::mute || r.verb == Verb::unmute, on = r.verb == Verb::mute || r.verb == Verb::solo;
            if (! isMute && place.channel == tracks::master)
                return askWhich (r, p);
            (isMute ? strip->mute : strip->solo) = on;
            return done (name() + (isMute ? on ? " muted" : " unmuted" : on ? " solo" : " no longer solo"), Act::none, place.track);
        }

        case Verb::louder: case Verb::quieter: case Verb::setVolume:
        {
            const auto channel = wasNamed || place.isFound() ? place.channel : (int) tracks::master;
            if (channel < 0)
                return askWhich (r, p);
            auto& t = p.mixer.tracks[(size_t) channel];
            const auto by = number && r.verb != Verb::setVolume ? std::abs (*number) : 3.0 * size;
            const auto isPercent = has (text (r[Tag::value]), "%|percent") || text (r[Tag::value]).contains ("%");
            if (r.verb == Verb::setVolume && ! number)
                return ask ("How loud?");
            const auto wanted = r.verb == Verb::louder ? t.gainDb + by : r.verb == Verb::quieter ? t.gainDb - by
                              : isPercent || has (text (r[Tag::value]), "half|max|full|zero") ? juce::Decibels::gainToDecibels (*number / 100.0, TrackSettings::minDb)
                              : *number > 6.0 ? -*number : *number;       // "12 db" on a fader that stops at 6 means below
            t.gainDb = juce::jlimit (TrackSettings::minDb, TrackSettings::maxDb, wanted);
            return done (p.getTrackName (channel) + " at " + String (t.gainDb, 1) + " dB", Act::none, place.track);
        }
        case Verb::panLeft: case Verb::panRight: case Verb::panCentre:
        {
            if (strip == nullptr)
                return askWhich (r, p);
            const auto way = r.verb == Verb::panLeft ? -1.0 : 1.0;
            const auto isHard = has (text (r.typed), "hard|all the way|fully");
            strip->pan = r.verb == Verb::panCentre ? 0.0 : isHard ? way : number ? way * juce::jlimit (0.0, 1.0, std::abs (*number) / 100.0) : juce::jlimit (-1.0, 1.0, strip->pan + way * 0.4 * size);
            const auto at = juce::roundToInt (std::abs (strip->pan) * 100.0);
            return done (name() + (at == 0 ? String (" in the middle") : " " + String (at) + "% " + (strip->pan < 0.0 ? "left" : "right")), Act::none, place.track);
        }

        case Verb::addEffect:
        {
            const auto type = findEffect (r[Tag::effect]);
            if (! type)
                return ask ("Which effect?", { { "Reverb", String (r.typed) + " reverb" }, { "Delay", String (r.typed) + " delay" }, { "Smash", String (r.typed) + " smash" }, { "Distortion", String (r.typed) + " distortion" } });
            if (strip == nullptr)
                return askWhich (r, p);
            if ((int) strip->effects.size() >= tracks::maxEffects)
                return ask (name() + " already has as many effects as fit");
            EffectSettings e (*type);
            if (*type == EffectType::filter && text (r[Tag::effect]).contains ("high"))
            {
                e.values[0] = 1.0f;
                e.values[1] = 150.0f;
            }
            // A master's limiter stays last
            auto& list = strip->effects;
            const auto at = place.channel == tracks::master && ! list.empty() && list.back().type == EffectType::limiter && *type != EffectType::loudness ? list.end() - 1 : list.end();
            list.insert (at, e);
            auto o = done (String (EffectInfo::get (*type).name) + " on " + name(), Act::showEffect, place.track);
            o.effect = e.id;
            return o;
        }
        case Verb::removeEffect: case Verb::effectOff: case Verb::effectOn:
        {
            const auto type = findEffect (r[Tag::effect]);
            if (! type)
                return ask ("Which effect?");
            // Where it was said to be, or else wherever there is one
            std::vector<int> channels;
            for (int c = 0; c < tracks::count; ++c)
                if (std::any_of (p.mixer.tracks[(size_t) c].effects.begin(), p.mixer.tracks[(size_t) c].effects.end(), [&] (const EffectSettings& e) { return e.type == *type; }))
                    channels.push_back (c);
            const String called (EffectInfo::get (*type).name);
            auto channel = std::find (channels.begin(), channels.end(), place.channel) != channels.end() ? place.channel : ! wasNamed && channels.size() == 1 ? channels.front() : -1;
            if (channel < 0)
                return ask (channels.empty() ? "There's no " + called + " on anything" : wasNamed && strip != nullptr ? name() + " has no " + called : "Which " + called + "?",
                            [&] { std::vector<Outcome::Choice> c; for (const auto x : channels) if (! wasNamed && c.size() < 5) c.push_back ({ p.getTrackName (x), String (r.typed) + " on " + p.getTrackName (x) }); return c; }());
            auto& list = p.mixer.tracks[(size_t) channel].effects;
            const auto at = std::find_if (list.rbegin(), list.rend(), [&] (const EffectSettings& e) { return e.type == *type; });
            if (r.verb == Verb::removeEffect)
            {
                list.erase (std::next (at).base());
                return done (called + " removed from " + p.getTrackName (channel), Act::none, place.track);
            }
            at->on = r.verb == Verb::effectOn;
            return done (called + (at->on ? " on" : " off") + " for " + p.getTrackName (channel), Act::none, place.track);
        }

        case Verb::turnUp: case Verb::turnDown: case Verb::setKnob:
            return turn (r, p, s);

        case Verb::pickSound: case Verb::nextSound:
        {
            const auto* synth = track != nullptr && track->kind == Kind::notes ? track : ! wasNamed ? song.findTrack (findPlace ("synth", p, s.chosen).track) : nullptr;
            if (synth == nullptr)
                return track != nullptr && wasNamed ? ask (track->name + " isn't a synth") : askWhich (r, p, [] (const Track& t) { return t.kind == Kind::notes; });
            auto& patch = p.synths[(size_t) synth->slot];
            auto found = -1;
            if (r.verb == Verb::nextSound)
            {
                // Another of the same sort
                for (const auto& g : SynthPatch::groups())
                    for (size_t i = 0; i < g.patches.size(); ++i)
                        if (g.patches[i].name == patch.name)
                            for (size_t n = 0; n < patches.size(); ++n)
                                if (patches[n].name == g.patches[(i + 1) % g.patches.size()].name)
                                    found = (int) n;
                if (found < 0)
                    found = 1 + random.nextInt (juce::jmax (1, (int) patches.size() - 1));
            }
            else
                found = findPatch (r[Tag::sound], patches, patch.name);
            if (found < 0)
                return ask ("What should it sound like?", { { "Bass", String (r.typed) + " bass" }, { "Growl", String (r.typed) + " growl" }, { "Pad", String (r.typed) + " pad" }, { "Lead", String (r.typed) + " lead" } });
            const auto label = patch.label;
            patch = patches[(size_t) found];
            patch.label = label;
            patch.renewEffects();
            return done (synth->name + " is " + patch.name, Act::none, synth->id);
        }

        case Verb::writeChords:   return write (r, p, s, Note::By::chords);
        case Verb::writeBass:     return write (r, p, s, Note::By::bass);
        case Verb::writeMelody:   return write (r, p, s, Note::By::melody);

        case Verb::pickBeat: case Verb::randomBeat: case Verb::pickKit:
        {
            auto id = track != nullptr && track->kind == Kind::drums ? track->id : findPlace ("drums", p, s.chosen).track;
            if (id == 0)
            {
                const auto* made = p.addTrack (Kind::drums, {}, SynthPatch::factory ("Blank"), start, length);
                if (made == nullptr)
                    return ask ("There's no room for a drum machine");
                id = made->id;
                if (s.useKit)
                    s.useKit (p, made->slot, "starter");
            }
            const auto* machine = song.findTrack (id);
            if (r.verb == Verb::pickKit)
            {
                if (s.useKit && s.useKit (p, machine->slot, text (r[Tag::genre])))
                    return done (r[Tag::genre].empty() ? "New drum sounds" : "Drum sounds changed to " + text (r[Tag::genre]), Act::loadKit, id);
                return ask (r[Tag::genre].empty() ? "There are no drum samples to pick from" : "There are no " + text (r[Tag::genre]) + " drum samples");
            }
            if (findPattern (id) == nullptr)
                song.addClip (id, start, length);
            auto* pattern = findPattern (id);
            if (pattern == nullptr)
                return ask ("There's no room for a beat here");
            if (r.verb == Verb::randomBeat)
            {
                randomize (*pattern, random);
                return done ("New random beat", Act::showNotes, id);
            }
            const auto beat = findBeat (r[Tag::genre], random, DrumChoice::find (*pattern));
            if (beat < 0)
                return ask ("I don't have " + text (r[Tag::genre]) + " beats", { { "Hip hop", "make a hip hop beat" }, { "Trap", "make a trap beat" }, { "House", "make a house beat" }, { "Dubstep", "make a dubstep beat" } });
            const auto& choice = DrumChoice::all()[(size_t) beat];
            if (pattern->bars < choice.pattern->bars)
                song.setPatternBars (pattern->id, choice.pattern->bars);
            choice.pattern->putInto (*findPattern (id));
            return done (choice.getName(), Act::showNotes, id);
        }
        case Verb::clearNotes:
        {
            if (track == nullptr || (track->kind != Kind::notes && track->kind != Kind::drums))
                return askWhich (r, p, [] (const Track& t) { return t.kind == Kind::notes || t.kind == Kind::drums; });
            auto* pattern = findPattern (track->id);
            if (pattern == nullptr)
                return ask (track->name + " has nothing to clear");
            if (place.pad >= 0)
                pattern->rows[(size_t) place.pad] = {};
            else
            {
                pattern->notes.clear();
                pattern->rows = {};
            }
            return done (name() + " cleared", Act::none, track->id);
        }

        case Verb::setTempo:
            if (! number || *number < Project::minBpm || *number > Project::maxBpm)
                return ask ("What tempo? It can be 20 to 300");
            p.bpm = *number;
            return done (String (p.bpm) + " bpm");
        case Verb::faster: case Verb::slower:
        {
            const auto by = number ? std::abs (*number) : juce::jmax (1.0, std::round (6.0 * size));
            p.bpm = juce::jlimit (Project::minBpm, Project::maxBpm, p.bpm + (r.verb == Verb::faster ? by : -by));
            return done (String (p.bpm) + " bpm");
        }
        case Verb::setKey:
        {
            const auto key = findKey (r[Tag::key], song.keyMinor);
            if (! key)
                return ask ("Which key?", { { "C minor", "change the key to c minor" }, { "E minor", "change the key to e minor" }, { "F minor", "change the key to f minor" }, { "F# minor", "change the key to f# minor" } });
            song.changeKey (key->first, key->second, true);
            return done (song.getKeyName());
        }

        case Verb::sidechain: case Verb::sidechainOff:
        {
            const auto on = r.verb == Verb::sidechain;
            std::vector<int> channels;
            if (place.channel >= 0 && tracks::canDuck (place.channel) && (wasNamed || on))
                channels = { place.channel };
            else if (place.channel == tracks::master || (! on && ! wasNamed))
            {
                for (const auto& t : song.tracks)
                    if (const auto c = tracks::getChannel (t); c >= 0 && tracks::canDuck (c))
                        channels.push_back (c);
            }
            else
                return askWhich (r, p, [] (const Track& t) { return t.kind == Kind::notes || t.kind == Kind::audio; });
            const auto amount = ! on ? 0.0 : number ? juce::jlimit (0.0, 1.0, *number / 100.0) : juce::jlimit (0.2, 1.0, 0.7 * (size > 1.0 ? 1.4 : size < 1.0 ? 0.6 : 1.0));
            for (const auto c : channels)
                p.mixer.tracks[(size_t) c].duck = amount;
            const auto who = channels.size() == 1 ? p.getTrackName (channels.front()) : String ("Everything");
            auto o = done (on ? who + " ducks to the kick, " + percent (amount * 100.0) : who + " no longer ducks", on ? Act::showMixer : Act::none, place.track);
            return o;
        }

        case Verb::openWindow:
        {
            const auto w = text (r[Tag::window]);
            static const std::vector<std::pair<const char*, Act>> all { { "mixer", Act::showMixer }, { "playlist", Act::showPlaylist }, { "arrangement", Act::showPlaylist }, { "piano roll", Act::showNotes }, { "notes", Act::showNotes }, { "editor", Act::showNotes }, { "drum machine", Act::showNotes }, { "synth", Act::showSound }, { "matrix", Act::showSound },
                                                                        { "sampler", Act::showSound }, { "sounds", Act::showSound }, { "drum sounds", Act::showSound }, { "settings", Act::showSettings }, { "audio settings", Act::showAudio }, { "asio", Act::showAudio }, { "effects", Act::showMixer }, { "eq", Act::showMixer }, { "shaper", Act::showMixer } };
            const auto* act = closest (w, all, 0.7);
            if (act == nullptr && track == nullptr)
                return ask ("Which window?", { { "Playlist", "open the playlist" }, { "Mixer", "open the mixer" }, { "Piano roll", "open the piano roll" }, { "Synth", "open the synth" } });
            auto to = track != nullptr && wasNamed ? track->id : 0u;
            if (to == 0 && has (w, "synth|matrix|piano"))
                to = findPlace ("synth", p, s.chosen).track;
            if (to == 0 && has (w, "drum|sampler|drums"))
                to = findPlace ("drums", p, s.chosen).track;
            return done ("", act != nullptr ? *act : Act::showNotes, to);
        }
        case Verb::setLength:
        {
            if (! number || *number < 1.0)
                return ask ("How many bars?");
            const auto* on = track != nullptr && track->kind != Kind::audio ? track : nullptr;
            auto* pattern = on != nullptr ? findPattern (on->id) : nullptr;
            if (pattern == nullptr)
                return askWhich (r, p, [] (const Track& t) { return t.kind == Kind::notes || t.kind == Kind::drums; });
            const auto bars = juce::jlimit (1, (int) Pattern::maxBars, juce::roundToInt (*number));
            song.setPatternBars (pattern->id, bars);
            return done (on->name + ": " + String (bars) + (bars == 1 ? " bar" : " bars"), Act::showNotes, on->id);
        }
        case Verb::transposeUp: case Verb::transposeDown:
        {
            if (track == nullptr || track->kind != Kind::notes)
                return askWhich (r, p, [] (const Track& t) { return t.kind == Kind::notes; });
            const auto by = (number && *number != 0.0 ? juce::roundToInt (std::abs (*number)) : 12) * (r.verb == Verb::transposeUp ? 1 : -1);
            std::set<std::uint32_t> seen;
            auto moved = false;
            for (const auto& c : song.clips)
                if (c.track == track->id && seen.insert (c.pattern).second)
                    if (auto* pattern = song.find (c.pattern))
                        for (auto& n : pattern->notes)
                        {
                            n.pitch = juce::jlimit (0, (int) Note::maxPitch, n.pitch + by);
                            moved = true;
                        }
            return moved ? done (track->name + (by > 0 ? " up " : " down ") + String (std::abs (by)) + (std::abs (by) == 1 ? " semitone" : " semitones"), Act::none, track->id) : ask (track->name + " has no notes yet");
        }

        case Verb::checkLoudness: case Verb::checkBalance:
        {
            const auto type = r.verb == Verb::checkLoudness ? EffectType::loudness : EffectType::tonal;
            auto& list = p.mixer.tracks[(size_t) tracks::master].effects;
            auto at = std::find_if (list.begin(), list.end(), [&] (const EffectSettings& e) { return e.type == type; });
            if (at == list.end())
            {
                if ((int) list.size() >= tracks::maxEffects)
                    return ask ("The master has no room for a meter");
                list.push_back (EffectSettings (type));
                at = list.end() - 1;
            }
            auto o = done ("Play the loudest part", Act::showEffect);
            o.effect = at->id;
            return o;
        }

        case Verb::whatCanYouDo:
            return ask ("Tracks, sounds, effects, notes, beats and questions", { { "Add a dark bass", "add a dark bass" }, { "Make a trap beat", "make a trap beat" }, { "Write sad chords", "write sad chords" }, { "Put reverb on it", "put reverb on it" }, { "How do I sidechain?", "how do i sidechain" } });
        case Verb::help:
        {
            // With the right sort of track open, for answers that are about one
            const auto& answer = HelpAnswer::get (r.topic);
            constexpr std::array forDrums { Topic::drumSounds, Topic::sampler, Topic::swing, Topic::triplets, Topic::rolls, Topic::patterns, Topic::randomize, Topic::longerBeat };
            const auto isDrums = std::find (forDrums.begin(), forDrums.end(), r.topic) != forDrums.end();
            const auto isSynth = answer.act == Act::showSound || r.topic == Topic::generators || r.topic == Topic::transpose;
            auto o = done (answer.say, answer.act, isDrums ? findPlace ("drums", p, s.chosen).track : isSynth ? findPlace ("synth", p, s.chosen).track : 0);
            o.find = answer.find;
            return o;
        }
        case Verb::unknown:
            break;
    }
    return ask ("I only know Deadbeat", { { "What can you do?", "what can you do" } });
}

//==============================================================================
Outcome Doer::write (const Request& r, Project& p, const Setting& s, Note::By by)
{
    auto& song = p.song;
    if (const auto key = findKey (r[Tag::key], song.keyMinor))
        song.changeKey (key->first, key->second, true);

    const auto start = s.bar * stepsPerBar, length = juce::jmax (4, s.bars) * stepsPerBar;
    const auto isChords = by == Note::By::chords, isBass = by == Note::By::bass;
    const auto clipOn = [&] (std::uint32_t id) { return song.findClipNear (id, start, length); };
    const auto isFree = [&] (std::uint32_t id)                  // nothing on it but what this would replace
    {
        const auto* c = clipOn (id);
        const auto* pattern = c != nullptr ? song.find (c->pattern) : nullptr;
        return pattern == nullptr || std::all_of (pattern->notes.begin(), pattern->notes.end(), [&] (const Note& n) { return n.by == by; });
    };

    // On the synth that was named, or else the one that's open, one that suits, any with room, or a new one
    std::uint32_t id = 0;
    if (! r[Tag::track].empty())
        if (const auto* t = song.findTrack (findPlace (r[Tag::track], p, s.chosen).track); t != nullptr && t->kind == Kind::notes)
            id = t->id;
    if (const auto* t = song.findTrack (s.chosen); id == 0 && t != nullptr && t->kind == Kind::notes && isFree (t->id))
        id = t->id;
    if (id == 0)
        for (const auto& t : song.tracks)
            if (const auto suited = findPlace (isChords ? "chords" : isBass ? "bass" : "lead", p, 0).track; t.id == suited && isFree (t.id))
                id = t.id;
    for (const auto& t : song.tracks)
        if (id == 0 && t.kind == Kind::notes && isFree (t.id))
            id = t.id;
    if (id == 0)
    {
        const auto& patches = s.patches != nullptr ? *s.patches : SynthPatch::factory();
        const auto patch = findPatch (isChords ? "warm keys" : isBass ? "bass" : "pluck", patches);
        const auto* made = p.addTrack (Kind::notes, {}, patch >= 0 ? patches[(size_t) patch] : SynthPatch::factory ("Blank"), start, length);
        if (made == nullptr)
            return ask ("There's no room for another synth");
        id = made->id;
    }
    if (clipOn (id) == nullptr)
        song.addClip (id, start, length);
    const auto* clip = clipOn (id);
    if (clip == nullptr)
        return ask ("There's no room for a clip here");
    const auto here = *clip;
    const auto steps = song.find (here.pattern)->getSteps();

    // What it has to fit, as it falls in this clip
    std::vector<Note> around, last;
    const auto collect = [&] (const Clip& c, const std::function<void (Note&, Note)>& each)
    {
        auto* pattern = song.find (c.pattern);
        if (pattern == nullptr || pattern->kind != Kind::notes || c.muted)
            return;
        for (auto& n : pattern->notes)
            for (auto at = c.start - c.offset + n.start; at < juce::jmin (c.getEnd(), here.getEnd()); at += pattern->getSteps())
                if (at >= c.start && at >= here.start)
                {
                    auto placed = n;
                    placed.start = (at - here.start + here.offset) % steps;
                    each (n, placed);
                    break;
                }
    };
    for (const auto& c : song.clips)
        if (c.track != id && c.start < here.getEnd() && c.getEnd() > here.start)
            collect (c, [&] (Note&, Note n) { around.push_back (n); });
    const auto& mine = song.find (here.pattern)->notes;
    std::copy_if (mine.begin(), mine.end(), std::back_inserter (around), [] (const Note& n) { return n.by == Note::By::you; });
    std::copy_if (mine.begin(), mine.end(), std::back_inserter (last), [] (const Note& n) { return n.by == Note::By::chords; });
    if (std::any_of (around.begin(), around.end(), [] (const Note& n) { return n.by == Note::By::chords; }))
        std::erase_if (around, [] (const Note& n) { return n.by != Note::By::chords; });

    const auto mood = text (r[Tag::mood]);
    const auto feel = has (mood, "sad|emotional|melancholy|heartbreak|depressing|gloomy") ? Writer::Feel::sad : has (mood, "dark|evil|angry|spooky|scary|sinister|moody") ? Writer::Feel::dark
                    : has (mood, "happy|hopeful|uplifting|bright|cheerful|euphoric") ? Writer::Feel::hopeful : Writer::Feel::any;
    const auto tempo = text (r[Tag::pace]);
    const auto pace = has (tempo, "busy|fast|crazy|complex|hectic|energetic") ? Writer::Pace::busy : has (tempo, "calm|simple|slow|minimal|chill|basic|sparse|back") ? Writer::Pace::calm : has (tempo, "medium") ? Writer::Pace::medium : Writer::Pace::any;

    Writer writer (song, random);
    const auto leads = isChords && ! last.empty();
    const auto before = leads ? writer.findChords (last, steps) : Writer::Chords();
    if (leads)
        std::erase_if (around, [] (const Note& n) { return n.by != Note::By::you; });
    Writer::Chords chords;
    for (int tries = 0; tries < 10 && (tries == 0 || (leads && chords == before)); ++tries)
        chords = writer.chordsFor (around, steps, isChords ? feel : Writer::Feel::any);
    auto made = isChords ? writer.writeChords (chords, steps) : isBass ? writer.writeBass (chords, steps, pace) : writer.writeMelody (chords, steps, pace);
    for (auto& n : made)
        n.by = by;

    // The bassline and melody written for the last chords come along to the new ones
    if (leads)
        for (const auto& c : std::vector<Clip> (song.clips))
            if (c.track != id && c.start < here.getEnd() && c.getEnd() > here.start)
                collect (c, [&] (Note& n, Note placed) { if (n.by == Note::By::bass || n.by == Note::By::melody) n.pitch = writer.refit (placed, before, chords).pitch; });

    auto& notes = song.find (here.pattern)->notes;
    std::erase_if (notes, [] (const Note& n) { return n.by != Note::By::you; });
    notes.insert (notes.end(), made.begin(), made.end());
    return done (writer.describe (chords) + " on " + song.findTrack (id)->name, Act::showNotes, id);
}

//==============================================================================
Outcome Doer::turn (const Request& r, Project& p, const Setting& s)
{
    auto& song = p.song;
    const auto knob = text (r[Tag::knob].empty() ? r[Tag::effect] : r[Tag::knob]);
    const auto number = findNumber (r[Tag::value]);
    auto place = findPlace (r[Tag::track], p, s.chosen);
    if (! place.isFound())
        return askWhich (r, p);
    if (knob.isEmpty())
        return ask ("Which knob?");
    if (r.verb == Verb::setKnob && ! number)
        return ask ("To how much?");
    const auto way = r.verb == Verb::turnDown ? -1.0 : 1.0, size = getSize (r[Tag::size]);
    const auto* track = song.findTrack (place.track);
    const auto name = [&] { return track != nullptr && place.pad < 0 ? track->name : p.getTrackName (place.channel); };

    // Each finds its new place from 0 to 1
    const auto moved = [&] (double now, double by = 0.15) { return r.verb == Verb::setKnob ? juce::jlimit (0.0, 1.0, *number / 100.0) : juce::jlimit (0.0, 1.0, now + way * by * size); };

    if (has (knob, "swing") || alike (knob, "swing") > 0.75)
    {
        const auto* drums = song.findTrack (track != nullptr && track->kind == Kind::drums ? track->id : findPlace ("drums", p, 0).track);
        if (drums == nullptr)
            return ask ("There's no drum machine to swing");
        auto& swing = song.findTrack (drums->id)->swing;
        swing = juce::roundToInt (moved (swing / 100.0, 0.2) * 100.0);
        return done ("Swing " + percent (swing), Act::showNotes, drums->id);
    }
    if (has (knob, "volume|level|gain"))
    {
        auto next = r;
        next.verb = r.verb == Verb::setKnob ? Verb::setVolume : r.verb == Verb::turnUp ? Verb::louder : Verb::quieter;
        return change (next, p, s);
    }
    if (has (knob, "sidechain|pump|ducking"))
    {
        if (! tracks::canDuck (place.channel))
            return ask ("Only synths and audio tracks can duck");
        auto& duck = p.mixer.tracks[(size_t) place.channel].duck;
        duck = moved (duck, 0.25);
        return done (name() + " sidechain " + percent (duck * 100.0), Act::none, place.track);
    }

    // What words like "brighter" come down to
    struct Feel { const char* words; int synth; double way; EffectType effect; int param; double effectWay; };
    using E = EffectType;
    const auto cut = (int) param::filter (0, param::cutoff), drive = (int) param::filter (0, param::drive);
    const std::array<Feel, 10> feels { {
        { "brighter|sharper|crisper|treble|highs|tone|top end", cut, 1.0, E::tilt, 0, 1.0 }, { "darker|duller|muddier|warmer|deeper|smoother|softer", cut, -1.0, E::tilt, 0, -1.0 },
        { "dirtier|heavier|harsher|crunchier|grittier|nastier|more aggressive|more distorted|aggressive|distorted|dirty|gritty|dirt", drive, 1.0, E::saturator, 0, 1.0 }, { "cleaner", drive, -1.0, E::saturator, 0, -1.0 },
        { "wider|fatter|thicker|fat|wide|big", param::osc (0, param::detune), 1.0, E::chorus, 4, 1.0 }, { "narrower|thinner", param::osc (0, param::detune), -1.0, E::chorus, 4, -1.0 },
        { "longer|release", param::env (0, param::release), 1.0, E::transient, 1, 1.0 }, { "shorter", param::env (0, param::decay), -1.0, E::transient, 1, -1.0 }, { "snappier|punchier|punchy", param::env (0, param::decay), -1.0, E::transient, 0, 1.0 },
        { "bassier|low end|lows|sub|bass", param::sub + 1, 1.0, E::threeBand, 0, 1.0 } } };
    const auto isSynth = track != nullptr && track->kind == Kind::notes;
    auto* effects = findEffects (p, place);

    // On an effect, by its own name, one of its knobs, or both
    const auto turnEffect = [&] (std::vector<EffectSettings>& list, double sign, std::optional<EffectType> only, int param) -> Outcome
    {
        for (auto e = list.rbegin(); e != list.rend(); ++e)
        {
            if (only && e->type != *only)
                continue;
            const auto& info = EffectInfo::get (e->type).params[(size_t) param];
            auto& v = e->values[(size_t) param];
            const auto isPlain = r.verb == Verb::setKnob && info.unit != EffectParam::Unit::percent && *number >= info.low && *number <= info.high && ! text (r[Tag::value]).contains ("%") && ! has (text (r[Tag::value]), "percent|half|max|full|zero");
            const auto next = isPlain ? *number : info.unit == EffectParam::Unit::percent && r.verb == Verb::setKnob ? juce::jlimit ((double) info.low, (double) info.high, *number)
                                                : (double) info.toValue ((float) juce::jlimit (0.0, 1.0, r.verb == Verb::setKnob ? *number / 100.0 : info.toPosition (v) + sign * way * 0.15 * size));
            v = (float) (info.unit == EffectParam::Unit::choice ? std::round (next) : next);
            auto o = done (String (EffectInfo::get (e->type).name) + " " + String (info.label).toLowerCase() + " " + info.format (v), Act::showEffect, place.track);
            o.effect = e->id;
            return o;
        }
        return {};
    };

    const auto turnSynth = [&] (int index, double sign) -> Outcome
    {
        auto& patch = p.synths[(size_t) track->slot];
        auto& v = patch.values[(size_t) index];
        v = (float) (r.verb == Verb::setKnob ? *number / 100.0 : juce::jlimit (0.0, 1.0, v + sign * way * 0.15 * size));
        v = juce::jlimit (0.0f, 1.0f, v);
        if (index == param::sub + 1 && v > 0.0f)
            patch.on[SynthPatch::sub] = true;
        if (index == cut || index == drive)
            patch.on[SynthPatch::filter1] = true;
        if (index == param::osc (0, param::detune) && toUnison (patch.values[(size_t) param::osc (0, param::unison)]) < 2)
            patch.values[(size_t) param::osc (0, param::unison)] = 2.0f / 15.0f;
        return done (track->name + ": " + paramLabel (patch, index).toLowerCase() + " " + paramText (patch, index, v), Act::none, track->id);
    };

    // An effect named together with a knob, as in "reverb mix", or by itself
    if (effects != nullptr)
    {
        auto type = findEffect (r[Tag::effect].empty() ? r[Tag::knob] : r[Tag::effect]);
        auto rest = knob;
        const auto words = juce::StringArray::fromTokens (knob, " ", "");
        if (! type && words.size() > 1)
        {
            type = findEffect (words[0].toStdString());
            rest = words.joinIntoString (" ", 1);
        }
        if (type && std::any_of (effects->begin(), effects->end(), [&] (const EffectSettings& e) { return e.type == *type; }))
        {
            const auto& info = EffectInfo::get (*type);
            auto best = info.mixParam >= 0 ? info.mixParam : 0;
            auto least = 0.72;
            for (size_t i = 0; i < info.params.size(); ++i)
                if (const auto a = alike (rest, info.params[i].label); a > least)
                {
                    least = a;
                    best = (int) i;
                }
            return turnEffect (*effects, 1.0, type, best);
        }
        if (type && (r.verb != Verb::turnDown) && alike (knob, EffectInfo::get (*type).name) > 0.6)
        {
            // More of an effect that isn't there yet puts it there
            auto next = r;
            next.verb = Verb::addEffect;
            next.words[(size_t) Tag::effect] = knob.toStdString();
            return change (next, p, s);
        }
        if (type && r.verb == Verb::turnDown && alike (knob, EffectInfo::get (*type).name) > 0.72)
            return ask (name() + " has no " + EffectInfo::get (*type).name);
    }

    for (const auto& f : feels)
        if (has (knob, f.words) && ! (isSynth && has (knob, "release|tone")))
        {
            if (isSynth)
                return turnSynth (f.synth, f.way);
            if (effects == nullptr)
                break;
            if (std::none_of (effects->begin(), effects->end(), [&] (const EffectSettings& e) { return e.type == f.effect; }))
            {
                if (f.effectWay < 0.0 && f.effect != E::tilt && f.effect != E::transient)
                    return ask (name() + " has nothing on it to take off");
                if ((int) effects->size() >= tracks::maxEffects)
                    return ask (name() + " already has as many effects as fit");
                effects->push_back (EffectSettings (f.effect));
            }
            return turnEffect (*effects, f.effectWay, f.effect, f.param);
        }

    // A knob of the synth's: by its name, as it says on screen, with a macro first
    if (isSynth)
    {
        const auto& patch = p.synths[(size_t) track->slot];
        auto best = -1;
        auto least = 0.72;
        const auto offer = [&] (const String& called, int index, double extra)
        {
            if (const auto a = alike (knob, called) + extra; a > least)
            {
                least = a;
                best = index;
            }
        };
        static const std::vector<std::pair<const char*, int>> usual { { "cutoff", param::filter (0, param::cutoff) }, { "filter", param::filter (0, param::cutoff) }, { "filter cutoff", param::filter (0, param::cutoff) }, { "reso", param::filter (0, param::reso) }, { "resonance", param::filter (0, param::reso) }, { "drive", param::filter (0, param::drive) },
                                                                      { "attack", param::env (0, param::attack) }, { "decay", param::env (0, param::decay) }, { "sustain", param::env (0, param::sustain) }, { "release", param::env (0, param::release) }, { "glide", param::glide }, { "portamento", param::glide }, { "wobble", param::lfo (0, param::rate) },
                                                                      { "speed", param::lfo (0, param::rate) }, { "rate", param::lfo (0, param::rate) }, { "lfo speed", param::lfo (0, param::rate) }, { "detune", param::osc (0, param::detune) }, { "unison", param::osc (0, param::unison) }, { "position", param::osc (0, param::pos) }, { "warp", param::osc (0, param::warp) },
                                                                      { "noise", param::noise + 1 }, { "sub level", param::sub + 1 }, { "width", param::osc (0, param::width) }, { "macro 1", param::macros }, { "macro 2", param::macros + 1 }, { "macro 3", param::macros + 2 }, { "macro 4", param::macros + 3 } };
        for (const auto& [called, index] : usual)
            offer (called, index, 0.0);
        for (int m = 0; m < param::numMacros; ++m)
            offer (patch.macros[(size_t) m], param::macros + m, 0.01);
        for (int i = 0; i < param::count; ++i)
            offer (paramLabel (patch, i), i, -0.01);
        if (best >= 0)
            return turnSynth (best, 1.0);
    }

    // Or any knob of an effect that's on it
    if (effects != nullptr)
        for (auto e = effects->rbegin(); e != effects->rend(); ++e)
            for (size_t i = 0; i < EffectInfo::get (e->type).params.size(); ++i)
                if (alike (knob, EffectInfo::get (e->type).params[i].label) > 0.78 || (has (knob, "wet|amount") && (int) i == EffectInfo::get (e->type).mixParam))
                    return turnEffect (*effects, 1.0, e->type, (int) i);
    return ask (name() + " has no \"" + knob + "\" knob");
}

} // namespace deadbeat::assistant
