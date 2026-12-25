#pragma once
#include "../Audio/Player.h"
#include "Theme.h"

namespace cw
{
/** Bottom bar: details of the chosen file, a large waveform or piano roll, and the transport. */
class PlayerPanel final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit PlayerPanel (Player&);
    ~PlayerPanel() override;

    void show (const Sample&, bool play);       // loads it, and plays when asked
    void updateDetails (const Sample&);         // same file, new tags
    void clear();
    void togglePlay();
    void toggleLoop();
    void stopPlaying();
    juce::int64 currentId() const               { return sample.id; }
    const Sample& current() const               { return sample; }
    void requestStop()                          { ++*request; player.requestStop(); }
    void reload();                              // after the MIDI sound changes

    juce::ToggleButton autoPlay { "Auto-play" };
    juce::Slider volume;

    std::function<void (juce::int64)> onPlayState;      // id now playing, or 0
    std::function<void (double)> onScaleBpm;            // 2 or 0.5
    std::function<void()> onDrag;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void setPlaying (bool);
    void readPeaks (int ticket);
    void paintWave (juce::Graphics&, juce::Rectangle<float>);
    void paintNotes (juce::Graphics&, juce::Rectangle<float>);

    Player& player;
    Sample sample;
    bool playable = false, loading = false, wasPlaying = false, seeking = false, draggingOut = false;
    std::vector<juce::Range<float>> peaks;
    juce::ThreadPool worker { juce::ThreadPoolOptions{}.withNumberOfThreads (1) };
    std::shared_ptr<std::atomic<int>> request = std::make_shared<std::atomic<int>> (0);
    juce::Rectangle<int> info, view;
    IconButton playButton { "play", "Play or stop (Space)" }, loopButton { "loop", "Loop (L)" };
    juce::TextButton half { juce::String::fromUTF8 ("\xc3\xb7""2") }, twice { juce::String::fromUTF8 ("\xc3\x97""2") };
    JUCE_DECLARE_WEAK_REFERENCEABLE (PlayerPanel)
};
}
