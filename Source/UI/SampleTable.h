#pragma once
#include "LibraryModel.h"
#include "Theme.h"

namespace cw
{
/** The list. Clicking a row previews it, dragging rows carries the files out to a DAW. */
class SampleTable final : public juce::Component, private juce::TableListBoxModel
{
public:
    enum Column { play = 1, type, name, bpm, key, length, wave, soundClass, folder, favourite, size, modified };

    explicit SampleTable (LibraryModel&);

    /** Rebuilds the list and keeps the same files selected, without previewing them again. */
    void refresh();
    std::vector<juce::int64> getSelectedIds() const;
    void selectRow (int row);
    void setPlaying (juce::int64 id)                    { playingId = id; table.repaint(); }
    void focusList()                                    { table.grabKeyboardFocus(); }
    void setSort (Column, bool forwards);
    juce::String getLayout() const                      { return table.getHeader().toString(); }
    void setLayout (const juce::String&);

    std::function<void (const Sample&)> onSelect;       // one row chosen by the user
    std::function<void (const Sample&)> onPlay;         // play button or double click
    std::function<void (std::vector<juce::int64>)> onDrag;
    std::function<void (juce::int64)> onFavourite;
    std::function<void (juce::Point<int>)> onMenu;

    void resized() override;
    void lookAndFeelChanged() override;

private:
    int getNumRows() override                           { return model.size(); }
    void paintRowBackground (juce::Graphics&, int, int, int, bool) override;
    void paintCell (juce::Graphics&, int, int, int, int, bool) override;
    void sortOrderChanged (int, bool) override;
    void cellClicked (int, int, const juce::MouseEvent&) override;
    void cellDoubleClicked (int, int, const juce::MouseEvent&) override;
    void selectedRowsChanged (int) override;
    void returnKeyPressed (int) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
    juce::String getCellTooltip (int, int) override;

    LibraryModel& model;
    juce::TableListBox table;
    juce::int64 playingId = 0;
};
}
