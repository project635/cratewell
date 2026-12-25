#pragma once
#include "../Core/LibraryEngine.h"
#include "Theme.h"
#include <limits>

namespace cw
{
/** The list. Clicking a row previews it, dragging rows carries the files out to a DAW. */
class SampleTable final : public juce::Component, private juce::TableListBoxModel
{
public:
    enum Column { play = 1, type, name, bpm, key, length, wave, soundClass, folder, favourite, size, modified };

    SampleTable();

    /** Shows a new list and keeps the same files selected, without previewing them again. */
    void show (std::shared_ptr<const LibraryView>);
    void patch (const std::vector<SamplePtr>&);         // an edit, shown before the next full list arrives
    int numRows() const                                   { return view != nullptr ? (int) view->rows.size() : 0; }
    std::vector<juce::int64> getSelectedIds (int limit = std::numeric_limits<int>::max()) const;
    int getNumSelected() const                          { return table.getNumSelectedRows(); }
    std::vector<SamplePtr> getSelected (int limit) const;
    SamplePtr firstSelected() const                     { const auto one = getSelected (1); return one.empty() ? nullptr : one[0]; }
    SortBy getSort() const                              { return sortBy; }
    bool isSortForwards() const                         { return forwards; }
    void selectRow (int row);
    void setPlaying (juce::int64 id)                    { playingId = id; table.repaint(); }
    void focusList()                                    { table.grabKeyboardFocus(); }
    void setSort (Column, bool forwards);
    juce::String getLayout() const                      { return table.getHeader().toString(); }
    void setLayout (const juce::String&);

    std::function<void()> onSort;
    std::function<void (const Sample&)> onSelect;       // one row chosen by the user
    std::function<void (const Sample&)> onPlay;         // play button or double click
    std::function<void()> onDrag;                       // the selected rows
    std::function<void (juce::int64)> onFavourite;
    std::function<void (juce::Point<int>)> onMenu;

    void resized() override;
    void lookAndFeelChanged() override;

private:
    int getNumRows() override                           { return numRows(); }
    const Sample& at (int row) const;
    void paintRowBackground (juce::Graphics&, int, int, int, bool) override;
    void paintCell (juce::Graphics&, int, int, int, int, bool) override;
    void sortOrderChanged (int, bool) override;
    void cellClicked (int, int, const juce::MouseEvent&) override;
    void cellDoubleClicked (int, int, const juce::MouseEvent&) override;
    void selectedRowsChanged (int) override;
    void returnKeyPressed (int) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
    juce::String getCellTooltip (int, int) override;

    std::shared_ptr<const LibraryView> view;
    std::unordered_map<juce::int64, SamplePtr> patches;
    SortBy sortBy = SortBy::name;
    bool forwards = true;
    juce::TableListBox table;
    juce::int64 playingId = 0;
};
}
