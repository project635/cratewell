#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>
#include <vector>

struct tsf;

namespace cw
{
struct MidiNote
{
    double start = 0, length = 0;   // seconds
    int channel = 1, note = 60, program = 0;
    float velocity = 1;
};

/** Reads the notes of a .mid file in seconds, ordered by start time. */
std::vector<MidiNote> readMidiNotes (const juce::File&);

/** A SoundFont loaded for MIDI preview. Shared so a file already playing keeps its sounds. */
class SoundFont
{
public:
    static std::shared_ptr<SoundFont> load (const juce::File&);     // null when it is not a usable .sf2
    ~SoundFont();
    tsf* get() const { return handle; }
private:
    explicit SoundFont (tsf* t) : handle (t) {}
    tsf* handle;
};

/** Plays a MIDI file as audio, using a SoundFont or the built-in piano and drum kit.
    It behaves like any audio file, so play, stop, seek and loop work the same for both. */
class MidiPreview final : public juce::PositionableAudioSource
{
public:
    static constexpr double rate = 44100.0;

    MidiPreview (std::vector<MidiNote>, std::shared_ptr<SoundFont>);

    void prepareToPlay (int, double) override {}
    void releaseResources() override {}
    void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;
    void setNextReadPosition (juce::int64) override;
    juce::int64 getNextReadPosition() const override    { return position; }
    juce::int64 getTotalLength() const override         { return total; }
    bool isLooping() const override                     { return looping; }
    void setLooping (bool b) override                   { looping = b; }

private:
    struct Voice
    {
        int channel = 1, note = 60; bool drum = false, active = false;
        juce::int64 age = 0, releaseAt = 0;
        double phase[6] {}, step[6] {}, amp[6] {}, decay[6] {}, sweep = 1, sweepTo = 1;
        float level = 1, noise = 0, noiseDecay = 1, noiseLast = 0, release = 1, noiseColour = 0;
    };
    struct Event { juce::int64 at; int index; bool on; };

    void start (const MidiNote&);
    void render (float* left, float* right, int samples);
    void silence();
    size_t firstEventAt (juce::int64) const;

    std::vector<MidiNote> notes;
    std::vector<Event> events;
    std::shared_ptr<SoundFont> font;
    std::vector<Voice> voices = std::vector<Voice> (48);
    std::vector<float> fontBuffer;
    juce::Random random;
    juce::int64 position = 0, total = 0;
    size_t nextEvent = 0;
    bool looping = false;
};
}
