#pragma once
#include "Sample.h"
#include <functional>
#include <unordered_map>

struct sqlite3;
struct sqlite3_stmt;

namespace cw
{
/** The library on disk: one SQLite file. Your samples themselves are never written to.
    Each thread that does real work opens its own instance on the same file, so a long read
    by one never makes another wait. */
class Database
{
public:
    explicit Database (const juce::File&);
    ~Database();

    juce::Result open();

    juce::StringArray getRoots();
    void addRoot (const juce::String& path);
    void removeRoot (const juce::String& path);     // also forgets the files beneath it
    void forgetRoot (const juce::String& path);     // keeps the files, for when a parent folder takes over

    /** Reads every sample, a batch at a time. Return false from the callback to stop early. */
    void loadAll (const std::function<bool (std::vector<Sample>&&)>&);
    std::vector<Sample> loadAll();
    std::vector<Sample> load (const std::vector<juce::int64>& ids);

    /** Just enough about each file to tell whether it changed. Small enough for millions. */
    struct Known { juce::int64 id, size, modified; bool analysed; };
    void loadIndex (const std::function<bool (const juce::String& path, const Known&)>&);

    const juce::File& getFile() const { return file; }
    /** Inserts when id is 0 and fills it in. With keepUserEdits, a favourite, tempo, key or class
        the user set in the meantime wins over the incoming one: the scanner works from copies. */
    void save (std::vector<Sample>&, bool keepUserEdits = false);
    void remove (const std::vector<juce::int64>& ids);

private:
    bool exec (const char* sql);
    sqlite3_stmt* prepare (const char* sql);
    Sample read (sqlite3_stmt*);

    juce::File file;
    juce::CriticalSection lock;
    std::unordered_map<juce::String, juce::String> shared;      // one copy of each folder and extension
    sqlite3* db = nullptr;
    JUCE_DECLARE_NON_COPYABLE (Database)
};

/** True when path is inside folder. Compares whole folder names, so "Drums 2" is not in "Drums". */
bool isInside (const juce::String& path, const juce::String& folder);
}
