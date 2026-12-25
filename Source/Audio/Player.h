#pragma once
#include "MidiPreview.h"
#include "../Core/Sample.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <functional>

namespace cw
{
/** Loads one file at a time and plays it. Use from the message thread only. */
class Player
{
public:
    Player();
    ~Player();

    /** Opens the default output, or the one the user chose before. Returns an error message or nothing. */
    juce::String openDevice (const juce::XmlElement* saved);
    juce::AudioDeviceManager& getDevices()  { return devices; }

    /** Reads the file in the background, since a sleeping or busy drive can take seconds.
        "done" gets false when the file cannot be previewed. A newer load() cancels an older one. */
    void load (const Sample&, std::function<void (bool playable)> done);
    void clear();
    const std::vector<MidiNote>& getNotes() const { return notes; }
    std::function<void (bool busy)> onDiskUse;      // called from both threads around each read
    void requestStop()                      { ++request; }
    void play (bool fromStart);
    void stop();
    bool isPlaying() const                  { return transport.isPlaying(); }
    bool isLoaded() const                   { return source != nullptr; }
    double getLength() const                { return length; }
    double getPosition() const;
    void setPosition (double seconds);
    void setLooping (bool);
    bool isLooping() const                  { return looping; }
    void setVolume (float gain)             { transport.setGain (gain); }

    bool setSoundFont (const juce::File&);  // an empty file returns to the built-in sounds
    juce::AudioFormatManager& getFormats()  { return formats; }

private:
    struct Clip
    {
        std::unique_ptr<juce::PositionableAudioSource> source;
        std::vector<MidiNote> notes;
        double length = 0, rate = 0;
        bool stream = false;
    };
    Clip open (const Sample&, int ticket, std::shared_ptr<SoundFont>);

    juce::AudioFormatManager formats;
    juce::AudioDeviceManager devices;
    juce::AudioSourcePlayer output;
    juce::TimeSliceThread readAhead { "Cratewell playback" };
    juce::AudioTransportSource transport;
    std::unique_ptr<juce::PositionableAudioSource> source;
    std::shared_ptr<SoundFont> soundFont;
    std::vector<MidiNote> notes;
    std::atomic<int> request { 0 };
    double length = 0;
    bool looping = false;
    juce::ThreadPool loader { juce::ThreadPoolOptions{}.withThreadName ("Cratewell loader").withNumberOfThreads (1) };
    JUCE_DECLARE_WEAK_REFERENCEABLE (Player)
};
}
