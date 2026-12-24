#pragma once
#include "../Core/Database.h"
#include "../Core/Query.h"
#include <unordered_map>

namespace cw
{
/** One folder in the tree, with the number of files in and below it. */
struct FolderNode
{
    juce::String name, path;
    int count = 0;
    std::vector<std::unique_ptr<FolderNode>> children;
};

/** The whole library in memory, and the filtered, sorted list on screen. Message thread only.
    Searching memory rather than the database keeps typing instant on very large libraries. */
class LibraryModel
{
public:
    void reset (std::vector<Sample>);
    void merge (std::vector<Sample>);                   // from the scanner; user edits win
    void remove (const std::vector<juce::int64>& ids);
    void replace (const Sample&);                       // a user edit
    void reclassify (double oneShotSeconds, std::vector<Sample>& changed);

    void setQuery (Query q)                             { query = std::move (q); }
    void setSort (SortBy by, bool forwards)             { sortBy = by; sortForwards = forwards; }
    void refresh();                                     // rebuilds the visible list

    int size() const                                    { return (int) visible.size(); }
    const Sample& at (int row) const                    { return samples[visible[(size_t) row]]; }
    const Sample* find (juce::int64 id) const;
    int rowOf (juce::int64 id) const;
    int total() const                                   { return (int) samples.size(); }
    int countOf (View) const;                           // within the whole library
    std::unique_ptr<FolderNode> buildFolders (const juce::StringArray& roots) const;

private:
    void updateRanks();
    std::vector<Sample> samples;
    std::vector<int> nameRank;
    std::vector<size_t> visible;
    std::unordered_map<juce::int64, size_t> index;
    Query query;
    SortBy sortBy = SortBy::name;
    bool sortForwards = true, ranksDirty = true;
};
}
