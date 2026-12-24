#pragma once
#include "Sample.h"

namespace cw
{
/** What a file's name says about it. Producers usually tag packs well, so this outranks detection. */
struct NameInfo
{
    double bpm = 0;
    bool bpmCertain = false;    // "92bpm"; a bare "92" is only a guess, checked against the length
    int key = key::none;
    bool saysOneShot = false, saysLoop = false;
};

NameInfo parseName (const juce::String& name);

/** True when the length is a whole number of beats, as a cut loop's is. */
bool fitsWholeBeats (double seconds, double bpm);

/** The agreed rule: a name or folder hint wins, then length. Uses only stored fields,
    so changing the cutoff re-sorts the whole library without reading any audio again. */
SoundClass classify (const Sample&, double oneShotSeconds);
}
