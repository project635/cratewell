#include "Scanner.h"
#include "Analysis.h"
#include "NameParser.h"
#include <algorithm>
#include <iterator>
#include <unordered_map>

namespace cw
{
using juce::String;

namespace
{
    juce::uint64 hashOf (const String& s)
    {
        juce::uint64 h = 14695981039346656037ull;       // FNV-1a
        for (auto* p = s.toRawUTF8(); *p != 0; ++p) h = (h ^ (juce::uint8) *p) * 1099511628211ull;
        return h ^ (h >> 32);
    }
    juce::uint64 identityOf (const Sample& s) { return hashOf (s.name + "." + s.ext + "|" + String (s.size) + "|" + String (s.modified)); }
}

Scanner::Scanner (const juce::File& f) : juce::Thread ("Cratewell scanner"), databaseFile (f) {}
Scanner::~Scanner() { stop(); }
void Scanner::stop() { requestStop(); stopThread (-1); }
void Scanner::start (double s) { stop(); oneShotSeconds = s; startThread (Priority::low); }

void Scanner::run()
{
    report ({ 0, 0, true, "Looking for files..." });
    Database db (databaseFile);
    if (const auto r = db.open(); r.failed()) return report ({ 0, 0, false, r.getErrorMessage() });

    // An unplugged drive must not wipe its files, ratings and edits from the library.
    juce::StringArray online, offline;
    for (auto& root : db.getRoots()) (juce::File (root).isDirectory() ? online : offline).add (root);

    std::unordered_map<juce::uint64, Database::Known> known;
    db.loadIndex ([&] (const String& path, const Database::Known& k)
    {
        for (auto& root : offline) if (isInside (path, root)) return ! threadShouldExit();
        known.emplace (hashOf (path), k);
        return ! threadShouldExit();
    });
    const bool firstScan = known.empty();

    std::vector<Sample> fresh;
    std::vector<juce::int64> pending;
    std::unordered_map<juce::uint64, juce::int64> newcomers;        // identity to row, to recognise moved files
    int seen = 0;

    auto flush = [&]
    {
        db.save (fresh, true);
        for (auto& s : fresh)
        {
            pending.push_back (s.id);
            if (! firstScan) newcomers.emplace (identityOf (s), s.id);
        }
        if (! fresh.empty() && onChanged) onChanged (std::move (fresh));
        fresh.clear();
    };

    String lastFolder;
    for (auto& root : online)
        for (const auto& entry : juce::RangedDirectoryIterator (juce::File (root), true, "*", juce::File::findFiles, juce::File::FollowSymlinks::noCycles))
        {
            if (threadShouldExit()) return;
            const auto f = entry.getFile();
            // "._Kick.wav" is macOS bookkeeping found in many downloaded packs, not audio.
            if (! isSupported (f.getFileExtension().substring (1)) || f.getFileName().startsWith ("._")) continue;
            if (++seen % 500 == 0) report ({ 0, 0, true, "Looking for files... " + String (seen) });

            const auto path = f.getFullPathName();
            const auto size = entry.getFileSize(), modified = entry.getModificationTime().toMilliseconds();
            if (auto it = known.find (hashOf (path)); it != known.end())
            {
                const auto& k = it->second;
                if (! k.analysed || k.size != size || k.modified != modified) pending.push_back (k.id);
                known.erase (it);
                continue;
            }
            Sample s;
            setPath (s, path);
            if (s.folder == lastFolder) s.folder = lastFolder; else lastFolder = s.folder;
            s.size = size; s.modified = modified;
            const auto name = parseName (s.name);
            if (name.bpmCertain)       { s.bpm = name.bpm; s.bpmOrigin = Origin::fileName; }
            if (name.key != key::none) { s.key = name.key; s.keyOrigin = Origin::fileName; }
            s.soundClass = classify (s, oneShotSeconds);
            fresh.push_back (std::move (s));
            if (fresh.size() == 2000) flush();
        }
    if (threadShouldExit()) return;
    flush();

    // Whatever is left has gone from its old place. If the same file turned up elsewhere it was
    // moved, so its favourite, edits and analysis move with it.
    std::vector<juce::int64> gone;
    for (auto& [hash, k] : known) gone.push_back (k.id);
    for (size_t i = 0; i < gone.size() && ! newcomers.empty(); i += 1000)
    {
        std::vector<Sample> moved;
        for (auto& old : db.load ({ gone.begin() + (std::ptrdiff_t) i, gone.begin() + (std::ptrdiff_t) std::min (i + 1000, gone.size()) }))
        {
            const auto it = newcomers.find (identityOf (old));
            if (it == newcomers.end()) continue;
            const auto now = db.load ({ it->second });
            if (now.empty()) continue;
            old.id = it->second;
            old.folder = now[0].folder;
            if (! old.classByUser) old.soundClass = classify (old, oneShotSeconds);
            if (old.analysed) std::erase (pending, old.id);
            newcomers.erase (it);
            moved.push_back (std::move (old));
        }
        db.save (moved);
        if (! moved.empty() && onMoved) onMoved (std::move (moved));
        if (threadShouldExit()) return;
    }
    if (! gone.empty())
    {
        db.remove (gone);
        if (onRemoved) onRemoved (std::move (gone));
    }

    analyse (db, pending);
    if (threadShouldExit()) return;
    report ({ 0, 0, false, offline.isEmpty() ? String() : "Not connected: " + offline.joinIntoString (", ") });
}

//==============================================================================
struct Scanner::Worker final : juce::Thread
{
    Worker (Scanner& s, std::function<bool (Sample&)> n, std::function<void (Sample&&)> d)
        : juce::Thread ("Cratewell analysis"), owner (s), next (std::move (n)), done (std::move (d))
    {
        startThread (Priority::low);        // the DAW and the interface always come first
    }
    ~Worker() override { stopThread (-1); }

    void run() override
    {
        juce::AudioFormatManager formats;
        registerFormats (formats);
        const std::function<bool()> stop = [this] { return owner.threadShouldExit(); };
        for (Sample s; ! stop();)
        {
            while (owner.holds > 0 && ! stop()) sleep (5);
            if (! next (s)) break;
            analyseFile (s, formats, owner.oneShotSeconds, stop);
            if (s.analysed) done (std::move (s));
        }
    }
    Scanner& owner; std::function<bool (Sample&)> next; std::function<void (Sample&&)> done;
};

void Scanner::analyse (Database& db, const std::vector<juce::int64>& ids)
{
    if (ids.empty()) return;
    juce::CriticalSection lock;
    std::vector<Sample> queue, results;
    size_t loaded = 0;
    int finished = 0;

    {
        const int count = juce::jlimit (1, 8, juce::SystemStats::getNumCpus() / 2);
        std::atomic<bool> allQueued { false };
        auto take = [&] (Sample& s)
        {
            for (;;)
            {
                { const juce::ScopedLock sl (lock); if (! queue.empty()) { s = std::move (queue.back()); queue.pop_back(); return true; } }
                if (allQueued || threadShouldExit()) return false;
                juce::Thread::sleep (3);
            }
        };
        auto give = [&] (Sample&& s) { const juce::ScopedLock sl (lock); results.push_back (std::move (s)); };
        juce::OwnedArray<Worker> workers;
        for (int i = 0; i < count; ++i) workers.add (new Worker (*this, take, give));

        // Details are fetched a few hundred files at a time, so memory stays flat however many there are.
        for (auto lastSave = juce::Time::getMillisecondCounter(); ! threadShouldExit();)
        {
            size_t waiting; { const juce::ScopedLock sl (lock); waiting = queue.size(); }
            if (waiting < 200 && loaded < ids.size())
            {
                const auto end = std::min (loaded + 400, ids.size());
                auto more = db.load ({ ids.begin() + (std::ptrdiff_t) loaded, ids.begin() + (std::ptrdiff_t) end });
                for (auto& s : more)
                {
                    const juce::File f (s.path());
                    s.size = f.getSize(); s.modified = f.getLastModificationTime().toMilliseconds(); s.analysed = false;
                }
                std::reverse (more.begin(), more.end());
                finished += (int) (end - loaded - more.size());
                loaded = end;
                const juce::ScopedLock sl (lock);
                queue.insert (queue.begin(), std::make_move_iterator (more.begin()), std::make_move_iterator (more.end()));
            }
            allQueued = loaded == ids.size();
            wait (20);

            const auto now = juce::Time::getMillisecondCounter();
            bool idle = allQueued;
            for (auto* w : workers) idle = idle && ! w->isThreadRunning();
            if (now - lastSave < 300 && ! idle) continue;
            lastSave = now;
            std::vector<Sample> batch;
            { const juce::ScopedLock sl (lock); batch.swap (results); }
            finished += (int) batch.size();
            db.save (batch, true);
            if (! batch.empty() && onChanged) onChanged (std::move (batch));
            report ({ finished, (int) ids.size(), true, "Analyzing" });
            if (idle) break;
        }
    }
}
}
