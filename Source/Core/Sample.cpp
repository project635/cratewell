#include "Sample.h"
#include <cstring>

namespace cw
{
using juce::String;

namespace key
{
    static const char* const notes[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    String name (int k)
    {
        if (k < 0 || k > 35) return {};
        return String (notes[k % 12]) + (k < 12 ? " maj" : k < 24 ? " min" : "");
    }

    String camelot (int k)
    {
        if (k < 0 || k >= 24) return {};
        const bool minor = k >= 12;
        // A minor and its relative C major share number 8; each fifth up adds one.
        const int majorTonic = minor ? (k + 3) % 12 : k;
        return String ((majorTonic * 7 + 7) % 12 + 1) + (minor ? "A" : "B");
    }

    int parse (const String& text)
    {
        auto t = text.trim();
        if (t.isEmpty()) return none;

        if (juce::CharacterFunctions::isDigit (t[0]))
        {
            const auto wanted = t.toUpperCase();
            for (int k = 0; k < 24; ++k) if (camelot (k) == wanted) return k;
            return none;
        }

        static const int semis[] { 9, 11, 0, 2, 4, 5, 7 };
        const auto letter = juce::CharacterFunctions::toUpperCase (t[0]);
        if (letter < 'A' || letter > 'G') return none;
        int pc = semis[letter - 'A'];
        t = t.substring (1);
        if (t.startsWithChar ('#') || t.startsWithChar (0x266f))      { pc += 1;  t = t.substring (1); }
        else if (t.startsWithChar ('b') || t.startsWithChar (0x266d)) { pc += 11; t = t.substring (1); }
        pc %= 12;

        t = t.trim();
        if (t.isEmpty()) return 24 + pc;
        if (t == "m") return 12 + pc;
        if (t == "M") return pc;
        t = t.toLowerCase();
        if (t == "min" || t == "minor") return 12 + pc;
        if (t == "maj" || t == "major") return pc;
        return none;
    }
}

String Sample::badge() const
{
    if (isMidi()) return "MIDI";
    if (ext == "aif" || ext == "aiff" || ext == "aifc") return "AIFF";
    return ext.toUpperCase();
}

void setPath (Sample& s, const String& full)
{
    const auto slash = juce::jmax (full.lastIndexOfChar ('/'), full.lastIndexOfChar ('\\'));
    const auto file = full.substring (slash + 1);
    s.folder = full.substring (0, juce::jmax (0, slash));
    s.name = file.upToLastOccurrenceOf (".", false, false);
    s.extension = file.fromLastOccurrenceOf (".", false, false);
    s.ext = s.extension.toLowerCase();
    if (s.ext == s.extension) s.ext = s.extension;      // share the text
}

String Sample::path() const
{
    return folder + (folder.containsChar ('\\') || folder.endsWithChar (':') ? "\\" : "/") + name + "." + extension;
}

std::string naturalKey (const String& text)
{
    const auto lower = text.toLowerCase();
    const auto* p = lower.toRawUTF8();
    std::string out;
    out.reserve (std::strlen (p) + 4);
    while (*p != 0)
    {
        if (*p < '0' || *p > '9') { out += *p++; continue; }
        // A number becomes '0', its digit count, then its digits, so longer numbers sort later.
        while (*p == '0' && p[1] >= '0' && p[1] <= '9') ++p;
        const auto* start = p;
        while (*p >= '0' && *p <= '9') ++p;
        out += '0'; out += (char) std::min<std::ptrdiff_t> (100, p - start); out.append (start, p);
    }
    return out;
}

bool isSupported (const String& e)
{
    static const juce::StringArray all { "wav", "aif", "aiff", "aifc", "mp3", "flac", "ogg", "mid", "midi",
                                         "wma", "m4a", "aac", "rx2", "rex" };
    return all.contains (e, true);
}

String className (SoundClass c)
{
    switch (c)
    {
        case SoundClass::oneShot: return "One-shot";
        case SoundClass::loop:    return "Loop";
        case SoundClass::midi:    return "MIDI";
        case SoundClass::other:   break;
    }
    return "Other";
}

String originName (Origin o)
{
    switch (o)
    {
        case Origin::fileName: return "from the file name";
        case Origin::metadata: return "stored in the file";
        case Origin::analysis: return "detected";
        case Origin::user:     return "set by you";
        case Origin::none:     break;
    }
    return "unknown";
}

String formatLength (double s)
{
    if (s <= 0) return "-";
    if (s < 10) return String (s, 2) + " s";
    if (s < 60) return String (s, 1) + " s";
    const auto whole = juce::roundToInt (s);
    return String (whole / 60) + ":" + String (whole % 60).paddedLeft ('0', 2);
}

String formatBpm (double b)
{
    if (b <= 0) return "-";
    return std::abs (b - std::round (b)) < 0.05 ? String (juce::roundToInt (b)) : String (b, 1);
}
}
