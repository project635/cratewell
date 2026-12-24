#pragma once
#include <juce_core/juce_core.h>
#include <vector>

namespace cw
{
/** How a file is meant to be used. The One-Shots view is simply every row with oneShot. */
enum class SoundClass { oneShot, loop, midi, other };

/** Where a BPM or key came from, so the user can judge how far to trust it. */
enum class Origin { none, fileName, metadata, analysis, user };

/** Musical key: 0-11 major, 12-23 minor, 24-35 a single note with no mode, -1 unknown. */
namespace key
{
    constexpr int none = -1;
    juce::String name (int key);            // "C maj", "F# min", "G"
    juce::String camelot (int key);         // "8B"; empty for single notes
    int parse (const juce::String& text);   // accepts "Cm", "F# min", "Bb major", "8A", "G"
}

struct Sample
{
    juce::int64 id = 0;
    juce::String path, name, folder, ext;   // name has no extension; ext is lower case without the dot
    juce::int64 size = 0, modified = 0;     // modified in ms since 1970
    bool analysed = false, failed = false, favourite = false;

    double length = 0;                      // seconds
    double bpm = 0;
    Origin bpmOrigin = Origin::none, keyOrigin = Origin::none;
    int key = key::none;
    SoundClass soundClass = SoundClass::other;
    bool classByUser = false;

    int sampleRate = 0, bits = 0, channels = 0;
    float peakDb = -100, loudness = -100;   // dBFS and LUFS

    int notes = 0, tracks = 0, midiChannels = 0;
    double bars = 0;
    juce::String timeSignature;

    /** Audio: 96 peak heights. MIDI: up to 96 notes as start, length, pitch. All values 0-255. */
    std::vector<juce::uint8> thumb;

    bool isMidi() const         { return ext == "mid" || ext == "midi"; }
    juce::String badge() const;             // "WAV", "MIDI"...
};

/** Sets path and the name, folder and extension that come from it. */
void setPath (Sample&, const juce::String& fullPath);

/** File types that are indexed. Some are listed and draggable but cannot be decoded for preview. */
bool isSupported (const juce::String& extension);
juce::String className (SoundClass);
juce::String originName (Origin);
juce::String formatLength (double seconds);
juce::String formatBpm (double bpm);
}
