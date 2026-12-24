#pragma once
#include "Sample.h"

namespace cw
{
enum class View { all, oneShots, loops, midi, favourites };
enum class SortBy { name, type, bpm, key, length, soundClass, folder, size, modified, favourite };

struct Range
{
    double low = 0, high = 1e12;
    bool active = false;
    bool contains (double v) const { return v >= low && v <= high; }
};

/** Everything that narrows the list. Search text also understands:
    bpm:90-100  bpm:>120  len:<1.5  key:Am  key:8A  type:mid  is:oneshot  folder:drums  "exact words"  -exclude */
struct Query
{
    View view = View::all;
    juce::String folder;                    // empty for every folder
    juce::StringArray words, excluded, types, folderWords;
    Range bpm, length;
    int key = key::none;

    void addText (const juce::String&);
    bool matches (const Sample&) const;
};

Range parseRange (const juce::String&);     // "90-100", "<1.5", ">=2", "120"

/** Row order with sensible ties: tempo then length, length then name, and so on.
    Rows with no value always go last, whichever way the column is sorted. */
int compare (const Sample&, const Sample&, SortBy, bool forwards, int nameRankA, int nameRankB);
}
