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
    loader.removeAllJobs (true, -1);
}

juce::String Player::openDevice (const juce::XmlElement* saved)
{
    const auto error = devices.initialise (0, 2, saved, true);
    devices.addAudioCallback (&output);
    return error;
}

void Player::clear()
{
    ++request;
    transport.stop();
    transport.setSource (nullptr);
    source.reset(); notes.clear();
    length = 0;
}

Player::Clip Player::open (const Sample& s, int ticket, std::shared_ptr<SoundFont> font)
{
    Clip c;
    const juce::File file (s.path());
    if (s.isMidi())
    {
        c.notes = readMidiNotes (file);
        if (c.notes.empty()) return c;
        auto midi = std::make_unique<MidiPreview> (c.notes, std::move (font));
        c.rate = MidiPreview::rate;
        c.length = (double) midi->getTotalLength() / c.rate;
        c.source = std::move (midi);
        return c;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0) return c;
    const auto samples = reader->lengthInSamples;
    c.rate = reader->sampleRate;
    c.length = (double) samples / c.rate;

    if (c.length < 20)
    {
        // Short files play from memory: instant start, and the file is not held open,
        // so a DAW or Explorer can move or replace it while it is selected here.
        juce::AudioBuffer<float> data (std::min (2, (int) reader->numChannels), (int) samples);
        for (int at = 0; at < (int) samples; at += 65536)
        {
            if (request != ticket) return {};
            reader->read (&data, at, std::min (65536, (int) samples - at), at, true, true);
        }
        c.source = std::make_unique<juce::MemoryAudioSource> (data, true, false);
    }
    else
    {
        c.source = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);
        c.stream = true;
    }
    return c;
}

void Player::load (const Sample& s, std::function<void (bool)> done)
{
    clear();
    const int ticket = request;
    juce::WeakReference<Player> weak (this);
    loader.addJob ([this, weak, s, ticket, font = soundFont, done = std::move (done)]() mutable
    {
        if (request != ticket) return;          // scrolled past before its turn came
        if (onDiskUse) onDiskUse (true);
        auto clip = std::make_shared<Clip> (open (s, ticket, std::move (font)));
        if (onDiskUse) onDiskUse (false);
        juce::MessageManager::callAsync ([weak, clip, ticket, done = std::move (done)]
        {
            if (weak == nullptr || weak->request != ticket) return;
            auto& p = *weak;
            if (clip->source == nullptr) return done (false);
            p.source = std::move (clip->source); p.notes = std::move (clip->notes); p.length = clip->length;
            p.source->setLooping (p.looping);
            p.transport.setSource (p.source.get(), clip->stream ? 65536 : 0, clip->stream ? &p.readAhead : nullptr, clip->rate, 2);
            done (true);
        });
    });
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
