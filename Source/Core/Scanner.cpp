#include "Scanner.h"
#include "Analysis.h"
#include "NameParser.h"
#include <thread>
#include <unordered_map>

namespace cw
{
using juce::String;

Scanner::Scanner (Database& d) : juce::Thread ("Cratewell scanner"), db (d) {}
Scanner::~Scanner() { stop(); }
void Scanner::stop() { stopThread (-1); }      // workers check the flag between files
void Scanner::start (double s) { stop(); oneShotSeconds = s; startThread (Priority::low); }

void Scanner::run()
{
    auto report = [this] (Progress p) { if (onProgress) onProgress (std::move (p)); };
    report ({ 0, 0, true, "Looking for files..." });

    std::unordered_map<String, Sample> known;
    for (auto& s : db.loadAll()) { auto p = s.path; known.emplace (std::move (p), std::move (s)); }

    std::vector<Sample> fresh, pending;
    juce::StringArray offline;
    int seen = 0;

    for (auto& root : db.getRoots())
    {
        const juce::File dir (root);
        if (! dir.isDirectory())
        {
            // An unplugged drive must not wipe its files, ratings and edits from the library.
            offline.add (root);
            for (auto it = known.begin(); it != known.end();) it = isInside (it->first, root) ? known.erase (it) : std::next (it);
            continue;
        }
        for (const auto& entry : juce::RangedDirectoryIterator (dir, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::noCycles))
        {
            if (threadShouldExit()) return;
            const auto f = entry.getFile();
            // "._Kick.wav" is macOS bookkeeping found in many downloaded packs, not audio.
            if (! isSupported (f.getFileExtension().substring (1)) || f.getFileName().startsWith ("._")) continue;
            if (++seen % 500 == 0) report ({ 0, 0, true, "Looking for files... " + String (seen) });

            const auto path = f.getFullPathName();
            const auto size = entry.getFileSize(), modified = entry.getModificationTime().toMilliseconds();
            if (auto it = known.find (path); it != known.end())
            {
                auto s = std::move (it->second);
                known.erase (it);
                if (! s.analysed || s.size != size || s.modified != modified)
                {
                    s.size = size; s.modified = modified;
                    pending.push_back (std::move (s));
                }
                continue;
            }
            Sample s;
            setPath (s, path);
            s.size = size; s.modified = modified;
            fresh.push_back (std::move (s));
        }
    }
    if (threadShouldExit()) return;

    // Whatever is left in "known" has gone. If the same file turned up elsewhere it was moved,
    // so keep its row along with any favourite or edit.
    std::unordered_map<String, Sample*> gone;
    auto identity = [] (const Sample& s) { return s.name + "." + s.ext + "|" + String (s.size) + "|" + String (s.modified); };
    for (auto& [path, s] : known) gone.emplace (identity (s), &s);

    std::vector<Sample> visible;
    for (auto& s : fresh)
    {
        if (auto it = gone.find (identity (s)); it != gone.end())
        {
            auto moved = *it->second;
            setPath (moved, s.path);
            if (! moved.classByUser) moved.soundClass = classify (moved, oneShotSeconds);
            known.erase (it->second->path);
            gone.erase (it);
            if (! moved.analysed) pending.push_back (moved);
            visible.push_back (std::move (moved));
            continue;
        }
        const auto name = parseName (s.name);
        if (name.bpmCertain)       { s.bpm = name.bpm; s.bpmOrigin = Origin::fileName; }
        if (name.key != key::none) { s.key = name.key; s.keyOrigin = Origin::fileName; }
        s.soundClass = classify (s, oneShotSeconds);
        visible.push_back (std::move (s));
    }

    if (! known.empty())
    {
        std::vector<juce::int64> ids;
        for (auto& [path, s] : known) ids.push_back (s.id);
        db.remove (ids);
        if (onRemoved) onRemoved (std::move (ids));
    }
    for (size_t i = 0; i < visible.size(); i += 2000)
    {
        std::vector<Sample> part (visible.begin() + (std::ptrdiff_t) i, visible.begin() + (std::ptrdiff_t) std::min (i + 2000, visible.size()));
        db.save (part, true);
        for (auto& s : part) if (! s.analysed) pending.push_back (s);
        if (onChanged) onChanged (std::move (part));
    }

    analyse (std::move (pending));
    if (threadShouldExit()) return;
    report ({ 0, 0, false, offline.isEmpty() ? String() : "Not connected: " + offline.joinIntoString (", ") });
}

void Scanner::analyse (std::vector<Sample> work)
{
    if (work.empty()) return;
    const int total = (int) work.size();
    std::atomic<int> next { 0 }, finished { 0 }, active { 0 };
    juce::CriticalSection resultLock;
    std::vector<Sample> results;

    // Leave a core free so the DAW and the interface stay smooth.
    const int count = juce::jlimit (1, 8, juce::SystemStats::getNumCpus() - 1);
    std::vector<std::thread> workers;
    active = count;
    for (int w = 0; w < count; ++w)
        workers.emplace_back ([&]
        {
            juce::AudioFormatManager formats;
            registerFormats (formats);
            for (int i; ! threadShouldExit() && (i = next++) < total;)
            {
                auto& s = work[(size_t) i];
                analyseFile (s, formats, oneShotSeconds);
                { const juce::ScopedLock sl (resultLock); results.push_back (std::move (s)); }
                ++finished;
            }
            --active;
        });

    for (bool last = false; ! last;)
    {
        last = active == 0;
        if (! last) wait (250);
        std::vector<Sample> batch;
        { const juce::ScopedLock sl (resultLock); batch.swap (results); }
        db.save (batch, true);
        if (! batch.empty() && onChanged) onChanged (std::move (batch));
        if (onProgress) onProgress ({ finished, total, true, "Analyzing" });
    }
    for (auto& w : workers) w.join();
}
}
