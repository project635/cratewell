#include "Player.h"
#include "../Core/Analysis.h"

namespace cw
{
Player::Player()
{
    registerFormats (formats);
    readAhead.startThread (juce::Thread::Priority::high);
    output.setSource (&transport);
}

Player::~Player()
{
    devices.removeAudioCallback (&output);
    output.setSource (nullptr);
    clear();
}

juce::String Player::openDevice (const juce::XmlElement* saved)
{
    const auto error = devices.initialise (0, 2, saved, true);
    devices.addAudioCallback (&output);
    return error;
}

void Player::clear()
{
    transport.stop();
    transport.setSource (nullptr);
    source.reset();
    length = 0;
}

bool Player::load (const Sample& s)
{
    clear();
    const juce::File file (s.path);
    if (s.isMidi())
    {
        auto notes = readMidiNotes (file);
        if (notes.empty()) return false;
        auto midi = std::make_unique<MidiPreview> (std::move (notes), soundFont);
        length = (double) midi->getTotalLength() / MidiPreview::rate;
        midi->setLooping (looping);
        source = std::move (midi);
        transport.setSource (source.get(), 0, nullptr, MidiPreview::rate, 2);
        return true;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0) return false;
    const auto rate = reader->sampleRate;
    const auto samples = reader->lengthInSamples;
    length = (double) samples / rate;
    const int channels = std::min (2, (int) reader->numChannels);

    if (length < 20)
    {
        // Short files play from memory: instant start, and the file is not held open,
        // so a DAW or Explorer can move or replace it while it is selected here.
        juce::AudioBuffer<float> data (channels, (int) samples);
        reader->read (&data, 0, (int) samples, 0, true, true);
        source = std::make_unique<juce::MemoryAudioSource> (data, true, looping);
        transport.setSource (source.get(), 0, nullptr, rate, 2);
    }
    else
    {
        source = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);
        source->setLooping (looping);
        transport.setSource (source.get(), 65536, &readAhead, rate, 2);
    }
    return true;
}

void Player::play (bool fromStart)
{
    if (source == nullptr) return;
    if (fromStart || transport.getCurrentPosition() >= length - 0.01) transport.setPosition (0);
    transport.start();
}

void Player::stop() { transport.stop(); }

double Player::getPosition() const
{
    const auto p = transport.getCurrentPosition();
    return looping && length > 0 ? std::fmod (p, length) : std::min (p, length);
}

void Player::setPosition (double s) { if (source != nullptr) transport.setPosition (juce::jlimit (0.0, std::max (0.0, length - 0.001), s)); }
void Player::setLooping (bool b)    { looping = b; if (source != nullptr) source->setLooping (b); }

bool Player::setSoundFont (const juce::File& f)
{
    if (f == juce::File()) { soundFont.reset(); return true; }
    auto loaded = SoundFont::load (f);
    if (loaded == nullptr) return false;
    soundFont = std::move (loaded);
    return true;
}
}
