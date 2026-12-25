#pragma once
#include "Sample.h"
#include <string>
#include <tuple>
#include <unordered_map>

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
    bool sameFilters (const Query&) const;
};

Range parseRange (const juce::String&);     // "90-100", "<1.5", ">=2", "120"

/** A query prepared for checking very many files. Everything about a folder is worked out once
    and remembered, so each file costs little more than a look at its name.
    The samples it has seen must outlive it, since it remembers folders by the address of their text. */
class Matcher
{
public:
    explicit Matcher (const Query&);
    bool operator() (const Sample&);
private:
    struct Folder { bool allowed = false; juce::uint32 words = 0; };
    struct Word { juce::String text; std::string lower; bool ascii; };
    static bool contains (const juce::String&, const Word&);
    const Folder& folderOf (const Sample&);

    Query q;
    std::vector<Word> words, excluded;
    std::unordered_map<const void*, Folder> folders;
    const void* lastText = nullptr;
    const Folder* last = nullptr;
};

/** A row's place in the list as plain numbers, so sorting never touches the samples themselves.
    Ties are sensible: tempo then length, length then name. Rows with no value always go last,
    whichever way the column is sorted. */
struct SortKey
{
    double first = 0, second = 0;
    int nameRank = 0;
    juce::uint32 row = 0;
    bool operator< (const SortKey& o) const { return std::tie (first, second, nameRank) < std::tie (o.first, o.second, o.nameRank); }
};
SortKey makeSortKey (const Sample&, SortBy, bool forwards, int nameRank, int folderRank);
}
