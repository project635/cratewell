#include "MidiPreview.h"
#include <algorithm>
#include <cmath>

#if JUCE_GCC || JUCE_CLANG
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wall"
 #pragma GCC diagnostic ignored "-Wfloat-equal"
 #pragma GCC diagnostic ignored "-Wextra"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wold-style-cast"
 #pragma GCC diagnostic ignored "-Wcast-align"
 #pragma GCC diagnostic ignored "-Wzero-as-null-pointer-constant"
 #pragma GCC diagnostic ignored "-Wuseless-cast"
#elif JUCE_MSVC
 #pragma warning (push, 0)
#endif
#define TSF_IMPLEMENTATION
#define TSF_NO_STDIO
#include "../../ThirdParty/tsf/tsf.h"
#if JUCE_GCC || JUCE_CLANG
 #pragma GCC diagnostic pop
#elif JUCE_MSVC
 #pragma warning (pop)
#endif

namespace cw
{
constexpr double twoPi = juce::MathConstants<double>::twoPi;

std::vector<MidiNote> readMidiNotes (const juce::File& file)
{
    std::vector<MidiNote> out;
    juce::FileInputStream in (file);
    juce::MidiFile midi;
    if (! in.openedOk() || ! midi.readFrom (in)) return out;
    midi.convertTimestampTicksToSeconds();
    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        auto track = *midi.getTrack (t);
        track.updateMatchedPairs();
        int program[17] {};
        for (auto* e : track)
        {
            const auto& m = e->message;
            if (m.isProgramChange()) program[m.getChannel()] = m.getProgramChangeNumber();
            if (! m.isNoteOn()) continue;
            const auto off = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() : m.getTimeStamp() + 0.25;
            out.push_back ({ m.getTimeStamp(), std::max (0.02, off - m.getTimeStamp()), m.getChannel(), m.getNoteNumber(), program[m.getChannel()], m.getFloatVelocity() });
        }
    }
    std::stable_sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.start < b.start; });
    return out;
}

std::shared_ptr<SoundFont> SoundFont::load (const juce::File& f)
{
    juce::MemoryBlock data;
    if (! f.loadFileAsData (data) || data.getSize() < 64) return {};
    auto* t = tsf_load_memory (data.getData(), (int) data.getSize());
    if (t == nullptr) return {};
    tsf_set_output (t, TSF_STEREO_INTERLEAVED, (int) MidiPreview::rate, -8.0f);
    tsf_set_max_voices (t, 128);
    return std::shared_ptr<SoundFont> (new SoundFont (t));
}
SoundFont::~SoundFont() { tsf_close (handle); }

//==============================================================================
MidiPreview::MidiPreview (std::vector<MidiNote> n, std::shared_ptr<SoundFont> f) : notes (std::move (n)), font (std::move (f))
{
    double end = 0;
    for (int i = 0; i < (int) notes.size(); ++i)
    {
        const auto& note = notes[(size_t) i];
        events.push_back ({ (juce::int64) (note.start * rate), i, true });
        events.push_back ({ (juce::int64) ((note.start + note.length) * rate), i, false });
        end = std::max (end, note.start + note.length);
    }
    // At the same instant, ends come before starts so repeated notes retrigger.
    std::stable_sort (events.begin(), events.end(), [] (auto& a, auto& b) { return a.at != b.at ? a.at < b.at : a.on < b.on; });
    total = (juce::int64) (end * rate);
    fontBuffer.resize (8192);
    silence();
}

size_t MidiPreview::firstEventAt (juce::int64 p) const
{
    return (size_t) (std::lower_bound (events.begin(), events.end(), p, [] (auto& e, juce::int64 at) { return e.at < at; }) - events.begin());
}

void MidiPreview::silence()
{
    for (auto& v : voices) v.active = false;
    if (font == nullptr) return;
    tsf_reset (font->get());
    tsf_channel_set_bank_preset (font->get(), 9, 128, 0);
}

void MidiPreview::setNextReadPosition (juce::int64 p)
{
    if (looping && total > 0) p %= total;
    if (p == position) return;
    position = std::max<juce::int64> (0, p);
    nextEvent = firstEventAt (position);
    silence();
}

void MidiPreview::start (const MidiNote& n)
{
    const bool drum = n.channel == 10;
    if (font != nullptr)
    {
        if (! drum) tsf_channel_set_presetnumber (font->get(), n.channel - 1, n.program, 0);
        tsf_channel_note_on (font->get(), n.channel - 1, n.note, n.velocity);
        return;
    }

    auto* v = &voices[0];
    for (auto& c : voices)
    {
        if (! c.active) { v = &c; break; }
        if (c.age > v->age) v = &c;                 // steal the oldest
    }
    *v = {};
    v->active = true; v->channel = n.channel; v->note = n.note; v->drum = drum;
    v->level = 0.05f + 0.26f * n.velocity * n.velocity;
    auto fade = [] (double seconds) { return std::exp (-6.9 / (seconds * rate)); };     // time to fall 60 dB

    if (! drum)
    {
        // Struck string: slightly stretched partials, with the high ones and high notes dying sooner.
        const auto f = 440 * std::pow (2.0, (n.note - 69) / 12.0);
        const auto ring = juce::jlimit (0.7, 9.0, 7.0 * std::pow (2.0, (48 - n.note) / 18.0));
        static const double partial[] { 1.0, 0.55, 0.32, 0.18, 0.1, 0.06 };
        for (int i = 0; i < 6; ++i)
        {
            const auto h = (i + 1) * std::sqrt (1 + 0.0004 * (i + 1) * (i + 1));
            if (f * h > rate * 0.45) break;
            v->step[i] = twoPi * f * h / rate;
            v->amp[i] = partial[i] * std::pow ((double) n.velocity, i * 0.35);      // harder is brighter
            v->decay[i] = fade (ring / (1 + i * 0.7));
        }
        v->release = (float) fade (0.35);
        return;
    }

    auto tone = [&] (int i, double hz, double amp, double seconds) { v->step[i] = twoPi * hz / rate; v->amp[i] = amp; v->decay[i] = fade (seconds); };
    auto noise = [&] (float amount, double seconds, float colour) { v->noise = amount; v->noiseDecay = (float) fade (seconds); v->noiseColour = colour; };
    switch (n.note)
    {
        case 35: case 36: tone (0, 50, 1.5, 0.5); v->sweep = 4; v->sweepTo = std::exp (-1 / (0.02 * rate)); noise (0.15f, 0.02, 0.6f); break;
        case 38: case 40: tone (0, 185, 0.6, 0.18); tone (1, 330, 0.3, 0.12); noise (0.8f, 0.28, 0.5f); break;
        case 37:          tone (0, 1700, 0.5, 0.05); tone (1, 480, 0.4, 0.05); break;
        case 39:          noise (0.9f, 0.25, 0.75f); tone (0, 1100, 0.15, 0.05); break;
        case 42: case 44: noise (0.5f, 0.07, 0.97f); break;
        case 46:          noise (0.5f, 0.5, 0.97f); break;
        case 41: case 43: case 45: case 47: case 48: case 50:
                          tone (0, 70 + (n.note - 41) * 14, 1.1, 0.5); v->sweep = 1.6; v->sweepTo = std::exp (-1 / (0.04 * rate)); break;
        case 49: case 52: case 55: case 57: noise (0.6f, 1.8, 0.92f); break;
        case 51: case 53: case 59:          noise (0.25f, 0.9, 0.97f); tone (0, 3100, 0.12, 0.8); tone (1, 4350, 0.09, 0.8); break;
        case 56:          tone (0, 560, 0.5, 0.25); tone (1, 845, 0.4, 0.25); break;
        default:          tone (0, 200 + (n.note - 54) * 22.0, 0.7, 0.2); noise (0.15f, 0.04, 0.8f); break;
    }
}

void MidiPreview::render (float* left, float* right, int samples)
{
    if (font != nullptr)
    {
        while (samples > 0)
        {
            const auto n = std::min (samples, (int) fontBuffer.size() / 2);
            tsf_render_float (font->get(), fontBuffer.data(), n, 0);
            for (int i = 0; i < n; ++i) { left[i] += fontBuffer[(size_t) i * 2]; right[i] += fontBuffer[(size_t) i * 2 + 1]; }
            left += n; right += n; samples -= n;
        }
        return;
    }
    for (auto& v : voices)
    {
        if (! v.active) continue;
        for (int s = 0; s < samples; ++s)
        {
            double x = 0, loud = 0;
            for (int i = 0; i < 6; ++i)
            {
                if (v.amp[i] <= 0) continue;
                x += std::sin (v.phase[i]) * v.amp[i];
                v.phase[i] += v.step[i] * v.sweep; if (v.phase[i] > twoPi) v.phase[i] -= twoPi;
                v.amp[i] *= v.decay[i]; loud += v.amp[i];
            }
            v.sweep = 1 + (v.sweep - 1) * v.sweepTo;
            if (v.noise > 1e-4f)
            {
                const auto w = random.nextFloat() * 2 - 1;
                x += (w - v.noiseLast * v.noiseColour) * v.noise;
                v.noiseLast = w; v.noise *= v.noiseDecay; loud += v.noise;
            }
            if (v.releaseAt > 0 && ! v.drum) v.level *= v.release;
            const auto attack = std::min (1.0f, (float) (++v.age) / 60.0f);      // about 1 ms, avoids a click
            const auto y = (float) x * v.level * attack;
            left[s] += y; right[s] += y;
            if (loud * v.level < 1e-4) { v.active = false; break; }
        }
    }
}

void MidiPreview::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    if (info.buffer->getNumChannels() == 0) return;
    juce::HeapBlock<float> spare;
    auto* left = info.buffer->getWritePointer (0, info.startSample);
    float* right = nullptr;
    if (info.buffer->getNumChannels() > 1) right = info.buffer->getWritePointer (1, info.startSample);
    else { spare.calloc (info.numSamples); right = spare; }

    for (int done = 0; done < info.numSamples;)
    {
        while (nextEvent < events.size() && events[nextEvent].at <= position)
        {
            const auto& e = events[nextEvent++];
            const auto& n = notes[(size_t) e.index];
            if (e.on) start (n);
            else if (font != nullptr) tsf_channel_note_off (font->get(), n.channel - 1, n.note);
            else for (auto& v : voices) if (v.active && v.releaseAt == 0 && v.note == n.note && v.channel == n.channel) { v.releaseAt = position; break; }
        }
        auto until = nextEvent < events.size() ? events[nextEvent].at : position + info.numSamples;
        if (looping && position < total) until = std::min (until, total);
        const auto n = (int) juce::jlimit<juce::int64> (1, info.numSamples - done, until - position);
        render (left + done, right + done, n);
        done += n; position += n;
        if (looping && total > 0 && position >= total) { position = 0; nextEvent = 0; }     // tails ring over the loop point
    }
}
}
