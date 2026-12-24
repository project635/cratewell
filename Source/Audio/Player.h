#pragma once
#include "MidiPreview.h"
#include "../Core/Sample.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>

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

    bool load (const Sample&);              // false when the file cannot be previewed
    void clear();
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
    juce::AudioFormatManager formats;
    juce::AudioDeviceManager devices;
    juce::AudioSourcePlayer output;
    juce::TimeSliceThread readAhead { "Cratewell playback" };
    juce::AudioTransportSource transport;
    std::unique_ptr<juce::PositionableAudioSource> source;
    std::shared_ptr<SoundFont> soundFont;
    double length = 0;
    bool looping = false;
};
}
