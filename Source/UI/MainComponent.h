#pragma once
#include "../Core/Scanner.h"
#include "../Platform/FileDrag.h"
#include "PlayerPanel.h"
#include "SampleTable.h"
#include "Sidebar.h"

namespace cw
{
class MainComponent final : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    MainComponent (Database&, juce::PropertiesFile&);
    ~MainComponent() override;

    void addFolder (const juce::File&);
    void themeChanged();

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override     { return ! draggingOut; }
    void fileDragEnter (const juce::StringArray&, int, int) override    { dropHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override               { dropHover = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void timerCallback() override;
    void updateQuery();                 // reads every filter and refreshes the list
    void refreshAll();                  // after the library itself changed
    void rescan();
    void chooseFolder();
    void removeRoot (const juce::String&);
    void edit (const std::vector<juce::int64>&, const std::function<void (Sample&)>&);
    void dragOut (std::vector<juce::int64>);
    void showSampleMenu (juce::Point<int>);
    void showSettings();
    void askForBpm (std::vector<juce::int64>);
    void chooseSoundFont();
    void showAudioSettings();
    void clearFilters();
    double oneShotSeconds() const       { return settings.getDoubleValue ("oneShotSeconds", 2.0); }

    Database& db;
    juce::PropertiesFile& settings;
    LibraryModel model;
    Scanner scanner { db };
    Player player;

    juce::TextEditor search, bpmBox;
    juce::ComboBox typeBox, keyBox, lengthBox;
    juce::TextButton clearButton { "Clear filters" }, addButton { "Add folder" };
    IconButton rescanButton { "refresh", "Look for new and changed files" }, settingsButton { "gear", "Settings" };
    Sidebar sidebar;
    SampleTable table { model };
    PlayerPanel playerPanel { player };
    juce::TextButton firstFolder { "Choose your samples folder" };
    std::unique_ptr<juce::FileChooser> chooser;

    Scanner::Progress progress;
    juce::String notice;
    juce::Rectangle<int> statusArea, searchIcon, listArea, titleArea;
    bool draggingOut = false, dropHover = false, dirty = false, ready = false;
    juce::uint32 lastRefresh = 0, refreshCost = 0;
    JUCE_DECLARE_WEAK_REFERENCEABLE (MainComponent)
};
}
