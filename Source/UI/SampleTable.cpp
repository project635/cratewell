#include "SampleTable.h"

namespace cw
{
using juce::Graphics; using juce::String; using juce::Justification;

SampleTable::SampleTable() : table ("Samples", this)
{
    using H = juce::TableHeaderComponent;
    auto& h = table.getHeader();
    const int fixed = H::visible | H::resizable, sortable = fixed | H::sortable | H::draggable | H::appearsOnColumnMenu;
    h.addColumn ("",         play,       30,  30, 30,  H::visible);
    h.addColumn ("Type",     type,       62,  54, 90,  sortable);
    h.addColumn ("Name",     name,       320, 120, -1, sortable & ~H::appearsOnColumnMenu);
    h.addColumn ("BPM",      bpm,        66,  50, 110, sortable);
    h.addColumn ("Key",      key,        96,  60, 140, sortable);
    h.addColumn ("Length",   length,     78,  60, 120, sortable);
    h.addColumn ("Waveform", wave,       170, 80, 500, (sortable & ~H::sortable));
    h.addColumn ("Kind",     soundClass, 86,  60, 130, sortable);
    h.addColumn ("Folder",   folder,     170, 80, -1,  sortable);
    h.addColumn ("Fav",      favourite,  46,  46, 60,  sortable);
    h.addColumn ("Size",     size,       80,  60, 120, (sortable & ~H::visible));
    h.addColumn ("Modified", modified,   110, 80, 160, (sortable & ~H::visible));
    h.setSortColumnId (name, true);
    h.setStretchToFitActive (true);
    table.setHeaderHeight (30); table.setRowHeight (30);
    table.setMultipleSelectionEnabled (true);
    table.getViewport()->setScrollBarsShown (true, false);      // columns already stretch to fit
    addAndMakeVisible (table);
}

void SampleTable::resized()             { table.setBounds (getLocalBounds()); }
void SampleTable::lookAndFeelChanged()  { table.setColour (juce::ListBox::backgroundColourId, theme().back); }
void SampleTable::setLayout (const String& s) { if (s.isNotEmpty()) table.getHeader().restoreFromString (s); }
void SampleTable::setSort (Column c, bool f)  { table.getHeader().setSortColumnId (c, f); }

const Sample& SampleTable::at (int row) const
{
    const auto& s = *view->rows[(size_t) row];
    if (patches.empty()) return s;
    const auto it = patches.find (s.id);
    return it != patches.end() ? *it->second : s;
}

std::vector<juce::int64> SampleTable::getSelectedIds (int limit) const
{
    std::vector<juce::int64> ids;
    const auto& selected = table.getSelectedRows();
    for (int r = 0; r < selected.getNumRanges(); ++r)
        for (int i = selected.getRange (r).getStart(); i < selected.getRange (r).getEnd() && (int) ids.size() < limit; ++i)
            if (i < numRows()) ids.push_back (view->rows[(size_t) i]->id);
    return ids;
}

std::vector<SamplePtr> SampleTable::getSelected (int limit) const
{
    std::vector<SamplePtr> out;
    const auto& selected = table.getSelectedRows();
    for (int r = 0; r < selected.getNumRanges(); ++r)
        for (int i = selected.getRange (r).getStart(); i < selected.getRange (r).getEnd() && (int) out.size() < limit; ++i)
            if (i < numRows())
            {
                const auto& s = view->rows[(size_t) i];
                const auto it = patches.find (s->id);
                out.push_back (it != patches.end() ? it->second : s);
            }
    return out;
}

void SampleTable::show (std::shared_ptr<const LibraryView> next)
{
    // The engine already looked up the files that were selected when it was asked. Anything
    // selected since then is found by its neighbours having moved little, or else let go.
    juce::SparseSet<int> rows;
    if (const auto ids = getSelectedIds (200); ids.size() < 200)
        for (auto id : ids)
        {
            int row = -1; bool known = false;
            for (auto& f : next->followed) if (f.id == id) { row = f.row; known = true; }
            if (! known)
            {
                const auto near = table.getSelectedRow (0);
                for (int i = juce::jmax (0, near - 20000), end = juce::jmin ((int) next->rows.size(), near + 20000); i < end && row < 0; ++i)
                    if (next->rows[(size_t) i]->id == id) row = i;
            }
            if (row >= 0) rows.addRange ({ row, row + 1 });
        }
    view = std::move (next);
    patches.clear();
    table.updateContent();
    table.setSelectedRows (rows, juce::dontSendNotification);
    table.repaint();
}

void SampleTable::patch (const std::vector<SamplePtr>& edited)
{
    if (edited.size() > 5000) return;       // the full list follows in a moment anyway
    for (auto& s : edited) patches[s->id] = s;
    table.repaint();
}

void SampleTable::selectRow (int r) { table.selectRow (r); }

void SampleTable::sortOrderChanged (int column, bool up)
{
    auto by = SortBy::name;
    switch (column)
    {
        case type: by = SortBy::type; break;            case bpm: by = SortBy::bpm; break;
        case key: by = SortBy::key; break;              case length: by = SortBy::length; break;
        case soundClass: by = SortBy::soundClass; break; case folder: by = SortBy::folder; break;
        case favourite: by = SortBy::favourite; break;  case size: by = SortBy::size; break;
        case modified: by = SortBy::modified; break;    default: break;
    }
    sortBy = by; forwards = up;
    if (onSort) onSort();
}

void SampleTable::paintRowBackground (Graphics& g, int row, int w, int h, bool selected)
{
    const auto& t = theme();
    if (selected)          g.fillAll (t.selected);
    else if (row % 2 == 1) g.fillAll (t.panel.withAlpha (0.55f));
    g.setColour (t.line.withAlpha (0.35f)); g.fillRect (0, h - 1, w, 1);
}

static void paintThumb (Graphics& g, const Sample& s, juce::Rectangle<float> r)
{
    g.setColour (badgeColour (s).withAlpha (0.9f));
    if (s.isMidi())
    {
        int lo = 127, hi = 0;
        for (size_t i = 0; i + 2 < s.thumb.size(); i += 3) { lo = std::min (lo, (int) s.thumb[i + 2]); hi = std::max (hi, (int) s.thumb[i + 2]); }
        const auto span = (float) std::max (8, hi - lo + 1);
        const auto mid = (float) (hi + lo) / 2;
        for (size_t i = 0; i + 2 < s.thumb.size(); i += 3)
            g.fillRect (r.getX() + (float) s.thumb[i] / 256 * r.getWidth(), r.getCentreY() - ((float) s.thumb[i + 2] - mid) / span * r.getHeight() - 1,
                        std::max (1.5f, (float) s.thumb[i + 1] / 256 * r.getWidth() - 0.5f), 2.2f);
        return;
    }
    juce::RectangleList<float> bars;
    const auto n = s.thumb.size();
    const auto step = r.getWidth() / (float) std::max<size_t> (1, n);
    for (size_t i = 0; i < n; ++i)
    {
        const auto h = std::max (1.0f, (float) s.thumb[i] / 255 * r.getHeight());
        bars.addWithoutMerging ({ r.getX() + (float) i * step, r.getCentreY() - h / 2, std::max (0.8f, step * 0.75f), h });
    }
    g.fillRectList (bars);
}

void SampleTable::paintCell (Graphics& g, int row, int column, int w, int h, bool selected)
{
    if (row >= numRows()) return;
    const auto& t = theme();
    const auto& s = at (row);
    const auto box = juce::Rectangle<int> (w, h).reduced (8, 0);
    const bool playing = s.id == playingId;

    auto write = [&] (const String& text, juce::Colour c, bool bold = false, Justification j = Justification::centredLeft)
    {
        g.setColour (c); g.setFont (uiFont (14, bold)); g.drawText (text, box, j, true);
    };
    auto shape = [&] (const char* n, float d) { g.fillPath (icon (n), juce::AffineTransform::scale (d).translated (((float) w - d) / 2, ((float) h - d) / 2)); };

    switch (column)
    {
        case play:
            if (s.failed) { g.setColour (t.danger); g.setFont (uiFont (14, true)); g.drawText ("!", 0, 0, w, h, Justification::centred); break; }
            g.setColour (playing || selected ? t.accent : t.soft.withAlpha (0.6f)); shape (playing ? "stop" : "play", 11); break;
        case type:       drawBadge (g, s, juce::Rectangle<float> (46, 18).withCentre ({ (float) w / 2, (float) h / 2 })); break;
        case name:       write (s.name, t.text, selected || playing); break;
        case bpm:        write (formatBpm (s.bpm), s.bpm > 0 ? t.text : t.soft); break;
        case key:
        {
            if (s.key < 0) { write ("-", t.soft); break; }
            const auto k = key::name (s.key), c = key::camelot (s.key);
            write (k, t.text);
            if (c.isNotEmpty()) { g.setColour (t.soft); g.setFont (uiFont (12)); g.drawText (c, box, Justification::centredRight, false); }
            break;
        }
        case length:     write (formatLength (s.length), s.length > 0 ? t.text : t.soft); break;
        case wave:       paintThumb (g, s, juce::Rectangle<int> (w, h).reduced (6, 5).toFloat()); break;
        case soundClass: write (s.analysed ? className (s.soundClass) : "...", t.text); break;
        case folder:     write (s.folder.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false), t.soft); break;
        case favourite:
            g.setColour (s.favourite ? t.accent : t.soft.withAlpha (0.35f)); shape ("star", 15); break;
        case size:       write (juce::File::descriptionOfSizeInBytes (s.size), t.soft); break;
        case modified:   write (juce::Time (s.modified).formatted ("%Y-%m-%d"), t.soft); break;
        default: break;
    }
}

String SampleTable::getCellTooltip (int row, int column)
{
    if (row < 0 || row >= numRows()) return {};
    const auto& s = at (row);
    if (column == play && s.failed) return s.isMidi() ? "This MIDI file has no readable notes" : "This file can't be previewed, but you can still drag it";
    if (column == bpm && s.bpm > 0) return formatBpm (s.bpm) + " BPM, " + originName (s.bpmOrigin);
    if (column == key && s.key >= 0) return key::name (s.key) + ", " + originName (s.keyOrigin);
    if (column == name || column == folder) return s.path();
    return {};
}

void SampleTable::cellClicked (int row, int column, const juce::MouseEvent& e)
{
    if (row >= numRows()) return;
    if (e.mods.isPopupMenu()) { if (onMenu) onMenu (e.getScreenPosition()); return; }
    if (column == favourite && onFavourite) onFavourite (at (row).id);
    else if (column == play && onPlay) onPlay (at (row));
}
void SampleTable::cellDoubleClicked (int row, int column, const juce::MouseEvent&)
{
    if (row < numRows() && column != favourite && column != play && onPlay) onPlay (at (row));
}
void SampleTable::returnKeyPressed (int row)     { if (row >= 0 && row < numRows() && onPlay) onPlay (at (row)); }
void SampleTable::selectedRowsChanged (int last)
{
    if (last >= 0 && last < numRows() && table.getNumSelectedRows() == 1 && onSelect) onSelect (at (table.getSelectedRow (0)));
}

juce::var SampleTable::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    // The table asks this once per drag. The system drag is started here instead of JUCE's
    // internal one, so files leave the window from the first pixel.
    if (! rows.isEmpty() && onDrag) onDrag();
    return {};
}
}
