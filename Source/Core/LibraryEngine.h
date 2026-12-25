#pragma once
#include "Database.h"
#include "Query.h"
#include <array>
#include <atomic>

namespace cw
{
/** One folder in the tree, with the number of files in and below it. */
struct FolderNode
{
    juce::String name, path;
    int count = 0;
    std::vector<std::unique_ptr<FolderNode>> children;
};

/** A finished list, ready to draw. Never changes once made, so any thread may read it. */
struct LibraryView
{
    std::vector<SamplePtr> rows;
    int total = 0;                                              // files in the whole library
    std::array<int, 5> counts {};                               // per View, for the whole library
    std::shared_ptr<const FolderNode> folders;
    struct Followed { juce::int64 id; int row; SamplePtr sample; };
    std::vector<Followed> followed;                             // where the asked-for files are now; row -1 when filtered out
    int request = 0;                                            // the setQuery call this answers
};

/** Holds the whole library and does all the heavy work on it - loading, searching, sorting,
    counting and saving edits - on its own thread. The interface only sends requests and receives
    finished lists, so it never waits, however large the library is. */
class LibraryEngine final : private juce::Thread
{
public:
    explicit LibraryEngine (const juce::File& database);
    ~LibraryEngine() override;

    // Set these before start(). They are called on the engine's thread.
    std::function<void (std::shared_ptr<const LibraryView>)> onView;
    std::function<void()> onLoaded;
    std::function<void (std::vector<SamplePtr>)> onEdited;      // at once, ahead of the next full list

    void start()                                                { startThread (Priority::normal); }
    void requestStop();

    /** Returns a number that the resulting view carries. A newer request replaces an older one. */
    int setQuery (Query, SortBy, bool forwards, std::vector<juce::int64> follow);

    void merge (std::vector<Sample>);                           // from the scanner; the user's edits win
    void replace (std::vector<Sample>);                         // exactly as given
    void remove (std::vector<juce::int64>);
    void edit (std::vector<juce::int64>, std::function<void (Sample&)>, std::function<void()> then = {});     // changes and saves
    void reclassify (double oneShotSeconds);
    void addRoot (juce::String, std::function<void()> then);
    void removeRoot (juce::String, std::function<void()> then);

private:
    void run() override;
    void post (std::function<void()>);
    bool load();
    void put (Sample&&, bool keepUserEdits);
    void takeOut (juce::int64 id);
    void settle();                                              // files new names into the sorted order
    std::shared_ptr<LibraryView> build();                       // null when a newer request arrived
    std::shared_ptr<const FolderNode> buildFolders() const;
    juce::String share (const juce::String&);

    Database db;
    juce::CriticalSection lock;
    std::vector<std::function<void()>> inbox;
    struct Request { Query query; SortBy by = SortBy::name; bool forwards = true; std::vector<juce::int64> follow; int number = 0; };
    Request wanted;
    std::atomic<int> newest { 0 };

    // Everything below belongs to the engine's thread.
    std::vector<SamplePtr> slots;                               // null where a file was removed
    std::vector<juce::uint32> byName, unsorted;                 // slot numbers
    std::unordered_map<juce::int64, juce::uint32> slotOf;
    std::unordered_map<juce::String, int> filesIn;              // folder to number of files directly in it
    std::unordered_map<juce::String, juce::String> shared;
    juce::StringArray roots;
    std::shared_ptr<const FolderNode> folders;
    std::unordered_map<juce::String, int> folderRank;
    bool changed = false, urgent = false, foldersChanged = true, holes = false;
};
}
