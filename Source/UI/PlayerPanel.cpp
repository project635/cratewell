#include "PlayerPanel.h"
#include "../Core/Analysis.h"

namespace cw
{
using juce::Graphics; using juce::String; using juce::Justification;

PlayerPanel::PlayerPanel (Player& p) : player (p)
{
    for (auto* c : std::initializer_list<juce::Component*> { &playButton, &loopButton, &half, &twice, &autoPlay, &volume }) { addAndMakeVisible (c); c->setWantsKeyboardFocus (false); }
    playButton.getProperties().set ("primary", true);
    playButton.onClick = [this] { togglePlay(); };
    loopButton.onClick = [this] { toggleLoop(); };
    half.setTooltip ("Halve the tempo, if it was heard in double time");
    twice.setTooltip ("Double the tempo, if it was heard in half time");
    half.onClick  = [this] { if (onScaleBpm) onScaleBpm (0.5); };
    twice.onClick = [this] { if (onScaleBpm) onScaleBpm (2.0); };
    autoPlay.setTooltip ("Play a file as soon as it is selected");
    autoPlay.setToggleState (true, juce::dontSendNotification);
    volume.setSliderStyle (juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    volume.setRange (0, 1); volume.setValue (0.8, juce::dontSendNotification);
    volume.setDoubleClickReturnValue (true, 0.8); volume.setTooltip ("Preview volume");
    volume.onValueChange = [this] { player.setVolume ((float) (volume.getValue() * volume.getValue())); };
    volume.onValueChange();
    clear();
}
PlayerPanel::~PlayerPanel() { ++*request; worker.removeAllJobs (true, 5000); }

void PlayerPanel::clear()
{
    ++*request; player.clear(); sample = {}; playable = false; peaks.clear(); loading = false;
    half.setVisible (false); twice.setVisible (false); playButton.setEnabled (false);
    setPlaying (false); repaint();
}

void PlayerPanel::updateDetails (const Sample& s)
{
    sample = s;
    half.setVisible (s.bpm > 0); twice.setVisible (s.bpm > 0);
    repaint();
}

void PlayerPanel::show (const Sample& s, bool play)
{
    const int ticket = ++*request;
    peaks.clear(); playable = false; loading = true;
    playButton.setEnabled (false);
    updateDetails (Sample (s));
    setPlaying (false);
    player.load (sample, [this, ticket, play] (bool ok)
    {
        loading = false; playable = ok;
        playButton.setEnabled (ok);
        if (ok && ! sample.isMidi()) readPeaks (ticket);
        if (ok && play) { player.play (true); setPlaying (true); }
        repaint();
    });
}

void PlayerPanel::readPeaks (int ticket)
{
    worker.addJob ([path = sample.path(), ticket, latest = request, weak = juce::WeakReference<PlayerPanel> (this)]
    {
        // Read the detailed waveform off the message thread; give up if another file was chosen.
        juce::AudioFormatManager formats; registerFormats (formats);
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (juce::File (path)));
        if (r == nullptr) return;
        constexpr int buckets = 2000;
        std::vector<juce::Range<float>> out ((size_t) buckets, juce::Range<float> (2, 2));
        const int channels = std::min (2, (int) r->numChannels), block = 65536;
        juce::AudioBuffer<float> b (channels, block);
        for (juce::int64 pos = 0; pos < r->lengthInSamples; pos += block)
        {
            if (*latest != ticket) return;
            const auto n = (int) std::min<juce::int64> (block, r->lengthInSamples - pos);
            r->read (&b, 0, n, pos, true, true);
            for (int i = 0; i < n; ++i)
            {
                auto& o = out[(size_t) ((pos + i) * buckets / r->lengthInSamples)];
                for (int c = 0; c < channels; ++c)
                {
                    const auto v = juce::jlimit (-1.0f, 1.0f, b.getReadPointer (c)[i]);
                    o = o.getStart() > 1.5f ? juce::Range<float> (v, v) : o.getUnionWith (v);
                }
            }
        }
        juce::MessageManager::callAsync ([weak, ticket, latest, data = std::move (out)]() mutable
        {
            if (weak != nullptr && *latest == ticket) { weak->peaks = std::move (data); weak->repaint(); }
        });
    });
}

void PlayerPanel::reload()      { if (sample.id != 0 && sample.isMidi()) show (Sample (sample), player.isPlaying()); }
void PlayerPanel::stopPlaying() { player.stop(); setPlaying (false); }
void PlayerPanel::togglePlay()
{
    if (! playable) return;
    if (player.isPlaying()) stopPlaying();
    else { player.play (false); setPlaying (true); }
}
void PlayerPanel::toggleLoop()
{
    player.setLooping (! player.isLooping());
    loopButton.setToggleState (player.isLooping(), juce::dontSendNotification);
}
void PlayerPanel::setPlaying (bool b)
{
    playButton.setIcon (b ? "stop" : "play");
    if (b) startTimerHz (40); else stopTimer();
    if (b != wasPlaying || b) { if (onPlayState) onPlayState (b ? sample.id : 0); }
    wasPlaying = b;
    repaint (view);
}
void PlayerPanel::timerCallback()
{
    if (! player.isPlaying() || (! player.isLooping() && player.getPosition() >= player.getLength() - 0.001)) { stopPlaying(); player.setPosition (0); }
    repaint (view);
}

void PlayerPanel::resized()
{
    auto r = getLocalBounds().reduced (14, 12);
    info = r.removeFromLeft (juce::jlimit (230, 330, getWidth() / 4));
    r.removeFromLeft (14);
    auto side = r.removeFromRight (150);
    r.removeFromRight (14);
    view = r;
    auto top = side.removeFromTop (44);
    playButton.setBounds (top.removeFromLeft (92)); top.removeFromLeft (8);
    loopButton.setBounds (top);
    side.removeFromTop (8);
    autoPlay.setBounds (side.removeFromTop (24));
    side.removeFromTop (6);
    volume.setBounds (side.removeFromTop (22));
    twice.setBounds (info.getRight() - 34, info.getY() + 31, 34, 22);
    half.setBounds (info.getRight() - 72, info.getY() + 31, 34, 22);
}

void PlayerPanel::paint (Graphics& g)
{
    const auto& t = theme();
    g.fillAll (t.panel);
    g.setColour (t.line); g.fillRect (0, 0, getWidth(), 1);

    const auto box = view.toFloat();
    g.setColour (t.back); g.fillRoundedRectangle (box, 6);
    g.setColour (t.line); g.drawRoundedRectangle (box.reduced (0.5f), 6, 1);

    if (sample.id == 0)
    {
        g.setColour (t.soft); g.setFont (uiFont (14));
        g.drawText ("Select a file to hear it", view, Justification::centred);
        return;
    }

    auto r = info;
    auto line = r.removeFromTop (24);
    drawBadge (g, sample, line.removeFromLeft (48).toFloat().withSizeKeepingCentre (46, 19));
    line.removeFromLeft (8);
    g.setColour (t.text); g.setFont (uiFont (16, true)); g.drawText (sample.name, line, Justification::centredLeft, true);

    r.removeFromTop (7);
    line = r.removeFromTop (22);
    g.setFont (uiFont (16)); g.setColour (t.accent);
    String main = sample.bpm > 0 ? formatBpm (sample.bpm) + " BPM" : "No BPM";
    if (sample.key >= 0) main << "   " << key::name (sample.key) << (key::camelot (sample.key).isNotEmpty() ? " (" + key::camelot (sample.key) + ")" : String());
    g.drawText (main, line.withTrimmedRight (half.isVisible() ? 78 : 0), Justification::centredLeft, true);

    r.removeFromTop (6);
    g.setFont (uiFont (13)); g.setColour (t.soft);
    juce::StringArray a, b;
    a.add (className (sample.soundClass)); a.add (formatLength (sample.length));
    if (sample.isMidi())
    {
        // The last note usually stops just short of the bar line, so count the bar it is in.
        if (const auto bars = (int) std::ceil (sample.bars - 0.05); bars > 0) a.add (String (bars) + (bars == 1 ? " bar" : " bars"));
        if (sample.timeSignature.isNotEmpty()) a.add (sample.timeSignature);
        b.add (String (sample.notes) + " notes"); b.add (String (sample.midiChannels) + (sample.midiChannels == 1 ? " channel" : " channels"));
        if (sample.tracks > 1) b.add (String (sample.tracks) + " tracks");
    }
    else if (sample.sampleRate > 0)
    {
        a.add (String (sample.sampleRate / 1000.0, 1).replace (".0", "") + " kHz"); if (sample.bits > 0) a.add (String (sample.bits) + "-bit");
        a.add (sample.channels == 1 ? "mono" : sample.channels == 2 ? "stereo" : String (sample.channels) + " ch");
        if (sample.loudness > -99) b.add (String (sample.loudness, 1) + " LUFS");
        if (sample.peakDb > -99)   b.add ("peak " + String (sample.peakDb, 1) + " dB");
    }
    b.add (juce::File::descriptionOfSizeInBytes (sample.size));
    const auto dot = String::fromUTF8 ("  \xc2\xb7  ");
    g.drawText (a.joinIntoString (dot), r.removeFromTop (19), Justification::centredLeft, true);
    g.drawText (b.joinIntoString (dot), r.removeFromTop (19), Justification::centredLeft, true);

    if (loading) { g.setColour (t.soft); g.setFont (uiFont (14)); g.drawText ("Loading...", view, Justification::centred); return; }
    if (! playable)
    {
        g.setFont (uiFont (14)); g.drawText (sample.isMidi() ? "This MIDI file has no readable notes" : "No preview for this file type, but you can still drag it into your DAW", view, Justification::centred);
        return;
    }
    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (view.reduced (1));
    if (sample.isMidi()) paintNotes (g, box.reduced (2, 8)); else paintWave (g, box.reduced (2, 8));

    const auto x = box.getX() + 2 + (float) (player.getPosition() / std::max (0.001, player.getLength())) * (box.getWidth() - 4);
    g.setColour (t.text); g.fillRect (x - 0.75f, box.getY(), 1.5f, box.getHeight());
}

void PlayerPanel::paintWave (Graphics& g, juce::Rectangle<float> r)
{
    const auto colour = badgeColour (sample);
    g.setColour (colour.withAlpha (0.25f)); g.fillRect (r.getX(), r.getCentreY() - 0.5f, r.getWidth(), 1.0f);
    if (peaks.empty()) return;
    // Quiet files are drawn larger so their shape is visible; the peak figure shows the real level.
    float top = 0.02f;
    for (auto p : peaks) if (p.getStart() < 1.5f) top = std::max ({ top, -p.getStart(), p.getEnd() });
    const auto scale = r.getHeight() / 2 / top;
    const int w = (int) r.getWidth();
    juce::RectangleList<float> bars;
    juce::Range<float> last (0, 0);
    for (int x = 0; x < w; ++x)
    {
        const auto a = (size_t) x * peaks.size() / (size_t) w, b = std::max (a + 1, (size_t) (x + 1) * peaks.size() / (size_t) w);
        auto range = last; bool any = false;
        for (auto i = a; i < b && i < peaks.size(); ++i)
            if (peaks[i].getStart() < 1.5f) { range = any ? range.getUnionWith (peaks[i]) : peaks[i]; any = true; }
        last = range;
        const auto y0 = r.getCentreY() - range.getEnd() * scale, y1 = r.getCentreY() - range.getStart() * scale;
        bars.addWithoutMerging ({ r.getX() + (float) x, y0, 1.0f, std::max (1.0f, y1 - y0) });
    }
    g.setColour (colour); g.fillRectList (bars);
}

void PlayerPanel::paintNotes (Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    const auto len = std::max (0.01, player.getLength());
    if (sample.bars > 0 && sample.bars < 200)       // from the file itself, so editing the BPM does not move them
    {
        g.setColour (t.line);
        for (int bar = 1; bar < sample.bars - 0.01; ++bar) g.fillRect (r.getX() + (float) (bar / sample.bars) * r.getWidth(), r.getY(), 1.0f, r.getHeight());
    }
    int lo = 127, hi = 0;
    for (auto& n : player.getNotes()) { lo = std::min (lo, n.note); hi = std::max (hi, n.note); }
    const int span = std::max (12, hi - lo + 1), base = (hi + lo + 1) / 2 - span / 2;
    const auto h = r.getHeight() / (float) span;
    const auto colour = badgeColour (sample);
    for (auto& n : player.getNotes())
    {
        const juce::Rectangle<float> box (r.getX() + (float) (n.start / len) * r.getWidth(), r.getBottom() - (float) (n.note - base + 1) * h,
                                          std::max (2.0f, (float) (n.length / len) * r.getWidth() - 1), std::max (2.0f, h - 1));
        g.setColour (colour.withRotatedHue ((float) (n.channel - 1) * 0.11f).withAlpha (0.45f + 0.55f * n.velocity));
        g.fillRoundedRectangle (box, std::min (2.0f, h / 3));
    }
}

void PlayerPanel::mouseMove (const juce::MouseEvent& e)
{
    const bool overName = sample.id != 0 && info.contains (e.getPosition());
    setMouseCursor (overName ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    setTooltip (overName ? "Drag from here into your DAW" : String());
}
void PlayerPanel::mouseDown (const juce::MouseEvent& e)
{
    seeking = playable && view.contains (e.getPosition()); draggingOut = false;
    if (seeking) mouseDrag (e);
}
void PlayerPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (seeking)
    {
        player.setPosition ((e.position.x - (float) view.getX()) / (float) view.getWidth() * player.getLength());
        repaint (view);
    }
    else if (! draggingOut && sample.id != 0 && info.contains (e.getMouseDownPosition()) && e.mouseWasDraggedSinceMouseDown())
    {
        draggingOut = true;
        if (onDrag) onDrag();
    }
}
}
