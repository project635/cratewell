#include "NameParser.h"
#include <cmath>

namespace cw
{
using juce::String;
using juce::CharacterFunctions;

namespace
{
    // Splits on anything that is not a letter, digit, # or decimal point.
    juce::StringArray tokenise (const String& text)
    {
        juce::StringArray out;
        String word;
        const auto n = text.length();
        for (int i = 0; i <= n; ++i)
        {
            const auto c = i < n ? text[i] : juce::juce_wchar (' ');
            const bool point = c == '.' && i > 0 && i + 1 < n && CharacterFunctions::isDigit (text[i - 1])
                                                              && CharacterFunctions::isDigit (text[i + 1]);
            if (CharacterFunctions::isLetterOrDigit (c) || c == '#' || point) word << c;
            else if (word.isNotEmpty()) { out.add (word); word.clear(); }
        }
        return out;
    }

    double number (const String& t) { return t.containsOnly ("0123456789.") && t.isNotEmpty() ? t.getDoubleValue() : 0.0; }
    bool plausible (double b, double lo, double hi) { return b >= lo && b <= hi; }

    // Words that make a lone trailing letter ("808 Sub C") a note rather than a variant ("Kick C").
    bool isTonal (const String& lower)
    {
        for (auto* w : { "808", "bass", "sub", "key", "chord", "pad", "lead", "pluck", "synth", "note", "piano",
                         "bell", "guitar", "string", "organ", "flute", "brass", "arp", "melod", "stab", "rhodes" })
            if (lower.contains (w)) return true;
        return false;
    }

    void readHints (const String& text, bool& oneShot, bool& loop)
    {
        const auto t = text.toLowerCase().replaceCharacters ("_-.", "   ");
        oneShot = t.contains ("one shot") || t.contains ("oneshot") || t.contains ("1 shot") || t.contains ("1shot");
        loop = false;
        for (auto& w : tokenise (t)) loop = loop || w.startsWith ("loop") || w.endsWith ("loop") || w.endsWith ("loops");
    }
}

NameInfo parseName (const String& name)
{
    NameInfo r;
    readHints (name, r.saysOneShot, r.saysLoop);
    const auto words = tokenise (name);
    const auto lower = name.toLowerCase();
    int bpmAt = -2;

    // 1. BPM written out: "92bpm", "92 bpm", "bpm92", "bpm 92"
    for (int i = 0; i < words.size() && r.bpm == 0; ++i)
    {
        const auto w = words[i].toLowerCase();
        double v = 0;
        if (w == "bpm")               { v = number (words[i - 1]); bpmAt = i - 1; if (v == 0) { v = number (words[i + 1]); bpmAt = i + 1; } }
        else if (w.endsWith ("bpm"))  { v = number (w.dropLastCharacters (3)); bpmAt = i; }
        else if (w.startsWith ("bpm")){ v = number (w.substring (3)); bpmAt = i; }
        if (plausible (v, 30, 300)) { r.bpm = v; r.bpmCertain = true; }
    }
    if (r.bpm == 0) bpmAt = -2;

    // 2. Key, case-sensitive unless "min"/"maj" is written out
    int keyAt = -1;
    for (int i = 0; i < words.size() && r.key == key::none; ++i)
    {
        const auto& w = words[i];
        const auto next = words[i + 1].toLowerCase();
        const bool nextIsMode = next == "min" || next == "minor" || next == "maj" || next == "major";
        const auto k = key::parse (w);
        const bool digitFirst = CharacterFunctions::isDigit (w[0]);

        if (nextIsMode && ! digitFirst && k >= 24) r.key = key::parse (w + next);
        else if (k == key::none) continue;
        else if (digitFirst) { if (r.bpm > 0) r.key = k; }                       // "8A" only beside a tempo
        else if (w.toLowerCase().contains ("min") || w.toLowerCase().contains ("maj")) r.key = k;
        else if (! CharacterFunctions::isUpperCase (w[0])) continue;
        else if (w.length() > 1) r.key = k;                                      // "Am", "F#", "Bb"
        else if (std::abs (i - bpmAt) == 1 || (i == words.size() - 1 && isTonal (lower))) r.key = k;
        if (r.key != key::none) keyAt = i;
    }

    // 3. A bare number is only taken as a tempo when the name also looks like a loop
    if (r.bpm == 0 && (r.saysLoop || keyAt >= 0))
        for (auto& w : words)
            if (w.length() >= 2 && w[0] != '0' && plausible (number (w), 60, 200)) { r.bpm = number (w); break; }
    return r;
}

bool fitsWholeBeats (double seconds, double bpm)
{
    const auto beats = seconds * bpm / 60.0;
    return bpm > 0 && beats > 1.9 && std::abs (beats - std::round (beats)) < 0.04 + beats * 0.0015;
}

SoundClass classify (const Sample& s, double oneShotSeconds)
{
    if (s.isMidi()) return SoundClass::midi;

    bool oneShot = false, loop = false;
    readHints (s.name, oneShot, loop);
    // Then the nearest folder that commits to one or the other ("One Shots and Loops" says neither).
    auto folder = s.folder.replaceCharacter ('\\', '/');
    for (int depth = 0; depth < 4 && oneShot == loop && folder.isNotEmpty(); ++depth)
    {
        readHints (folder.fromLastOccurrenceOf ("/", false, false), oneShot, loop);
        folder = folder.upToLastOccurrenceOf ("/", false, false);
    }
    if (oneShot != loop) return oneShot ? SoundClass::oneShot : SoundClass::loop;

    const bool tempoTagged = s.bpm > 0 && s.bpmOrigin != Origin::analysis;
    if (s.length > 0 && s.length < oneShotSeconds && ! tempoTagged) return SoundClass::oneShot;
    if (s.bpm > 0 && s.length < 90 && (tempoTagged || fitsWholeBeats (s.length, s.bpm))) return SoundClass::loop;
    return SoundClass::other;
}
}
