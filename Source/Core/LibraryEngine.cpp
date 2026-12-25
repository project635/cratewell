#include "LibraryEngine.h"
#include "NameParser.h"
#include <algorithm>

namespace cw
{
using juce::String;

LibraryEngine::LibraryEngine (const juce::File& f) : juce::Thread ("Cratewell library"), db (f) {}
LibraryEngine::~LibraryEngine() { requestStop(); stopThread (-1); }
void LibraryEngine::requestStop() { signalThreadShouldExit(); ++newest; notify(); }

void LibraryEngine::post (std::function<void()> f) { { const juce::ScopedLock sl (lock); inbox.push_back (std::move (f)); } notify(); }

int LibraryEngine::setQuery (Query q, SortBy by, bool forwards, std::vector<juce::int64> follow)
{
    int n;
    { const juce::ScopedLock sl (lock); n = ++newest; wanted = { std::move (q), by, forwards, std::move (follow), n }; }
    notify();
    return n;
}

//==============================================================================
void LibraryEngine::merge (std::vector<Sample> v)   { post ([this, v = std::move (v)]() mutable { for (auto& s : v) put (std::move (s), true); }); }
void LibraryEngine::replace (std::vector<Sample> v) { post ([this, v = std::move (v)]() mutable { for (auto& s : v) put (std::move (s), false); }); }
void LibraryEngine::remove (std::vector<juce::int64> v) { post ([this, v = std::move (v)] { for (auto id : v) takeOut (id); }); }

void LibraryEngine::edit (std::vector<juce::int64> ids, std::function<void (Sample&)> change, std::function<void()> then)
{
    post ([this, ids = std::move (ids), change = std::move (change), then = std::move (then)]
    {
        std::vector<Sample> edited;
        std::vector<SamplePtr> now;
        for (auto id : ids)
            if (const auto it = slotOf.find (id); it != slotOf.end()) { auto s = *slots[it->second]; change (s); edited.push_back (std::move (s)); }
        for (auto s : edited) { const auto id = s.id; put (std::move (s), false); now.push_back (slots[slotOf[id]]); }
        if (onEdited) onEdited (std::move (now));
        db.save (edited);
        urgent = true;
        if (then) then();
    });
}

void LibraryEngine::reclassify (double seconds)
{
    post ([this, seconds]
    {
        std::vector<Sample> batch;
        for (auto& p : slots)
            if (p != nullptr && ! p->classByUser)
                if (const auto c = classify (*p, seconds); c != p->soundClass)
                {
                    auto s = *p; s.soundClass = c;
                    p = std::make_shared<const Sample> (s);
                    batch.push_back (std::move (s));
                    if (batch.size() == 5000) { db.save (batch); batch.clear(); }
                }
        db.save (batch);
        changed = urgent = true;
    });
}

void LibraryEngine::addRoot (String path, std::function<void()> then)
{
    post ([this, path, then = std::move (then)]
    {
        // A parent folder replaces any of its subfolders that were added before; their files stay known.
        for (auto& r : db.getRoots()) if (isInside (r, path)) db.forgetRoot (r);
        db.addRoot (path); roots = db.getRoots();
        changed = urgent = foldersChanged = true;
        if (then) then();
    });
}

void LibraryEngine::removeRoot (String path, std::function<void()> then)
{
    post ([this, path, then = std::move (then)]
    {
        std::vector<juce::int64> ids;
        for (auto& p : slots) if (p != nullptr && isInside (p->folder, path)) ids.push_back (p->id);
        for (auto id : ids) takeOut (id);
        db.removeRoot (path); roots = db.getRoots();
        changed = urgent = foldersChanged = true;
        if (then) then();
    });
}

//==============================================================================
String LibraryEngine::share (const String& s) { return shared.try_emplace (s, s).first->second; }

void LibraryEngine::put (Sample&& s, bool keepUserEdits)
{
    s.folder = share (s.folder); s.extension = share (s.extension); s.ext = share (s.ext);
    changed = true;
    if (const auto it = slotOf.find (s.id); it != slotOf.end())
    {
        auto& slot = slots[it->second];
        const auto& old = *slot;
        if (keepUserEdits)
        {
            s.favourite = old.favourite;
            if (old.bpmOrigin == Origin::user) { s.bpm = old.bpm; s.bpmOrigin = old.bpmOrigin; }
            if (old.keyOrigin == Origin::user) { s.key = old.key; s.keyOrigin = old.keyOrigin; }
            if (old.classByUser)               { s.soundClass = old.soundClass; s.classByUser = true; }
        }
        if (old.folder != s.folder) { --filesIn[old.folder]; ++filesIn[s.folder]; foldersChanged = true; }
        slot = std::make_shared<const Sample> (std::move (s));
        return;
    }
    const auto n = (juce::uint32) slots.size();
    slotOf[s.id] = n;
    ++filesIn[s.folder]; foldersChanged = true;
    slots.push_back (std::make_shared<const Sample> (std::move (s)));
    unsorted.push_back (n);
}

void LibraryEngine::takeOut (juce::int64 id)
{
    const auto it = slotOf.find (id);
    if (it == slotOf.end()) return;
    --filesIn[slots[it->second]->folder];
    slots[it->second].reset();
    slotOf.erase (it);
    changed = foldersChanged = holes = true;
}

bool LibraryEngine::load()
{
    if (db.open().failed()) return false;
    roots = db.getRoots();
    db.loadAll ([this] (std::vector<Sample>&& batch)
    {
        for (auto& s : batch) put (std::move (s), true);
        return ! threadShouldExit();
    });
    return ! threadShouldExit();
}

void LibraryEngine::settle()
{
    if (holes)
    {
        auto empty = [this] (juce::uint32 i) { return slots[i] == nullptr; };
        std::erase_if (byName, empty); std::erase_if (unsorted, empty);
        holes = false;
    }
    if (unsorted.empty()) return;

    // Keys are made once per new name. A few new names are then slotted into the existing order
    // by binary search, so adding files to a huge library stays cheap.
    struct Entry { std::string key; juce::uint32 slot; };
    auto before = [] (const Entry& a, const Entry& b) { const auto c = a.key.compare (b.key); return c != 0 ? c < 0 : a.slot < b.slot; };
    std::vector<Entry> fresh;
    fresh.reserve (unsorted.size());
    const bool rebuild = unsorted.size() * 8 > byName.size();
    if (rebuild) { unsorted.insert (unsorted.end(), byName.begin(), byName.end()); byName.clear(); }
    for (auto i : unsorted) fresh.push_back ({ naturalKey (slots[i]->name), i });
    std::sort (fresh.begin(), fresh.end(), before);

    std::vector<juce::uint32> merged;
    merged.reserve (byName.size() + fresh.size());
    auto from = byName.begin();
    for (auto& e : fresh)
    {
        const auto to = std::partition_point (from, byName.end(), [&] (juce::uint32 i) { return before ({ naturalKey (slots[i]->name), i }, e); });
        merged.insert (merged.end(), from, to);
        merged.push_back (e.slot);
        from = to;
    }
    merged.insert (merged.end(), from, byName.end());
    byName = std::move (merged);
    unsorted.clear();
}

std::shared_ptr<const FolderNode> LibraryEngine::buildFolders() const
{
    auto top = std::make_shared<FolderNode>();
    std::unordered_map<String, FolderNode*> nodes;
    auto trim = [] (const String& p) { return p.trimCharactersAtEnd ("/\\"); };
    for (auto& root : roots)
    {
        auto n = std::make_unique<FolderNode>();
        n->path = root;
        n->name = juce::File (root).getFileName();
        if (n->name.isEmpty()) n->name = root;          // a whole drive, such as D: .
        nodes[trim (root)] = n.get();
        top->children.push_back (std::move (n));
    }

    std::function<FolderNode* (const String&)> nodeFor = [&] (const String& path) -> FolderNode*
    {
        if (const auto it = nodes.find (path); it != nodes.end()) return it->second;
        const auto slash = juce::jmax (path.lastIndexOfChar ('/'), path.lastIndexOfChar ('\\'));
        if (slash <= 0) return nullptr;
        auto* parent = nodeFor (path.substring (0, slash));
        if (parent == nullptr) return nullptr;
        auto n = std::make_unique<FolderNode>();
        n->path = path; n->name = path.substring (slash + 1);
        auto* made = nodes[path] = n.get();
        parent->children.push_back (std::move (n));
        return made;
    };
    for (auto& [folder, count] : filesIn) if (count > 0) if (auto* n = nodeFor (folder)) n->count += count;

    std::function<int (FolderNode&)> finish = [&] (FolderNode& n)
    {
        std::vector<std::pair<std::string, std::unique_ptr<FolderNode>>> keyed;
        for (auto& c : n.children) { n.count += finish (*c); keyed.emplace_back (naturalKey (c->name), std::move (c)); }
        std::sort (keyed.begin(), keyed.end(), [] (auto& a, auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < keyed.size(); ++i) n.children[i] = std::move (keyed[i].second);
        return n.count;
    };
    finish (*top);
    return top;
}

std::shared_ptr<LibraryView> LibraryEngine::build()
{
    Request r;
    { const juce::ScopedLock sl (lock); r = wanted; }
    auto outdated = [&] { return newest != r.number || threadShouldExit(); };

    settle();
    if (foldersChanged)
    {
        folders = buildFolders();
        folderRank.clear();
        int rank = 0;
        std::function<void (const FolderNode&)> number = [&] (const FolderNode& n) { folderRank[n.path.trimCharactersAtEnd ("/\\")] = rank++; for (auto& c : n.children) number (*c); };
        number (*folders);
        foldersChanged = false;
    }

    auto view = std::make_shared<LibraryView>();
    view->folders = folders; view->request = r.number; view->total = (int) byName.size();
    Matcher matches (r.query);
    std::vector<SortKey> keys;
    keys.reserve (byName.size());
    for (size_t i = 0; i < byName.size(); ++i)
    {
        if (i % 8192 == 0 && outdated()) return {};
        const auto& s = *slots[byName[i]];
        ++view->counts[(size_t) View::all];
        if (s.soundClass == SoundClass::oneShot) ++view->counts[(size_t) View::oneShots];
        if (s.soundClass == SoundClass::loop)    ++view->counts[(size_t) View::loops];
        if (s.isMidi())                          ++view->counts[(size_t) View::midi];
        if (s.favourite)                         ++view->counts[(size_t) View::favourites];
        if (! matches (s)) continue;
        int folder = 0;
        if (r.by == SortBy::folder) if (const auto it = folderRank.find (s.folder); it != folderRank.end()) folder = it->second;
        keys.push_back (makeSortKey (s, r.by, r.forwards, (int) i, folder));
        keys.back().row = byName[i];
    }
    if (outdated()) return {};
    if (r.by != SortBy::name) std::sort (keys.begin(), keys.end());
    else if (! r.forwards) std::reverse (keys.begin(), keys.end());
    if (outdated()) return {};

    std::unordered_map<juce::uint32, int> looking;
    for (auto id : r.follow) if (const auto it = slotOf.find (id); it != slotOf.end()) looking[it->second] = -1;
    view->rows.reserve (keys.size());
    for (auto& k : keys)
    {
        if (! looking.empty()) if (const auto it = looking.find (k.row); it != looking.end()) it->second = (int) view->rows.size();
        view->rows.push_back (slots[k.row]);
    }
    for (auto& [slot, row] : looking) view->followed.push_back ({ slots[slot]->id, row, slots[slot] });
    return view;
}

void LibraryEngine::run()
{
    if (! load()) return;
    if (onLoaded) onLoaded();
    int answered = -1;
    juce::uint32 last = 0, cost = 0;
    changed = urgent = true;

    while (! threadShouldExit())
    {
        std::vector<std::function<void()>> work;
        { const juce::ScopedLock sl (lock); work.swap (inbox); }
        for (auto& f : work) { f(); if (threadShouldExit()) return; }

        // Requests are answered at once. News from a scan is gathered up and shown every second
        // or so, and less often when the library is so large that each list takes real time.
        const auto now = juce::Time::getMillisecondCounter();
        const auto rest = juce::jmax<juce::uint32> (700, cost * 5);
        if (answered != newest || (changed && (urgent || now - last >= rest)))
        {
            changed = urgent = false;
            if (auto view = build())
            {
                answered = view->request;
                last = juce::Time::getMillisecondCounter(); cost = last - now;
                if (onView) onView (std::move (view));
            }
            else changed = true;
            continue;
        }
        wait (changed ? (int) juce::jmax<juce::uint32> (5, rest - (now - last)) : -1);
    }
}
}
