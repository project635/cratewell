#pragma once
#include "../Core/Scanner.h"
#include "../Platform/FileDrag.h"
#include "PlayerPanel.h"
#include "SampleTable.h"
#include "Sidebar.h"

namespace cw
{
class MainComponent final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    MainComponent (const juce::File& database, juce::PropertiesFile&);
    ~MainComponent() override;

    void start();                       // opens the library and the sound output, once the window is up
    void prepareToQuit();               // saves settings and tells every background job to stop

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
    void updateQuery();                 // reads every filter and refreshes the list
    void showView (std::shared_ptr<const LibraryView>);
    void rescan();
    void chooseFolder();
    void removeRoot (const juce::String&);
    void edit (std::vector<juce::int64>, std::function<void (Sample&)>, std::function<void()> then = {});
    std::function<void()> onMessageThread (std::function<void()>);
    void dragOut (std::vector<SamplePtr>);
    void showSampleMenu (juce::Point<int>);
    void showSettings();
    void askForBpm (std::vector<juce::int64>, double current);
    void chooseSoundFont();
    void showAudioSettings();
    void clearFilters();
    double oneShotSeconds() const       { return settings.getDoubleValue ("oneShotSeconds", 2.0); }

    juce::PropertiesFile& settings;
    juce::StringArray roots;
    LibraryEngine engine;
    Scanner scanner;
    Player player;

    juce::TextEditor search, bpmBox;
    juce::ComboBox typeBox, keyBox, lengthBox;
    juce::TextButton clearButton { "Clear filters" }, addButton { "Add folder" };
    IconButton rescanButton { "refresh", "Look for new and changed files" }, settingsButton { "gear", "Settings" };
    Sidebar sidebar;
    SampleTable table;
    PlayerPanel playerPanel { player };
    juce::TextButton firstFolder { "Choose your samples folder" };
    std::unique_ptr<juce::FileChooser> chooser;

    Scanner::Progress progress;
    juce::String notice, dragNote;             // dragNote shows even during a scan, until the next action
    juce::Rectangle<int> statusArea, searchIcon, listArea, titleArea;
    bool draggingOut = false, dropHover = false, loaded = false, ready = false, quitting = false;
    int total = 0;
    JUCE_DECLARE_WEAK_REFERENCEABLE (MainComponent)
};
}
