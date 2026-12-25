// Core tests: names, analysis, database, scanning and search. No interface needed.
#include "../Source/Core/Analysis.h"
#include "../Source/Core/NameParser.h"
#include "../Source/Core/Query.h"
#include "../Source/Core/Scanner.h"
#include "../Source/Audio/MidiPreview.h"
#include "../Source/Platform/FileDrag.h"
#include "../Source/Core/LibraryEngine.h"
#include <mutex>
#include <cstdio>
#include <cmath>

using namespace cw;
using juce::String; using juce::File;
static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); } } while (false)

namespace
{
constexpr double fs = 44100;
void writeWav (const File& f, const std::vector<float>& x, int bits = 16)
{
    f.getParentDirectory().createDirectory(); f.deleteFile();
    std::unique_ptr<juce::OutputStream> out = f.createOutputStream();
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (fs).withNumChannels (1).withBitsPerSample (bits));
    const float* p = x.data(); w->writeFromFloatArrays (&p, 1, (int) x.size());
}
void addTone (std::vector<float>& x, double at, double len, int note, float gain)
{
    const auto f = 440 * std::pow (2.0, (note - 69) / 12.0);
    for (size_t i = 0; i < (size_t) (len * fs) && i + (size_t) (at * fs) < x.size(); ++i)
    {
        const double t = (double) i / fs, e = std::min (1.0, t * 200) * std::exp (-t * 2);
        double v = 0; for (int h = 1; h < 6; ++h) v += std::sin (2 * juce::MathConstants<double>::pi * f * h * t) / (h * h);
        x[i + (size_t) (at * fs)] += (float) (v * e * gain);
    }
}
std::vector<float> drums (double bpm, int beats, juce::Random& rnd)
{
    const auto beat = 60 / bpm;
    std::vector<float> x ((size_t) std::llround (beats * beat * fs), 0.0f);
    auto hit = [&] (double at, double decay, double tone, float gain)
    {
        double ph = 0;
        for (size_t i = 0; i < (size_t) (0.25 * fs) && i + (size_t) (at * fs) < x.size(); ++i)
        {
            const double t = (double) i / fs;
            ph += 2 * juce::MathConstants<double>::pi * (tone + tone * 2 * std::exp (-t * 40)) / fs;
            x[i + (size_t) (at * fs)] += gain * (float) (std::exp (-t * decay) * (tone > 0 ? std::sin (ph) : rnd.nextFloat() * 2 - 1));
        }
    };
    for (int b = 0; b < beats; ++b)
    {
        if (b % 2 == 0) hit (b * beat, 12, 55, 0.8f); else hit (b * beat, 18, 0, 0.5f);
        if (b % 4 == 2) hit ((b + 0.5) * beat, 12, 55, 0.6f);
        for (int e = 0; e < 2; ++e) hit ((b + e * 0.5) * beat, 60, 0, 0.2f);
    }
    return x;
}
File writeMidi (const File& f, double bpm, const std::vector<int>& notes, int channel = 1, int extraChannel = 0)
{
    juce::MidiMessageSequence t;
    if (bpm > 0) t.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60e6 / bpm)));
    t.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4));
    for (int i = 0; i < (int) notes.size(); ++i)
        for (int c : { channel, extraChannel })
            if (c > 0)
            {
                t.addEvent (juce::MidiMessage::noteOn (c, notes[(size_t) i], (juce::uint8) 100), i * 480);
                t.addEvent (juce::MidiMessage::noteOff (c, notes[(size_t) i]), i * 480 + 480);
            }
    juce::MidiFile m; m.setTicksPerQuarterNote (480); m.addTrack (t);
    f.getParentDirectory().createDirectory(); f.deleteFile();
    juce::FileOutputStream out (f); m.writeTo (out); return f;
}
Sample analyse (const File& f)
{
    static juce::AudioFormatManager formats; if (formats.getNumKnownFormats() == 0) registerFormats (formats);
    Sample s; setPath (s, f.getFullPathName()); analyseFile (s, formats, 2.0); return s;
}

void testNames()
{
    struct Case { const char* name; double bpm; bool certain; const char* key; };
    for (auto c : std::initializer_list<Case> {
        { "Dark Trap Loop 140bpm Cmin", 140, true, "C min" }, { "140 BPM - F# minor - Keys", 140, true, "F# min" },
        { "DH_Wide_Bass_Loop_14_124_G#m", 124, false, "G# min" }, { "bpm92_Ab_Rhodes", 92, true, "G#" },
        { "Melody_85_Dmaj", 85, false, "D maj" }, { "Kick A", 0, false, "" }, { "Snare 120", 0, false, "" },
        { "808 Sub C", 0, false, "C" }, { "Kick 808 03", 0, false, "" }, { "Vinyl Loop 87.5bpm Bb", 87.5, true, "A#" },
        { "Big Clap", 0, false, "" }, { "Pad 8A 120bpm", 120, true, "A min" }, { "Am I Dreaming 90bpm", 90, true, "A min" },
        { "Drum Loop 001", 0, false, "" }, { "Bell A minor", 0, false, "A min" }, { "", 0, false, "" }, { "bpm", 0, false, "" } })
    {
        const auto r = parseName (c.name);
        const bool ok = std::abs (r.bpm - c.bpm) < 0.01 && r.bpmCertain == c.certain && key::name (r.key) == c.key;
        if (! ok) std::printf ("  name '%s' gave %.1f %d '%s'\n", c.name, r.bpm, r.bpmCertain, key::name (r.key).toRawUTF8());
        CHECK (ok);
    }
    CHECK (parseName ("Clap One-Shot").saysOneShot); CHECK (parseName ("clap_oneshot_1").saysOneShot); CHECK (parseName ("TopLoops 3").saysLoop);
    CHECK (key::camelot (key::parse ("Am")) == "8A"); CHECK (key::camelot (key::parse ("C maj")) == "8B");
    CHECK (key::camelot (key::parse ("F# maj")) == "2B"); CHECK (key::camelot (key::parse ("Ebm")) == "2A"); CHECK (key::camelot (key::parse ("E maj")) == "12B");
    for (int k = 0; k < 24; ++k) { CHECK (key::parse (key::name (k)) == k); CHECK (key::parse (key::camelot (k)) == k); }

    auto cls = [] (const char* path, double len, double bpm = 0, Origin o = Origin::none)
    { Sample s; setPath (s, path); s.length = len; s.bpm = bpm; s.bpmOrigin = o; return classify (s, 2.0); };
    CHECK (cls ("/a/Kick_01.wav", 0.4) == SoundClass::oneShot);
    CHECK (cls ("/a/One Shots/Riser.wav", 6) == SoundClass::oneShot);
    CHECK (cls ("/a/Loops/Short.wav", 1.2) == SoundClass::loop);
    CHECK (cls ("/a/One Shots and Loops/Riser.wav", 6) == SoundClass::other);
    CHECK (cls ("/a/One Shots and Loops/Tick.wav", .1) == SoundClass::oneShot);
    CHECK (cls ("/a/Loops/Clap One Shot.wav", 3) == SoundClass::oneShot);
    CHECK (cls ("/a/fast 180bpm.wav", 1.33, 180, Origin::fileName) == SoundClass::loop);
    CHECK (cls ("/a/Song.wav", 200, 120, Origin::analysis) == SoundClass::other);
    CHECK (cls ("/a/x.mid", 1) == SoundClass::midi);
}

void testAnalysis (const File& dir)
{
    juce::Random rnd (3);
    int right = 0, count = 0;
    for (double bpm : { 72.0, 85.0, 92.5, 100.0, 118.0, 128.0, 140.0, 174.0 })
        for (int beats : { 8, 16 })
        {
            const auto f = dir.getChildFile ("loop" + String (count++) + ".wav");
            writeWav (f, drums (bpm, beats, rnd));
            const auto s = analyse (f);
            const bool ok = std::abs (s.bpm - bpm) < 0.3;
            // Half and double time are the same drum pattern to any detector (hence the x2 and /2 buttons).
            CHECK (ok || std::abs (s.bpm - bpm * 2) < 0.6 || std::abs (s.bpm - bpm / 2) < 0.3);
            right += ok;
            if (! ok) std::printf ("  tempo %.1f (%d beats) detected as %.2f\n", bpm, beats, s.bpm);
            CHECK (s.key == key::none);         // drums must not invent a key
        }
    std::printf ("tempo: %d/%d synthetic drum loops exact\n", right, count);
    CHECK (right >= count - 4);

    int keys = 0;
    for (int tonic = 0; tonic < 12; ++tonic)
        for (bool minor : { false, true })
        {
            std::vector<float> x ((size_t) (8 * fs), 0.0f);
            const int third = minor ? 3 : 4;
            const int chords[4][3] { { 0, third, 7 }, { 5, 5 + third, 12 }, { 7, minor ? 10 : 11, 14 }, { 0, third, 7 } };
            for (int c = 0; c < 4; ++c) for (int n : chords[c]) addTone (x, c * 2.0, 2.0, 48 + tonic + n, 0.12f);
            const auto f = dir.getChildFile ("chords.wav"); writeWav (f, x);
            const auto s = analyse (f);
            const bool ok = s.key == tonic + (minor ? 12 : 0);
            keys += ok;
            if (! ok) std::printf ("  key %s detected as %s\n", key::name (tonic + (minor ? 12 : 0)).toRawUTF8(), key::name (s.key).toRawUTF8());
        }
    std::printf ("key: %d/24 synthetic progressions exact\n", keys);
    CHECK (keys >= 22);

    int notes = 0;
    for (int n = 28; n < 76; n += 3)
    {
        std::vector<float> x ((size_t) (1.2 * fs), 0.0f); addTone (x, 0, 1.2, n, 0.5f);
        const auto f = dir.getChildFile ("hit.wav"); writeWav (f, x, 24);
        const auto s = analyse (f); notes += s.key == 24 + n % 12;
        CHECK (s.soundClass == SoundClass::oneShot); CHECK (s.bits == 24);
    }
    std::printf ("note: %d/16 pitched one-shots exact\n", notes);
    CHECK (notes >= 15);

    // A full-scale 997 Hz sine in one channel reads -3.01 LUFS by definition.
    std::vector<float> sine ((size_t) (3 * fs));
    for (size_t i = 0; i < sine.size(); ++i) sine[i] = (float) std::sin (2 * juce::MathConstants<double>::pi * 997 * (double) i / fs);
    const auto f = dir.getChildFile ("sine.wav"); writeWav (f, sine, 24);
    CHECK (std::abs (analyse (f).loudness + 3.01f) < 0.1f);

    writeWav (dir.getChildFile ("silence.wav"), std::vector<float> (44100 * 3, 0.0f));
    const auto quiet = analyse (dir.getChildFile ("silence.wav"));
    CHECK (! quiet.failed && quiet.bpm == 0 && quiet.key == key::none);
    writeWav (dir.getChildFile ("tiny.wav"), { 0.5f }); CHECK (! analyse (dir.getChildFile ("tiny.wav")).failed);

    for (auto* n : { "broken.wav", "broken.mp3", "broken.flac", "broken.ogg", "broken.aif", "broken.mid" })
    {
        const auto b = dir.getChildFile (n); b.replaceWithText ("this is not music, just text that is long enough to look like a header maybe");
        CHECK (analyse (b).failed);
        b.replaceWithText (""); CHECK (analyse (b).failed);
    }

    const auto m = analyse (writeMidi (dir.getChildFile ("mel.mid"), 90, { 60, 63, 67, 65, 63, 62, 60, 67 }));
    CHECK (std::abs (m.bpm - 90) < 0.01); CHECK (m.key == 12); CHECK (m.notes == 8); CHECK (std::abs (m.bars - 2) < 0.01);
    CHECK (std::abs (m.length - 8 * 60 / 90.0) < 0.01); CHECK (m.midiChannels == 1); CHECK (m.thumb.size() == 24); CHECK (m.timeSignature == "4/4");
    CHECK (analyse (writeMidi (dir.getChildFile ("two.midi"), 0, { 60, 64 }, 1, 2)).midiChannels == 2);
    CHECK (analyse (dir.getChildFile ("two.midi")).bpm == 0);
}

void testLibrary (const File& dir)
{
    const auto music = dir.getChildFile ("music"), dbFile = dir.getChildFile ("lib.db");
    dbFile.deleteFile();
    std::vector<float> hit ((size_t) (0.3 * fs), 0.0f); addTone (hit, 0, 0.3, 60, 0.5f);
    for (auto* n : { "Kits/Kick 1.wav", "Kits/Kick 2.wav", "Kits/Kick 10.wav", "Kits/._Kick 1.wav", "Kits/Caf\xc3\xa9 \xe9\x9f\xb3.wav", "Kits 2/Snare.wav" })
        writeWav (music.getChildFile (String::fromUTF8 (n)), hit);
    writeMidi (music.getChildFile ("Midi/Chords Am 90bpm.mid"), 90, { 57, 60, 64 });
    music.getChildFile ("notes.txt").replaceWithText ("x");

    Database db (dbFile);
    CHECK (db.open().wasOk());
    db.addRoot (music.getFullPathName()); db.addRoot (music.getFullPathName());
    CHECK (db.getRoots().size() == 1);

    int changes = 0; std::vector<juce::int64> removed;
    Scanner scan (dbFile);
    int moves = 0;
    scan.onChanged = [&] (auto v) { changes += (int) v.size(); };
    scan.onMoved = [&] (auto v) { moves += (int) v.size(); };
    scan.onRemoved = [&] (auto v) { removed = v; };
    auto runScan = [&] { changes = 0; removed.clear(); scan.start (2.0); while (scan.isRunning()) juce::Thread::sleep (5); };

    runScan();
    auto all = db.loadAll();
    CHECK (all.size() == 6);
    for (auto& s : all) CHECK (s.analysed && ! s.failed);
    runScan(); CHECK (changes == 0);                        // nothing is read twice

    auto find = [&] (const String& n) { for (auto& s : db.loadAll()) if (s.name == n) return s; return Sample(); };
    CHECK (find (String::fromUTF8 ("Caf\xc3\xa9 \xe9\x9f\xb3")).id != 0);

    // Edits survive both a content change and a move to another folder.
    auto kick = find ("Kick 1"); const auto id = kick.id;
    kick.favourite = true; kick.bpm = 77; kick.bpmOrigin = Origin::user; kick.soundClass = SoundClass::loop; kick.classByUser = true;
    std::vector<Sample> one { kick }; db.save (one);
    hit.resize (hit.size() + 5000); writeWav (music.getChildFile ("Kits/Kick 1.wav"), hit);
    runScan(); CHECK (changes == 1);
    kick = find ("Kick 1"); CHECK (kick.id == id && kick.favourite && kick.bpm == 77 && kick.soundClass == SoundClass::loop);
    music.getChildFile ("Moved").createDirectory();
    music.getChildFile ("Kits/Kick 1.wav").moveFileTo (music.getChildFile ("Moved/Kick 1.wav"));
    runScan(); kick = find ("Kick 1");
    CHECK (moves == 1 && kick.favourite && kick.bpm == 77 && kick.analysed && kick.folder.endsWith ("Moved") && db.loadAll().size() == 6);
    CHECK (File (kick.path()).existsAsFile());

    // An edit made while the scanner holds an older copy is not overwritten.
    auto stale = find ("Kick 2"); auto edited = stale;
    edited.favourite = true; edited.key = 5; edited.keyOrigin = Origin::user;
    one = { edited }; db.save (one);
    stale.length = 9; stale.bpm = 88; one = { stale }; db.save (one, true);
    edited = find ("Kick 2"); CHECK (edited.favourite && edited.key == 5 && edited.bpm == 88 && edited.length == 9);

    // A deleted file goes; a missing drive does not take its library with it.
    music.getChildFile ("Kits 2/Snare.wav").deleteFile(); runScan();
    CHECK (removed.size() == 1 && db.loadAll().size() == 5);
    const auto hidden = dir.getChildFile ("unplugged"); music.moveFileTo (hidden); runScan();
    CHECK (removed.empty() && db.loadAll().size() == 5);
    hidden.moveFileTo (music);

    db.removeRoot (music.getFullPathName()); CHECK (db.loadAll().empty() && db.getRoots().isEmpty());
    CHECK (isInside ("/a/Drums/x.wav", "/a/Drums")); CHECK (! isInside ("/a/Drums 2/x.wav", "/a/Drums")); CHECK (isInside ("D:\\x.wav", "D:\\"));
}

void testQuery()
{
    auto make = [] (const char* path, double len, double bpm, int k, SoundClass c) { Sample s; setPath (s, path); s.length = len; s.bpm = bpm; s.key = k; s.soundClass = c; return s; };
    const auto kick = make ("/lib/Trap Kit/Kick Hard.wav", 0.4, 0, key::none, SoundClass::oneShot);
    const auto loop = make ("/lib/Trap Kit/Drum Loop.mp3", 5.3, 91.8, 12, SoundClass::loop);
    const auto midi = make ("/lib/Midi/Chords.midi", 5, 120, 21, SoundClass::midi);
    auto hits = [&] (const char* text) { Query q; q.addText (text); return String (Matcher (q) (kick) ? "k" : "") + (Matcher (q) (loop) ? "l" : "") + (Matcher (q) (midi) ? "m" : ""); };
    CHECK (hits ("") == "klm"); CHECK (hits ("trap") == "kl"); CHECK (hits ("KICK hard") == "k"); CHECK (hits ("trap -loop") == "k");
    CHECK (hits ("\"hard kick\"").isEmpty()); CHECK (hits ("\"kick hard\"") == "k");
    CHECK (hits ("bpm:92") == "l"); CHECK (hits ("bpm:90-125") == "lm"); CHECK (hits ("bpm:>100") == "m"); CHECK (hits ("len:<1.5") == "k"); CHECK (hits ("len:2-6") == "lm");
    CHECK (hits ("key:Cm") == "l"); CHECK (hits ("key:8A") == "m"); CHECK (hits ("key:C") == "l"); CHECK (hits ("type:mid") == "m"); CHECK (hits ("type:wav,mp3") == "kl");
    CHECK (hits ("is:oneshot") == "k"); CHECK (hits ("folder:midi") == "m"); CHECK (hits ("bpm:") == "klm"); CHECK (hits ("bpm:abc") == "klm"); CHECK (hits ("-") == "klm");
    // Blank tempo stays last in both directions; ties fall back to length.
    auto before = [] (const Sample& x, int rx, const Sample& y, int ry, SortBy by, bool up) { return makeSortKey (x, by, up, rx, 0) < makeSortKey (y, by, up, ry, 0); };
    CHECK (before (loop, 1, kick, 0, SortBy::bpm, true)); CHECK (before (loop, 1, kick, 0, SortBy::bpm, false));
    CHECK (before (loop, 0, midi, 1, SortBy::bpm, true)); CHECK (before (midi, 1, loop, 0, SortBy::bpm, false));
    CHECK (before (kick, 0, loop, 1, SortBy::length, true)); CHECK (before (loop, 1, kick, 0, SortBy::name, false));
    CHECK (naturalKey ("Kick 2") < naturalKey ("Kick 10")); CHECK (naturalKey ("kick 02") < naturalKey ("KICK 3")); CHECK (naturalKey ("Kick 007") == naturalKey ("kick 7"));
    CHECK (hits ("KIT") == "kl"); CHECK (hits ("caf\xc3\xa9").isEmpty());
}
}

namespace
{
void testMidiPlayback (const File& dir)
{
    auto level = [] (const juce::AudioBuffer<float>& b, double from, double to) { return b.getMagnitude (0, (int) (from * fs), (int) ((to - from) * fs)); };
    auto render = [] (MidiPreview& m, double seconds)
    {
        juce::AudioBuffer<float> all (2, (int) (seconds * fs)); all.clear();
        for (int p = 0; p < all.getNumSamples(); p += 512) m.getNextAudioBlock ({ &all, p, std::min (512, all.getNumSamples() - p) });
        return all;
    };
    MidiPreview two ({ { 0.5, 0.4, 1, 60, 0, 0.8f }, { 1.5, 0.4, 10, 36, 0, 1.0f } }, {});
    auto out = render (two, 3);
    CHECK (level (out, 0, 0.49) < 1e-6f); CHECK (level (out, 0.5, 0.8) > 0.05f); CHECK (level (out, 1.5, 1.6) > 0.1f); CHECK (level (out, 2.8, 3) < 0.01f);
    CHECK (out.getMagnitude (0, out.getNumSamples()) < 1.0f);
    two.setNextReadPosition ((juce::int64) (1.4 * fs)); out = render (two, 0.3); CHECK (level (out, 0, 0.09) < 1e-6f && level (out, 0.1, 0.2) > 0.1f);
    two.setLooping (true); two.setNextReadPosition (0); out = render (two, 4); CHECK (level (out, 2.4, 2.6) > 0.05f);       // second time round

    // The pitch that comes out is the pitch that went in.
    MidiPreview a4 ({ { 0, 2, 1, 69, 0, 0.9f } }, {});
    out = render (a4, 1.5); std::vector<float> mono;
    writeWav (dir.getChildFile ("a4.wav"), std::vector<float> (out.getReadPointer (0), out.getReadPointer (0) + out.getNumSamples()), 24);
    CHECK (analyse (dir.getChildFile ("a4.wav")).key == 24 + 9);

    std::vector<MidiNote> dense; for (int i = 0; i < 400; ++i) dense.push_back ({ i * 0.005, 3, 1 + i % 16, 30 + i % 70, 0, 1.0f });
    MidiPreview many (dense, {}); out = render (many, 3); for (int i = 0; i < out.getNumSamples(); ++i) if (! std::isfinite (out.getSample (0, i))) { CHECK (false); break; }
    CHECK (SoundFont::load (dir.getChildFile ("a4.wav")) == nullptr);
}

void testDragPreparation (const File& dir)
{
    const auto one = analyse (writeMidi (dir.getChildFile ("One.mid"), 90, { 60, 62 }));
    CHECK (prepareForDrag (one, { false, true }).getFullPathName() == one.path());
    const auto longExt = analyse (writeMidi (dir.getChildFile ("Long.midi"), 90, { 60, 62 }));
    const auto renamed = prepareForDrag (longExt, {});
    CHECK (renamed.getFileName() == "Long.mid" && renamed.hasIdenticalContentTo (File (longExt.path())));

    const auto two = analyse (writeMidi (dir.getChildFile ("Two.mid"), 90, { 60, 62 }, 1, 3));
    CHECK (prepareForDrag (two, {}).getFullPathName() == two.path());
    const auto merged = analyse (prepareForDrag (two, { false, true }));
    CHECK (merged.midiChannels == 1 && merged.notes == 4 && std::abs (merged.bpm - 90) < 0.01 && std::abs (merged.length - two.length) < 0.001);
    const auto withDrums = analyse (writeMidi (dir.getChildFile ("Drums.mid"), 90, { 40, 42 }, 1, 10));
    CHECK (analyse (prepareForDrag (withDrums, { false, true })).notes == 2);
    for (auto& f : { renamed, prepareForDrag (two, { false, true }), prepareForDrag (withDrums, { false, true }) }) f.getParentDirectory().deleteRecursively();
}

/** Runs a real engine and waits for the answer to each request, as the window does. */
struct EngineRig
{
    explicit EngineRig (const File& f) : engine (f)
    {
        engine.onView = [this] (auto v) { const std::lock_guard g (m); view = v; };
        engine.onLoaded = [this] { loaded = true; };
        engine.start();
    }
    std::shared_ptr<const LibraryView> ask (const char* text, SortBy by = SortBy::name, bool up = true, std::vector<juce::int64> follow = {}, View which = View::all, const String& folder = {})
    {
        Query q; q.addText (text); q.folder = folder; if (which != View::all) q.view = which;
        const auto t = juce::Time::getMillisecondCounterHiRes();
        const int n = engine.setQuery (q, by, up, follow);
        for (;;)
        {
            { const std::lock_guard g (m); if (view != nullptr && view->request == n) { took = juce::Time::getMillisecondCounterHiRes() - t; return view; } }
            juce::Thread::sleep (1);
        }
    }
    bool eventually (std::function<bool (const LibraryView&)> ok)
    {
        for (int i = 0; i < 4000; ++i) { { const std::lock_guard g (m); if (view != nullptr && ok (*view)) return true; } juce::Thread::sleep (2); }
        return false;
    }
    std::mutex m; std::shared_ptr<const LibraryView> view; std::atomic<bool> loaded { false }; double took = 0; LibraryEngine engine;
};

void testEngine (const File& dir)
{
    const auto file = dir.getChildFile ("engine.db"); file.deleteFile();
    auto make = [] (const char* path, double len, SoundClass c) { Sample s; setPath (s, path); s.length = len; s.soundClass = c; s.analysed = true; return s; };
    std::vector<Sample> all { make ("/lib/Kits/Kick 10.wav", .3, SoundClass::oneShot), make ("/lib/Kits/Kick 2.wav", .4, SoundClass::oneShot), make ("/lib/Loops/A/Beat.WAV", 5, SoundClass::loop) };
    { Database db (file); CHECK (db.open().wasOk()); db.addRoot ("/lib"); db.save (all); }

    EngineRig rig (file);
    auto v = rig.ask ("");
    CHECK (v->rows.size() == 3 && v->rows[0]->name == "Beat" && v->rows[1]->name == "Kick 2" && v->rows[2]->name == "Kick 10");
    CHECK (v->rows[0]->path() == "/lib/Loops/A/Beat.WAV");      // the extension's own case is kept
    CHECK (v->counts[1] == 2 && v->counts[2] == 1 && v->folders->children[0]->count == 3 && v->folders->children[0]->children.size() == 2);
    v = rig.ask ("kick", SortBy::length, false, { all[0].id, all[2].id });
    CHECK (v->rows.size() == 2 && v->rows[0]->name == "Kick 2");
    for (auto& f : v->followed) CHECK (f.id == all[0].id ? f.row == 1 : f.row == -1);
    CHECK (rig.ask ("", SortBy::name, true, {}, View::all, "/lib/Loops")->rows.size() == 1);

    // Edits show up, are saved, and are not undone by a scan result made from an older copy.
    rig.engine.edit ({ all[0].id }, [] (Sample& s) { s.favourite = true; s.bpm = 99; s.bpmOrigin = Origin::user; });
    auto stale = all[0]; stale.length = 7; rig.engine.merge ({ stale });
    CHECK (rig.eventually ([&] (auto& x) { return x.counts[4] == 1; }));
    v = rig.ask ("kick"); CHECK (v->rows[1]->favourite && v->rows[1]->bpm == 99 && v->rows[1]->length == 7);
    { Database db (file); CHECK (db.open().wasOk()); CHECK (db.load ({ all[0].id })[0].bpm == 99); }

    auto extra = make ("/lib/New/Kick 3.wav", .2, SoundClass::oneShot); extra.id = 77; rig.engine.merge ({ extra }); rig.engine.remove ({ all[2].id });
    v = rig.ask (""); CHECK (v->rows.size() == 3 && v->rows[1]->name == "Kick 3" && v->total == 3);
    rig.engine.reclassify (0.1);
    CHECK (rig.eventually ([] (auto& x) { return x.counts[1] == 0; }));
    std::atomic<bool> done { false };
    rig.engine.removeRoot ("/lib", [&] { done = true; });
    CHECK (rig.eventually ([&] (auto& x) { return done && x.total == 0; }));
}

void testLargeLibrary (const File& dir)
{
    // A million files in 50,000 folders: the size of a real producer's drive.
    constexpr int files = 1000000, folderCount = 50000;
    const auto file = dir.getChildFile ("large.db"); file.deleteFile();
    juce::Random r (1);
    static const char* const kinds[] { "Kick", "Snare", "Hat", "Bass Loop", "Pad", "Vox Chop", "808", "Clap" };
    {
        Database db (file); CHECK (db.open().wasOk()); db.addRoot ("/lib");
        std::vector<Sample> batch;
        for (int i = 0; i < files; ++i)
        {
            const int f = i % folderCount;
            Sample s;
            setPath (s, "/lib/Producer " + String (f % 40) + "/Pack Collection Vol " + String (f / 25) + "/Folder " + String (f % 25) + "/" + kinds[r.nextInt (8)] + " " + String (i) + ".wav");
            s.length = r.nextDouble() * 10; s.bpm = i % 3 ? 0 : 60 + r.nextInt (120); s.analysed = true; s.thumb.resize (96, 90);
            batch.push_back (std::move (s));
            if (batch.size() == 20000) { db.save (batch); batch.clear(); }
        }
    }
    const auto t = juce::Time::getMillisecondCounterHiRes();
    EngineRig rig (file);
    auto v = rig.ask ("");
    std::printf ("1,000,000 files: opened in %.0f ms", juce::Time::getMillisecondCounterHiRes() - t);
    CHECK (v->rows.size() == (size_t) files && v->folders->children[0]->children.size() == 40);
    v = rig.ask ("kick 12"); std::printf (", search %.0f ms", rig.took); CHECK (rig.took < 5000 && ! v->rows.empty());
    v = rig.ask ("", SortBy::length); std::printf (", sort %.0f ms", rig.took); CHECK (rig.took < 8000);
    for (size_t i = 1; i < 5000; ++i) if (v->rows[i - 1]->length > v->rows[i]->length) { CHECK (false); break; }
    v = rig.ask ("", SortBy::folder); std::printf (", by folder %.0f ms", rig.took);
    const auto stop = juce::Time::getMillisecondCounterHiRes();
    { rig.engine.setQuery ({}, SortBy::bpm, true, {}); rig.engine.requestStop(); }
    std::printf (", stop request %.1f ms\n", juce::Time::getMillisecondCounterHiRes() - stop);
    file.deleteFile();
}
}

/** With a folder argument: scans it and prints what was found, for judging detection on real packs. */
static int survey (const File& folder)
{
    const auto dbFile = File::createTempFile (".db");
    Database db (dbFile); if (db.open().failed()) return 1;
    db.addRoot (folder.getFullPathName());
    Scanner scan (dbFile);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    scan.start (2.0); while (scan.isRunning()) juce::Thread::sleep (20);
    const auto took = (juce::Time::getMillisecondCounterHiRes() - start) / 1000;
    const auto all = db.loadAll();
    for (auto& s : all)
        std::printf ("%s\t%s\t%.2f\t%.2f\t%d\t%s\t%d\t%s\t%d\n", s.folder.fromLastOccurrenceOf ("/", false, false).toRawUTF8(), s.name.toRawUTF8(),
                     s.length, s.bpm, (int) s.bpmOrigin, key::name (s.key).toRawUTF8(), (int) s.keyOrigin, className (s.soundClass).toRawUTF8(), s.failed);
    std::fprintf (stderr, "%d files in %.1f s\n", (int) all.size(), took);
    dbFile.deleteFile();
    return 0;
}

int main (int argc, char** argv)
{
    if (argc > 1) return survey (File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[1])));
    const auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("cratewell-tests");
    dir.deleteRecursively(); dir.createDirectory();
    testNames(); testAnalysis (dir); testLibrary (dir); testQuery(); testMidiPlayback (dir); testDragPreparation (dir); testEngine (dir); testLargeLibrary (dir);
    dir.deleteRecursively();
    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
