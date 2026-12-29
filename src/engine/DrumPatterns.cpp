#include "DrumPatterns.h"

namespace deadbeat
{

std::array<DrumRow, numPads> DrumPattern::getRows() const
{
    std::array<DrumRow, numPads> made;
    for (size_t r = 0; r < rows.size(); ++r)
    {
        const auto text = juce::String (rows[r]).removeCharacters (" ");
        if (text.isEmpty())
            continue;
        jassert (text.length() % bars == 0 && std::find (DrumRow::grids.begin(), DrumRow::grids.end(), text.length() / bars) != DrumRow::grids.end());
        made[r].steps = text.length() / bars;
        for (int i = 0; i < text.length(); ++i)
            made[r].set (i, text[i] == 'x' ? 1 : juce::jlimit (0, (int) DrumRow::maxRoll, text.substring (i, i + 1).getIntValue()));
    }
    return made;
}

void DrumPattern::putInto (Pattern& p) const
{
    p.rows = getRows();
    for (auto& row : p.rows)
    {
        const auto once = row;
        for (int i = bars * row.steps; i < p.bars * row.steps; ++i)
            row.set (i, once.get (i % (bars * row.steps)));
        for (int i = (int) row.hits.size(); --i >= p.bars * row.steps;)
            row.set (i, 0);
    }
}

const std::vector<DrumGenre>& DrumGenre::all()
{
    static const std::vector<DrumGenre> genres {
        { "Hip hop", {
            { "Head nod", 1,   { "x... ..x. ..x. ....", ".... x... .... x...", "", "x.x. x.x. x.x. x.x.", "", "" } },
            { "Bounce", 2,     { "x..x ..x. .... ..x. x..x ..x. ..x. ....", "", ".... x... .... x... .... x... .... x..x", "x.x. x.x. x.x. x.xx x.x. x.x. x.x. x.2.", ".... .... .... .... .... .... .... ..x.", "" } },
            { "Club", 1,       { "x..x ..x. ..x. ....", "", ".... x... .... x...", "xxxx xxxx xxxx xxxx", "", ".... .... ...x ..x." } },
            { "West coast", 2, { "x..x ..x. x... ..x. x..x ..x. x.x. ....", "", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "..x. .... .... .... ..x. .... .... ....", "x... x... x... x... x... x... x... x.x." } },
            { "Half time", 2,  { "x... ..x. .... ..x. x... .x.. ...x ....", ".... .... x... .... .... .... x... ....", "", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.xx", ".... .... .... ..x. .... .... .... ....", "" } },
            { "Swagger", 2,    { "x.x. .... ..x. .x.. x.x. ...x ..x. ....", ".... x... .... x... .... x... .... x...", ".... x... .... x... .... x... .... x...", "x.xx x.x. x.xx x.x. x.xx x.x. x.xx x.x.", "", ".... ..x. .... .... .... ..x. .... .x.x" } } } },

        { "Boom bap", {
            { "Golden era", 2, { "x... ..x. ..x. .... x.x. ...x ..x. ....", ".... x... .... x... .... x... .... x...", "", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", ".... .... .... ..x. .... .... .... ....", "" } },
            { "Dusty", 2,      { "x..x .... ..xx .... x..x .... ..x. ..x.", ".... x... .... x... .... x... .... x..x", "", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x...", ".... .... .... .... .... .... .... ..x.", "" } },
            { "Swing", 1,      { "x.... ....x ..", "... x.. ... x..", "", "x.x x.x x.x x.x", "", "" } },
            { "Stomp", 1,      { "xx.. .... x.x. ....", ".... x... .... x...", ".... x... .... x...", "x.x. x.x. x.x. x.x.", "", "" } },
            { "Loose", 2,      { "x... ...x ..x. .... x... ..xx .x.. ....", ".... x..x .... x... .... x..x .... x...", "", "x.x. x.xx x.x. x.x. x.x. x.xx x.x. x.x.", "", "" } },
            { "Ride out", 2,   { "x.x. .... .xx. .... x.x. .... .x.x ....", ".... x... .... x... .... x... .... x.xx", "", "x... x... x... x... x... x... x... x...", "..x. ..x. ..x. ..x. ..x. ..x. ..x. ....", "" } } } },

        { "Trap", {
            { "Standard", 2,   { "x... .... ..x. .... x... ...x ..x. ....", "", ".... .... x... .... .... .... x... ....", "x.x. x.x. x.x. x.2. x.x. x.x. x.x. 3.x.", "", "" } },
            { "Rolling", 2,    { "x..x .... ..x. ..x. x..x .... ..x. ....", "", ".... .... x... .... .... .... x... ....", "xxxx x.2. xxxx x.x. xxxx x.3. x.xx 2.4.", ".... .... .... .... .... .... .... ..x.", "" } },
            { "Bouncy", 2,     { "x..x ..x. ..x. ..x. x..x ..x. .... ....", "", ".... .... x... .... .... .... x... ..x.", "x.xx x.xx x.xx x.x2 x.xx x.xx x.xx 2.2.", "", ".... x... .... .x.. .... x... .... ...." } },
            { "Triplets", 2,   { "x... .... ..x. .... x... ...x ..x. ....", "", ".... .... x... .... .... .... x... ....", "x.x.x. x.x.x. x.x.x. xxxxxx x.x.x. x.x.x. xxxxxx x.x.x.", "", "" } },
            { "Dark", 2,       { "x... .... .... ..x. ..x. .... .... ....", ".... .... x... .... .... .... x... ....", ".... .... x... .... .... .... x... ....", "x... x... x... x.2. x... x... x.4. x...", ".... .... .... .... .... .... .... x...", ".... ..x. .... .... .... ..x. .... ...." } },
            { "Hard", 2,       { "x.x. ...x ..x. .x.. x.x. ...x ..x. x...", "", ".... .... x... .... .... .... x... .x..", "2.x. x.2. x.x. 2.x. x.3. x.x. 2.x. 4.4.", "..x. .... .... .... ..x. .... .... ....", "" } } } },

        { "Drill", {
            { "Slide", 2,      { "x... .... ...x .... ..x. ...x ..x. ....", "", ".... .... x... .... .... .... .... x...", "x..x ..x. x..x ..x. x..x ..x. x..x ..x.", "", "" } },
            { "Switch up", 2,  { "x..x .... ..x. .... x..x ..x. ...x ....", "", ".... .... x... .... .... .... .... x...", "x..x ..x. x..x ..2. x..x ..x. x..x ..3.", ".... .... .... .... ..x. .... .... ....", "" } },
            { "Block", 2,      { "x... ..x. .... ..x. .x.. ..x. ..x. ....", ".... .... x... .... .... .... .... x...", ".... .... x... .... .... .... .... x...", "x.xx .xx. x.xx .xx. x.xx .xx. x.xx .22.", "", "" } },
            { "Triplets", 2,   { "x... .... ...x .... ..x. .... ..x. ....", "", ".... .... x... .... .... .... .... x...", "x.x x.x x.x xxx x.x x.x xxx x.x", "", "" } },
            { "Bronx", 2,      { "x..x ..x. ...x ..x. x..x ..x. ..x. .x..", "", ".... .... x... .... .... .... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "...x .... ..x. .... ...x .... ..x. ....", "" } },
            { "Ghost", 2,      { "x... .... .... ..x. .... ...x .... ....", "...x .... .... ..x. ...x .... .x.. ....", ".... .... x... .... .... .... .... x...", "x..x ..x. x..x ..x. x..x ..x. x..2 ..x.", "", ".... .x.. .... .... .... .x.. .... ..x." } } } },

        { "Phonk", {
            { "Drift", 1,      { "x..x ..x. ..x. ....", "", ".... x... .... x...", "x.x. x.x. x.x. x.x.", "", "x..x ..x. x.x. .x.x" } },
            { "Midnight", 2,   { "x..x ..x. x... ..x. x..x ..x. ..x. ....", "", ".... x... .... x... .... x... .... x...", "xxxx xxxx xxxx xx2x xxxx xxxx xxxx 2x2x", "", "x.x. .x.x ..x. x... x.x. .x.x x.x. xx.." } },
            { "Memphis", 2,    { "x... ..x. .x.. .... x... ..x. .xx. ....", ".... x... .... x... .... x... .... x...", "", "x.x. x.x. x.x. x.2. x.x. x.x. x.x. 3.3.", "", "x... x.x. x... x... x... x.x. x..x ..x." } },
            { "Four", 1,       { "x... x... x... x...", "", ".... x... .... x...", "xxxx xxxx xxxx xxxx", "..x. ..x. ..x. ..x.", "x..x ..x. ..x. x.x." } },
            { "Aggressive", 2, { "x..x x.x. ..x. x... x..x x.x. ..x. x.xx", "", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "..x. .... ..x. .... ..x. .... ..x. ....", "x.xx .xx. x.xx .x.. x.xx .xx. x.x. xxx." } },
            { "Slowed", 2,     { "x... .... ..x. .... x... ...x ..x. ....", "", ".... .... x... .... .... .... x... ....", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. 2.2.", "", "x..x .... x..x .... x..x .... x.x. x..." } } } },

        { "Lo-fi", {
            { "Study", 2,      { "x... ...x ..x. .... x... ...x .... ..x.", ".... x... .... x... .... x... .... x...", "", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x...", "", "" } },
            { "Rainy day", 2,  { "x... .... ..x. .... x..x .... ..x. ....", ".... x... .... x... .... x... .... x...", "", "x... x.x. x... x.x. x... x.x. x... x...", ".... .... .... .... .... .... .... ..x.", "..x. .... .... .x.. ..x. .... .... ...." } },
            { "Swung", 1,      { "x.. ..x ..x ...", "... x.. ... x..", "", "x.x x.x x.x x.x", "", "" } },
            { "Lazy", 2,       { "x... .... .x.. .... x... ..x. .x.. ....", ".... x... .... x... .... x... .... x...", "", "x.x. x... x.x. x... x.x. x... x.x. x.x.", "", ".... ..x. .... .... .... ..x. .... ..x." } },
            { "Half asleep", 2, { "x... .... ...x .... ..x. .... .... ....", ".... .... x... .... .... .... x... ....", "", "x... x... x... x... x... x... x... x.x.", "", ".... x... .... ..x. .... x... .... ...." } },
            { "Tape loop", 2,  { "x..x ..x. .... .... x..x .... ..x. ....", ".... x... .... x... .... x... .... x..x", "", "xxx. x.x. xxx. x.x. xxx. x.x. xxx. x.x.", "", "" } } } },

        { "R&B", {
            { "Smooth", 2,     { "x... .... ..x. .... x... ...x ..x. ....", "", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.xx", "", ".... ..x. .... .... .... ..x. .... .x.." } },
            { "Slow jam", 2,   { "x..x .... ..x. .... x..x ..x. ..x. ....", ".... x... .... x... .... x... .... x...", ".... x... .... x... .... x... .... x...", "x.xx x.xx x.xx x.xx x.xx x.xx x.xx x.2.", "", "" } },
            { "Late night", 2, { "x... ..x. .... .... x... ..x. ...x ....", "", ".... .... x... .... .... .... x... ....", "x.x. x.x. x.x. 2.x. x.x. x.x. x.x. x.3.", ".... .... .... ..x. .... .... .... ....", "...x .... ..x. .... ...x .... ..x. ...." } },
            { "New jack", 2,   { "x..x ..x. ..x. ..x. x..x ..x. .xx. ....", ".... x... .... x... .... x... .... x.xx", "", "x.xx x.xx x.xx x.xx x.xx x.xx x.xx x.xx", "", "..x. .... ..x. .... ..x. .... ..x. ...." } },
            { "Triplet soul", 1, { "x.. ..x ..x ...", "... x.. ... x..", "... x.. ... x..", "xxx xxx xxx xxx", "", "" } },
            { "Off centre", 2, { "x..x .... .x.. ..x. ..x. .... .x.. ....", ".... x... .... x... .... x... .... x...", "", "x.x. xx.x x.x. xx.x x.x. xx.x x.x. x...", "", ".... .... ..x. .... .... .... ..x. .x.." } } } },

        { "Pop", {
            { "Radio", 1,      { "x... ..x. x... ....", ".... x... .... x...", "", "x.x. x.x. x.x. x.x.", "", "" } },
            { "Anthem", 2,     { "x... x... x... x... x... x... x... x.x.", ".... x... .... x... .... x... .... x...", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "", "" } },
            { "Tropical", 2,   { "x..x ..x. x..x ..x. x..x ..x. x..x ..x.", "", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "", "..x. .x.. ..x. .x.. ..x. .x.. ..x. x.x." } },
            { "Synth pop", 1,  { "x... .... x.x. ....", ".... x... .... x...", ".... x... .... x...", "xxxx xxxx xxxx xxxx", ".... .... .... ..x.", "" } },
            { "Ballad", 2,     { "x... .... ..x. .... x... .... x.x. ....", ".... .... x... .... .... .... x... ....", "", "x... x... x... x... x... x... x... x...", "", ".... ..x. .... ..x. .... ..x. .... ..x." } },
            { "Stadium", 2,    { "x.x. .... x.x. .... x.x. .... x.x. ....", ".... x... .... x... .... x... .... x...", ".... x... .... x... .... x... .... x.xx", "", "", "" } } } },

        { "House", {
            { "Classic", 1,    { "x... x... x... x...", "", ".... x... .... x...", "xxxx xxxx xxxx xxxx", "..x. ..x. ..x. ..x.", "" } },
            { "Deep", 2,       { "x... x... x... x... x... x... x... x...", "", ".... x... .... x... .... x... .... x..x", "..x. ..x. ..x. ..xx ..x. ..x. ..x. ..xx", "", "...x ..x. .x.. x... ...x ..x. .x.. ...." } },
            { "Tech", 2,       { "x... x... x... x... x... x... x... x.x.", "", ".... x... .... x... .... x... .... x...", "x.xx x.xx x.xx x.xx x.xx x.xx x.xx x.xx", "..x. ..x. ..x. ..x. ..x. ..x. ..x. ..x.", ".x.. ..x. .x.. x... .x.. ..x. .x.x .x.." } },
            { "Disco", 1,      { "x... x... x... x...", ".... x... .... x...", "", "x.x. x.x. x.x. x.x.", "..x. ..x. ..x. ..x.", "x.xx x.xx x.xx x.xx" } },
            { "Jackin", 2,     { "x... x... x... x..x x... x... x..x x...", "", ".... x... .... x... .... x..x .... x...", "..x. ..x. ..x. ..x. ..x. ..x. ..x. ..x.", "", "x..x ..x. ..x. x... x..x ..x. ..x. ...." } },
            { "Afro", 2,       { "x... x... x... x... x... x... x... x...", "", ".... x... .... x... .... x... .... x...", "x.xx x.xx x.xx x.xx x.xx x.xx x.xx x.xx", "", "x..x ..x. x.x. .xx. x..x ..x. x.x. xx.x" } } } },

        { "UK garage", {
            { "2-step", 1,     { "x... .... ..x. ....", ".... x... .... x...", "", "x.xx .xx. x.xx .xx.", "", "" } },
            { "Shuffle", 1,    { "x.. ... ..x ...", "... x.. ... x..", "", "x.x x.x x.x x.x", "", "..x ... x.. ..x" } },
            { "Skippy", 2,     { "x... ...x ..x. .... x... .... ..x. ..x.", "", ".... x... .... x... .... x... .... x...", "..xx ..x. x.x. ..xx ..xx ..x. x.x. ..x.", "", "...x .... .x.. ..x. ...x .... .x.. ...." } },
            { "4x4", 2,        { "x... x... x... x... x... x... x... x...", "", ".... x... .... x... .... x... .... x...", "..xx ..xx ..xx ..xx ..xx ..xx ..xx ..xx", "..x. ..x. ..x. ..x. ..x. ..x. ..x. ..x.", ".... ..x. .x.. .... .... ..x. .x.x ...." } },
            { "Speed", 2,      { "x... x... x... x... x... x... x..x ..x.", ".... x..x .... x... .... x..x .... x...", "", "x.x. x.xx x.x. x.xx x.x. x.xx x.x. x.xx", "..x. .... ..x. .... ..x. .... ..x. ....", "" } },
            { "Bassline", 2,   { "x..x .... ..x. .... x..x .... x.x. ....", ".... x... .... x... .... x... .... x..x", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "...x .... .... ..x. ...x .... .... ..x.", "" } } } },

        { "Techno", {
            { "Warehouse", 1,  { "x... x... x... x...", "", "", "", "..x. ..x. ..x. ..x.", "...x ..x. .x.. x..." } },
            { "Peak time", 2,  { "x... x... x... x... x... x... x... x.x.", "", ".... x... .... x... .... x... .... x..x", "xxxx xxxx xxxx xxxx xxxx xxxx xxxx xx2x", "..x. ..x. ..x. ..x. ..x. ..x. ..x. ..x.", "...x ..x. .x.. x... ...x ..x. .x.. x.x." } },
            { "Hypnotic", 2,   { "x... x... x... x... x... x... x... x...", "", "", "..xx ..xx ..xx ..xx ..xx ..xx ..xx ..xx", "", "x..x ..x. .x.. x..x ..x. .x.. x..x ..x." } },
            { "Acid", 1,       { "x... x... x... x...", "", ".... x... .... x...", "x.xx x.xx x.xx x.xx", "..x. ..x. ..x. ..x.", "..x. .... ..x. .x.." } },
            { "Broken", 2,     { "x... ..x. ..x. .... x..x .... ..x. .x..", "", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", ".... ..x. .... ..x. .... ..x. .... ..x.", ".x.. ...x .... x... .x.. ...x .... x.x." } },
            { "Hard", 2,       { "x... x... x... x... x... x... x... x.xx", "....  .... .... .... .... .... .... ..xx", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. 2.2.", "..x. ..x. ..x. ..x. ..x. ..x. ..x. ..x.", "" } } } },

        { "EDM", {
            { "Big room", 1,   { "x... x... x... x...", "", ".... x... .... x...", "", "..x. ..x. ..x. ..x.", "" } },
            { "Future bass", 2, { "x... .... ..x. .... x... ...x ..x. ....", ".... .... x... .... .... .... x... ....", ".... .... x... .... .... .... x... ....", "x.x. x.x. x.x. x.2. x.x. x.x. x.x. 2.4.", "", "" } },
            { "Festival trap", 2, { "x... .... x.x. .... x... ..x. ..x. ....", "", ".... .... x... .... .... .... x... ....", "x.x. x.x. 2.x. x.x. x.x. 4.x. x.x. 3.3.", "..x. .... .... .... ..x. .... .... ....", ".... x... .... x... .... x... .... x.x." } },
            { "Electro", 2,    { "x... x... x... x... x..x ..x. x... x.x.", ".... x... .... x... .... x... .... x...", "", "x.xx x.xx x.xx x.xx x.xx x.xx x.xx x.xx", "..x. ..x. ..x. ..x. .... .... ..x. ....", "" } },
            { "Build up", 4,   { "x... x... x... x... x... x... x... x... x.x. x.x. x.x. x.x. .... .... .... ....", "x... x... x... x... x.x. x.x. x.x. x.x. xxxx xxxx xxxx xxxx 2222 2222 3333 4444", "", "", "", "" } },
            { "Slap", 2,       { "x... x... x... x... x... x... x... x...", "", ".... x... .... x... .... x... .... x.xx", "..x. ..x. ..x. ..x. ..x. ..x. ..x. ..x.", "", "x.x. .x.x ..x. x... x.x. .x.x .x.x x..." } } } },

        { "Dubstep", {
            { "Riddim", 2,     { "x... .... .... .... x... .... .... ..x.", ".... .... x... .... .... .... x... ....", ".... .... x... .... .... .... x... ....", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "", "" } },
            { "Tearout", 2,    { "x... ..x. .... ...x x..x .... .... ..x.", ".... .... x... .... .... .... x... ....", "", "x.xx x.x. x.xx x.x. x.xx x.x. x.xx x.2.", ".... .... .... x... .... .... .... ....", "" } },
            { "Deep 140", 2,   { "x... .... ..x. .... ..x. .... .... ....", ".... .... x... .... .... .... x... ....", "", "x.x x.x x.x x.x x.x x.x x.x x.x", "", ".... ..x. .... ..x. .... ..x. .... .x.." } },
            { "Triplet drop", 2, { "x.. ... ... ... x.. ..x ... ...", "... ... x.. ... ... ... x.. ...", "... ... x.. ... ... ... x.. ...", "x.x xxx x.x xxx x.x xxx x.x xxx", "", "" } },
            { "Briddim", 2,    { "x..x ..x. .... x... x..x ..x. .... x.x.", ".... .... x... .... .... .... x... ....", ".... .... x... .... .... .... x... ....", "..x. ..x. ..x. ..x. ..x. ..x. ..x. ..x.", "", "" } },
            { "Skank", 2,      { "x... .... ...x .... x... ..x. ...x ....", ".... .... x... .... .... .... x... ..x.", "", "..x. ..x. ..x. ..xx ..x. ..x. ..x. ..xx", "", "x..x ..x. .... .... x..x ..x. .... ...." } } } },

        { "Drum & bass", {
            { "Two-step", 1,   { "x... .... ..x. ....", ".... x... .... x...", "", "x.x. x.x. x.x. x.x.", "", "" } },
            { "Roller", 2,     { "x... .... ..x. .... x... .... ..x. ..x.", ".... x... .... x... .... x... .... x...", "", "xxxx xxxx xxxx xxxx xxxx xxxx xxxx xxxx", "", ".... ...x .x.. .... .... ...x .x.. ...." } },
            { "Jungle", 2,     { "x.x. .... ..xx .... x.x. .... ..x. ....", ".... x..x .x.. x..x .... x..x .x.. ..x.", "", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", ".... .... .... .... .... .... .... x...", "" } },
            { "Jump up", 2,    { "x... .... ..x. .... x..x .... ..x. ....", ".... x... .... x... .... x... .... x..x", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "..x. .... ..x. .... ..x. .... ..x. ....", "" } },
            { "Half time", 2,  { "x... .... .... ..x. ..x. .... .... ....", ".... .... x... .... .... .... x... ....", "", "x.xx x.xx x.xx x.xx x.xx x.xx x.xx 2.2.", "", ".... x... .... .x.. .... x... .... ..x." } },
            { "Liquid", 2,     { "x... .... ..x. .... x... ...x ..x. ....", ".... x... .... x... .... x... .... x...", "", "x.xx x.xx x.xx x.xx x.xx x.xx x.xx x.xx", "", "...x .... .x.. ..x. ...x .... .x.. ...." } } } },

        { "Jersey club", {
            { "Classic", 1,    { "x... x... x..x ..x.", "", ".... x... .... x...", "..x. ..x. ..x. ..x.", "", "" } },
            { "Bed squeak", 2, { "x... x... x..x ..x. x... x... x..x ..x.", "", ".... x... .... x... .... x... .... x...", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "", "..x. .x.. x..x .... ..x. .x.. x..x .x.." } },
            { "Drill club", 2, { "x... x... x..x ..x. x... x..x ..x. x...", "", ".... .... x... .... .... .... x... ....", "x..x ..x. x..x ..x. x..x ..x. x..x ..3.", "", "" } },
            { "Bounce", 2,     { "x... x..x ..x. ..x. x... x..x ..x. x.x.", "", ".... x... .... x... .... x... .... x..x", "xxxx xxxx xxxx xxxx xxxx xxxx xxxx xxxx", "..x. .... ..x. .... ..x. .... ..x. ....", "" } },
            { "Triplet kick", 1, { "x.. x.. x.x .x.", "", "... x.. ... x..", "x.x x.x x.x x.x", "", "" } },
            { "Philly", 2,     { "x.x. x... x..x ..x. x.x. x... x..x x.x.", ".... .... .... .... .... .... .... xxxx", ".... x... .... x... .... x... .... x...", "..x. ..x. ..x. ..x. ..x. ..x. ..x. ..x.", "", "" } } } },

        { "Reggaeton", {
            { "Dembow", 1,     { "x... x... x... x...", "...x ..x. ...x ..x.", "", "", "", "" } },
            { "Perreo", 2,     { "x... x... x... x... x... x... x... x.x.", "...x ..x. ...x ..x. ...x ..x. ...x ..xx", "", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "", "" } },
            { "Old school", 2, { "x... x... x... x... x... x... x... x...", "...x ..x. ...x ..x. ...x ..x. ...x ..x.", "", "xxxx xxxx xxxx xxxx xxxx xxxx xxxx xxxx", "", "x..x ..x. x..x ..x. x..x ..x. x..x .xx." } },
            { "Slow", 2,       { "x... .... x... .... x... .... x... ..x.", "", "...x ..x. ...x ..x. ...x ..x. ...x ..x.", "x.x. x.x. x.x. x.2. x.x. x.x. x.x. 2.2.", "", "" } },
            { "Latin trap", 2, { "x... ...x ..x. .... x... ...x ..x. ..x.", "", ".... .... x... .... .... .... x... ....", "x.x. x.2. x.x. x.x. x.x. x.2. x.x. 3.x.", "", "...x ..x. .... ..x. ...x ..x. .... ..x." } },
            { "Moombahton", 2, { "x... x... x... x... x... x... x... x..x", "...x ..x. ...x ..x. ...x ..x. ...x ..x.", "...x ..x. ...x ..x. ...x ..x. ...x ..x.", "x.xx x.xx x.xx x.xx x.xx x.xx x.xx x.xx", "..x. .... ..x. .... ..x. .... ..x. ....", "" } } } },

        { "Afrobeats", {
            { "Lagos", 2,      { "x... .... x... .... x... .... x..x ....", "...x ..x. .... x... ...x ..x. .... x...", "", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "", "x..x ..x. ..x. x... x..x ..x. ..x. x..." } },
            { "Sway", 2,       { "x..x .... x..x .... x..x .... x..x ..x.", "", ".... ..x. .... ..x. .... ..x. .... ..x.", "x.xx x.xx x.xx x.xx x.xx x.xx x.xx x.xx", "", "..x. x... x.x. .... ..x. x... x.x. .x.." } },
            { "Log drum", 2,   { "x... x... x... x... x... x... x... x...", "", ".... ..x. .... ..x. .... ..x. .... ..x.", "xxxx xxxx xxxx xxxx xxxx xxxx xxxx xxxx", "", "...x .x.. x..x ..x. ...x .x.. x.x. x..x" } },
            { "Highlife", 2,   { "x... ..x. x... ..x. x... ..x. x... ..x.", "...x .... ..x. .... ...x .... ..x. ....", "", "x.x. x.x. x.x. x.x. x.x. x.x. x.x. x.x.", "..x. .... .... .... ..x. .... .... ....", "x.xx .x.x .xx. x.x. x.xx .x.x .xx. x.x." } },
            { "Slow whine", 2, { "x... .... ..x. .... x... .... ..x. ....", "...x .... x... .... ...x .... x... ..x.", "", "x.x. x.xx x.x. x.x. x.x. x.xx x.x. x.x.", "", ".... ..x. ...x .... .... ..x. ...x .x.." } },
            { "6/8", 1,        { "x.. ..x x.. ...", "... x.. ... x..", "", "xxx xxx xxx xxx", "", "x.x .xx .x. x.x" } } } } };
    return genres;
}

const std::vector<DrumChoice>& DrumChoice::all()
{
    static const auto choices = []
    {
        std::vector<DrumChoice> list;
        for (const auto& genre : DrumGenre::all())
            for (const auto& pattern : genre.patterns)
                list.push_back ({ &genre, &pattern, pattern.getRows() });
        return list;
    }();
    return choices;
}

int DrumChoice::find (const Pattern& p)
{
    for (size_t i = 0; i < all().size(); ++i)
    {
        const auto& [genre, beat, rows] = all()[i];
        auto same = beat->bars <= p.bars;
        for (size_t r = 0; r < rows.size() && same; ++r)
        {
            const auto &wanted = rows[r], &row = p.rows[r];
            same = wanted.isEmpty() ? row.isEmpty() : wanted.steps == row.steps;
            for (int step = 0; step < p.bars * row.steps && same && ! wanted.isEmpty(); ++step)
                same = row.get (step) == wanted.get (step % (beat->bars * wanted.steps));
        }
        if (same)
            return (int) i;
    }
    return -1;
}

void randomize (Pattern& p, juce::Random& random)
{
    enum { kick, snare, clap, hat, openHat, perc };
    const auto isTriplet = [] (const std::array<DrumRow, numPads>& rows)
    {
        return std::any_of (rows.begin(), rows.end(), [] (const DrumRow& r) { return r.steps == 12 && ! r.isEmpty(); });
    };
    const auto before = p.rows;
    for (int attempt = 0; attempt < 20; ++attempt)
    {
        const auto& genre = DrumGenre::all()[(size_t) random.nextInt ((int) DrumGenre::all().size())];
        const auto pick = [&] { return &genre.patterns[(size_t) random.nextInt ((int) genre.patterns.size())]; };

        // The kick, snare and clap belong together. The rest can come from anywhere with the same feel.
        const auto* main = pick();
        main->putInto (p);
        const auto feel = isTriplet (main->getRows());
        const auto take = [&] (std::initializer_list<int> pads)
        {
            const auto* other = pick();
            if (isTriplet (other->getRows()) != feel)
                return;
            auto from = p;
            other->putInto (from);
            for (const auto pad : pads)
                p.rows[(size_t) pad] = from.rows[(size_t) pad];
        };
        take ({ hat, openHat });
        take ({ perc });
        if (random.nextInt (3) == 0)
            p.rows[perc].hits.clear();

        // Two bars at a time, a kick or two comes or goes off the beat, away from the snare and clap, and a hat may roll
        const auto length = juce::jmin (2, p.bars);
        auto& kicks = p.rows[kick];
        const auto change = [&] (DrumRow& row, int step, int times)
        {
            for (int bar = 0; bar < p.bars; bar += length)
                if (const auto at = bar * row.steps + step; at < p.bars * row.steps)
                    row.set (at, times);
        };
        for (int n = 1 + random.nextInt (2); --n >= 0;)
        {
            const auto step = random.nextInt (length * kicks.steps);
            const auto isTaken = [&] (int pad)
            {
                const auto& row = p.rows[(size_t) pad];
                return row.get (step * row.steps / kicks.steps) > 0;
            };
            if (step % (kicks.steps / 4) != 0 && ! isTaken (snare) && ! isTaken (clap))
                change (kicks, step, kicks.get (step) > 0 ? 0 : 1);
        }
        if (auto& hats = p.rows[hat]; hats.steps != 24 && random.nextBool())
            if (const auto step = random.nextInt (length * hats.steps); hats.get (step) == 1)
                change (hats, step, 2 + random.nextInt (2));

        if (p.rows != before && ! kicks.isEmpty() && DrumChoice::find (p) < 0)
            return;
    }
}

} // namespace deadbeat
