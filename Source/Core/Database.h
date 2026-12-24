#pragma once
#include "Sample.h"

struct sqlite3;
struct sqlite3_stmt;

namespace cw
{
/** The library on disk: one SQLite file. Your samples themselves are never written to.
    All methods lock, so the scanner and the interface can share one instance. */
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

    std::vector<Sample> loadAll();
    /** Inserts when id is 0 and fills it in. With keepUserEdits, a favourite, tempo, key or class
        the user set in the meantime wins over the incoming one: the scanner works from copies. */
    void save (std::vector<Sample>&, bool keepUserEdits = false);
    void remove (const std::vector<juce::int64>& ids);

private:
    bool exec (const char* sql);
    sqlite3_stmt* prepare (const char* sql);

    juce::File file;
    juce::CriticalSection lock;
    sqlite3* db = nullptr;
    JUCE_DECLARE_NON_COPYABLE (Database)
};

/** True when path is inside folder. Compares whole folder names, so "Drums 2" is not in "Drums". */
bool isInside (const juce::String& path, const juce::String& folder);
}
