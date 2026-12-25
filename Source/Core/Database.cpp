#include "Database.h"
#include "../../ThirdParty/sqlite/sqlite3.h"
#include <iterator>

namespace cw
{
using juce::String;

namespace
{
    constexpr int schemaVersion = 1;
    const char* const columns = "path,size,modified,analysed,failed,favourite,length,bpm,bpm_origin,key,key_origin,class,class_user,"
                                "sample_rate,bits,channels,peak,loudness,notes,tracks,midi_channels,bars,time_signature,thumb";

    void bindText (sqlite3_stmt* s, int i, const String& t) { sqlite3_bind_text (s, i, t.toRawUTF8(), -1, SQLITE_TRANSIENT); }
    String text (sqlite3_stmt* s, int i)
    {
        auto* p = reinterpret_cast<const char*> (sqlite3_column_text (s, i));
        return p != nullptr ? String::fromUTF8 (p) : String();
    }
}

bool isInside (const String& path, const String& folder)
{
    const auto base = folder.endsWithChar ('/') || folder.endsWithChar ('\\') ? folder.dropLastCharacters (1) : folder;
    if (! path.startsWith (base)) return false;
    const auto next = path[base.length()];
    return next == 0 || next == '/' || next == '\\';
}

Database::Database (const juce::File& f) : file (f) {}
Database::~Database() { sqlite3_close (db); }

bool Database::exec (const char* sql) { return sqlite3_exec (db, sql, nullptr, nullptr, nullptr) == SQLITE_OK; }

sqlite3_stmt* Database::prepare (const char* sql)
{
    sqlite3_stmt* s = nullptr;
    if (sqlite3_prepare_v2 (db, sql, -1, &s, nullptr) != SQLITE_OK) { jassertfalse; return nullptr; }
    return s;
}

juce::Result Database::open()
{
    const juce::ScopedLock sl (lock);
    file.getParentDirectory().createDirectory();
    if (sqlite3_open (file.getFullPathName().toRawUTF8(), &db) != SQLITE_OK)
        return juce::Result::fail ("The library file could not be opened: " + String (sqlite3_errmsg (db)));

    sqlite3_busy_timeout (db, 20000);
    exec ("PRAGMA journal_mode=WAL"); exec ("PRAGMA synchronous=NORMAL"); exec ("PRAGMA foreign_keys=ON");

    int version = 0;
    if (auto* s = prepare ("PRAGMA user_version")) { if (sqlite3_step (s) == SQLITE_ROW) version = sqlite3_column_int (s, 0); sqlite3_finalize (s); }
    if (version > schemaVersion) return juce::Result::fail ("This library was made by a newer version of Cratewell.");

    const bool ok = exec ("CREATE TABLE IF NOT EXISTS roots (path TEXT PRIMARY KEY NOT NULL)")
        && exec ("CREATE TABLE IF NOT EXISTS samples ("
                 "id INTEGER PRIMARY KEY, path TEXT NOT NULL UNIQUE, size INTEGER NOT NULL, modified INTEGER NOT NULL,"
                 "analysed INTEGER NOT NULL, failed INTEGER NOT NULL, favourite INTEGER NOT NULL,"
                 "length REAL NOT NULL, bpm REAL NOT NULL, bpm_origin INTEGER NOT NULL, key INTEGER NOT NULL, key_origin INTEGER NOT NULL,"
                 "class INTEGER NOT NULL, class_user INTEGER NOT NULL, sample_rate INTEGER NOT NULL, bits INTEGER NOT NULL, channels INTEGER NOT NULL,"
                 "peak REAL NOT NULL, loudness REAL NOT NULL, notes INTEGER NOT NULL, tracks INTEGER NOT NULL, midi_channels INTEGER NOT NULL,"
                 "bars REAL NOT NULL, time_signature TEXT NOT NULL, thumb BLOB)")
        && (version == schemaVersion || exec (("PRAGMA user_version=" + String (schemaVersion)).toRawUTF8()));
    return ok ? juce::Result::ok() : juce::Result::fail ("The library file is damaged: " + String (sqlite3_errmsg (db)));
}

juce::StringArray Database::getRoots()
{
    const juce::ScopedLock sl (lock);
    juce::StringArray r;
    if (auto* s = prepare ("SELECT path FROM roots ORDER BY path COLLATE NOCASE"))
    {
        while (sqlite3_step (s) == SQLITE_ROW) r.add (text (s, 0));
        sqlite3_finalize (s);
    }
    return r;
}

void Database::addRoot (const String& path)
{
    const juce::ScopedLock sl (lock);
    if (auto* s = prepare ("INSERT OR IGNORE INTO roots VALUES (?)")) { bindText (s, 1, path); sqlite3_step (s); sqlite3_finalize (s); }
}

void Database::forgetRoot (const String& path)
{
    const juce::ScopedLock sl (lock);
    if (auto* s = prepare ("DELETE FROM roots WHERE path=?")) { bindText (s, 1, path); sqlite3_step (s); sqlite3_finalize (s); }
}

void Database::removeRoot (const String& path)
{
    const juce::ScopedLock sl (lock);
    forgetRoot (path);
    std::vector<juce::int64> ids;
    if (auto* s = prepare ("SELECT id, path FROM samples"))
    {
        while (sqlite3_step (s) == SQLITE_ROW) if (isInside (text (s, 1), path)) ids.push_back (sqlite3_column_int64 (s, 0));
        sqlite3_finalize (s);
    }
    remove (ids);
}

Sample Database::read (sqlite3_stmt* s)
{
    Sample v; int c = 0;
    auto i64 = [&] { return (juce::int64) sqlite3_column_int64 (s, c++); };
    auto i32 = [&] { return sqlite3_column_int (s, c++); };
    auto dbl = [&] { return sqlite3_column_double (s, c++); };
    auto share = [this] (String& t) { t = shared.try_emplace (t, t).first->second; };
    v.id = i64();
    setPath (v, text (s, c++));
    share (v.folder); share (v.extension); share (v.ext);
    v.size = i64(); v.modified = i64(); v.analysed = i32() != 0; v.failed = i32() != 0; v.favourite = i32() != 0;
    v.length = dbl(); v.bpm = dbl(); v.bpmOrigin = (Origin) i32(); v.key = i32(); v.keyOrigin = (Origin) i32();
    v.soundClass = (SoundClass) i32(); v.classByUser = i32() != 0;
    v.sampleRate = i32(); v.bits = i32(); v.channels = i32(); v.peakDb = (float) dbl(); v.loudness = (float) dbl();
    v.notes = i32(); v.tracks = i32(); v.midiChannels = i32(); v.bars = dbl(); v.timeSignature = text (s, c++);
    if (auto* p = static_cast<const juce::uint8*> (sqlite3_column_blob (s, c))) v.thumb.assign (p, p + sqlite3_column_bytes (s, c));
    return v;
}

void Database::loadAll (const std::function<bool (std::vector<Sample>&&)>& use)
{
    const juce::ScopedLock sl (lock);
    auto* s = prepare (("SELECT id," + String (columns) + " FROM samples").toRawUTF8());
    if (s == nullptr) return;
    std::vector<Sample> batch;
    bool more = true;
    while (more && sqlite3_step (s) == SQLITE_ROW)
    {
        batch.push_back (read (s));
        if (batch.size() == 4096) { more = use (std::move (batch)); batch.clear(); }
    }
    if (more && ! batch.empty()) use (std::move (batch));
    sqlite3_finalize (s);
}

std::vector<Sample> Database::loadAll()
{
    std::vector<Sample> out;
    loadAll ([&] (std::vector<Sample>&& b) { std::move (b.begin(), b.end(), std::back_inserter (out)); return true; });
    return out;
}

std::vector<Sample> Database::load (const std::vector<juce::int64>& ids)
{
    const juce::ScopedLock sl (lock);
    std::vector<Sample> out;
    auto* s = prepare (("SELECT id," + String (columns) + " FROM samples WHERE id=?").toRawUTF8());
    if (s == nullptr) return out;
    for (auto id : ids)
    {
        sqlite3_bind_int64 (s, 1, id);
        if (sqlite3_step (s) == SQLITE_ROW) out.push_back (read (s));
        sqlite3_reset (s);
    }
    sqlite3_finalize (s);
    return out;
}

void Database::loadIndex (const std::function<bool (const String&, const Known&)>& use)
{
    const juce::ScopedLock sl (lock);
    auto* s = prepare ("SELECT path,id,size,modified,analysed FROM samples");
    if (s == nullptr) return;
    while (sqlite3_step (s) == SQLITE_ROW
           && use (text (s, 0), { sqlite3_column_int64 (s, 1), sqlite3_column_int64 (s, 2), sqlite3_column_int64 (s, 3), sqlite3_column_int (s, 4) != 0 })) {}
    sqlite3_finalize (s);
}

void Database::save (std::vector<Sample>& all, bool keepUserEdits)
{
    if (all.empty()) return;
    const juce::ScopedLock sl (lock);
    const auto names = juce::StringArray::fromTokens (columns, ",", {});
    juce::StringArray marks, sets;
    const String user ((int) Origin::user);
    for (auto& n : names)
    {
        marks.add ("?");
        const auto kept = n == "favourite" ? String ("1")
                        : n.startsWith ("bpm") ? "samples.bpm_origin=" + user
                        : n.startsWith ("key") ? "samples.key_origin=" + user
                        : n.startsWith ("class") ? String ("samples.class_user") : String ("0");
        sets.add (keepUserEdits ? n + "=CASE WHEN " + kept + " THEN samples." + n + " ELSE excluded." + n + " END" : n + "=excluded." + n);
    }
    // Upsert by path keeps the row's id, so nothing that refers to it goes stale.
    auto* insert = prepare (("INSERT INTO samples (" + String (columns) + ") VALUES (" + marks.joinIntoString (",")
                             + ") ON CONFLICT(path) DO UPDATE SET " + sets.joinIntoString (",") + " RETURNING id").toRawUTF8());
    auto* move = prepare ("UPDATE samples SET path=? WHERE id=?");
    if (insert == nullptr || move == nullptr) { sqlite3_finalize (insert); sqlite3_finalize (move); return; }

    exec ("BEGIN IMMEDIATE");
    for (auto& v : all)
    {
        if (v.id != 0) { bindText (move, 1, v.path()); sqlite3_bind_int64 (move, 2, v.id); sqlite3_step (move); sqlite3_reset (move); }
        int i = 1;
        auto num = [&] (juce::int64 n) { sqlite3_bind_int64 (insert, i++, n); };
        auto dbl = [&] (double d) { sqlite3_bind_double (insert, i++, d); };
        bindText (insert, i++, v.path());
        num (v.size); num (v.modified); num (v.analysed); num (v.failed); num (v.favourite);
        dbl (v.length); dbl (v.bpm); num ((int) v.bpmOrigin); num (v.key); num ((int) v.keyOrigin);
        num ((int) v.soundClass); num (v.classByUser); num (v.sampleRate); num (v.bits); num (v.channels);
        dbl (v.peakDb); dbl (v.loudness); num (v.notes); num (v.tracks); num (v.midiChannels); dbl (v.bars);
        bindText (insert, i++, v.timeSignature);
        sqlite3_bind_blob (insert, i++, v.thumb.data(), (int) v.thumb.size(), SQLITE_TRANSIENT);
        if (sqlite3_step (insert) == SQLITE_ROW) v.id = sqlite3_column_int64 (insert, 0);
        sqlite3_reset (insert);
    }
    exec ("COMMIT");
    sqlite3_finalize (insert); sqlite3_finalize (move);
}

void Database::remove (const std::vector<juce::int64>& ids)
{
    if (ids.empty()) return;
    const juce::ScopedLock sl (lock);
    auto* s = prepare ("DELETE FROM samples WHERE id=?");
    if (s == nullptr) return;
    exec ("BEGIN IMMEDIATE");
    for (auto id : ids) { sqlite3_bind_int64 (s, 1, id); sqlite3_step (s); sqlite3_reset (s); }
    exec ("COMMIT");
    sqlite3_finalize (s);
}
}
