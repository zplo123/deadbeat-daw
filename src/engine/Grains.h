#pragma once

#include "Wavetables.h"

namespace deadbeat
{

// Cuts any sound into a graintable: a row of single cycles, each taken from a little later on, with their starts lined up so one
// flows into the next. A sound without a clear pitch is cut into even pieces instead. Null if it's too short or silent.
WavetablePtr makeGrains (const float* sound, int count, double rate);

// The pitch of part of a sound in Hz, or 0 if there isn't a clear one
double findPitch (const float* sound, int count, double rate);

} // namespace deadbeat
