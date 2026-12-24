#include "Query.h"
#include "Database.h"

namespace cw
{
using juce::String;

Range parseRange (const String& text)
{
    Range r;
    auto t = text.trim();
    r.active = t.containsAnyOf ("0123456789");
    if (! r.active) return r;
    const auto number = t.trimCharactersAtStart ("<>=").getDoubleValue();
    if (t.startsWithChar ('<'))      r.high = number;
    else if (t.startsWithChar ('>')) r.low = number;
    else if (const auto dash = t.indexOfChar (1, '-'); dash > 0)
    {
        r.low = t.substring (0, dash).getDoubleValue();
        const auto high = t.substring (dash + 1);
        if (high.isNotEmpty()) r.high = high.getDoubleValue();
        if (r.high < r.low) std::swap (r.low, r.high);
    }
    else { r.low = number; r.high = number; }
    return r;
}

void Query::addText (const String& text)
{
    // addTokens keeps quoted phrases together
    juce::StringArray tokens;
    tokens.addTokens (text, " ", "\"");
    for (auto t : tokens)
    {
        t = t.trim();
        if (t.isEmpty() || t == "-") continue;
        const auto colon = t.indexOfChar (':');
        const auto field = t.substring (0, colon).toLowerCase(), value = t.substring (colon + 1).unquoted();
        if (colon > 0)
        {
            if (value.isEmpty()) continue;      // still being typed
            if (field == "bpm")
            {
                bpm = parseRange (value);
                if (bpm.low == bpm.high) { bpm.low -= 0.6; bpm.high += 0.6; }       // "bpm:92" also finds 91.8
                continue;
            }
            if (field == "len" || field == "length")
            {
                length = parseRange (value);
                if (length.low == length.high) { length.low -= 0.25; length.high += 0.25; }
                continue;
            }
            if (field == "key")    { key = key::parse (value); continue; }
            if (field == "type")   { types.addTokens (value.toLowerCase(), ",", {}); continue; }
            if (field == "folder") { folderWords.add (value); continue; }
            if (field == "is")
            {
                const auto v = value.toLowerCase();
                if (v.startsWith ("one"))       view = View::oneShots;
                else if (v.startsWith ("loop")) view = View::loops;
                else if (v.startsWith ("mid"))  view = View::midi;
                else if (v.startsWith ("fav"))  view = View::favourites;
                continue;
            }
        }
        if (t.startsWithChar ('-')) excluded.add (t.substring (1).unquoted());
        else                        words.add (t.unquoted());
    }
}

bool Query::matches (const Sample& s) const
{
    switch (view)
    {
        case View::all:        break;
        case View::oneShots:   if (s.soundClass != SoundClass::oneShot) return false; break;
        case View::loops:      if (s.soundClass != SoundClass::loop) return false; break;
        case View::midi:       if (! s.isMidi()) return false; break;
        case View::favourites: if (! s.favourite) return false; break;
    }
    if (folder.isNotEmpty() && ! isInside (s.path, folder)) return false;
    if (bpm.active && (s.bpm <= 0 || ! bpm.contains (s.bpm))) return false;
    if (length.active && (s.length <= 0 || ! length.contains (s.length))) return false;
    if (key != key::none)
    {
        // A bare note ("key:C") accepts the note itself and either mode on it.
        if (key >= 24 ? s.key < 0 || s.key % 12 != key % 12 : s.key != key) return false;
    }
    if (! types.isEmpty())
    {
        bool ok = false;
        for (auto& t : types) ok = ok || s.ext.startsWith (t) || s.badge().equalsIgnoreCase (t);
        if (! ok) return false;
    }
    for (auto& w : folderWords) if (! s.folder.containsIgnoreCase (w)) return false;
    // Words match the name first, but a pack's folder often holds the useful word ("Trap Kit/Snares/01.wav").
    for (auto& w : words) if (! s.name.containsIgnoreCase (w) && ! s.folder.containsIgnoreCase (w) && ! s.ext.equalsIgnoreCase (w)) return false;
    for (auto& w : excluded) if (s.name.containsIgnoreCase (w) || s.folder.containsIgnoreCase (w)) return false;
    return true;
}

int compare (const Sample& a, const Sample& b, SortBy by, bool forwards, int rankA, int rankB)
{
    auto order = [] (auto x, auto y) { return x < y ? -1 : y < x ? 1 : 0; };
    auto valued = [&] (double x, double y)
    {
        if ((x > 0) != (y > 0)) return x > 0 ? -2 : 2;      // blanks last; 2 marks "ignore direction"
        return order (x, y);
    };
    int r = 0;
    switch (by)
    {
        case SortBy::name:       break;
        case SortBy::type:       r = a.badge().compare (b.badge()); r = order (r, 0); break;
        case SortBy::bpm:        r = valued (a.bpm, b.bpm); break;
        case SortBy::key:        r = valued (a.key < 0 ? 0 : (a.key % 12) * 3 + a.key / 12 + 1, b.key < 0 ? 0 : (b.key % 12) * 3 + b.key / 12 + 1); break;
        case SortBy::length:     r = valued (a.length, b.length); break;
        case SortBy::soundClass: r = order ((int) a.soundClass, (int) b.soundClass); break;
        case SortBy::folder:     r = order (a.folder.compareIgnoreCase (b.folder), 0); break;
        case SortBy::size:       r = order (a.size, b.size); break;
        case SortBy::modified:   r = order (a.modified, b.modified); break;
        case SortBy::favourite:  r = order ((int) b.favourite, (int) a.favourite); break;
    }
    if (std::abs (r) == 2) return r / 2;
    if (r != 0) return forwards ? r : -r;
    if (by == SortBy::bpm || by == SortBy::key || by == SortBy::soundClass)
        if (const auto l = valued (a.length, b.length); l != 0) return l > 0 ? 1 : -1;
    const auto n = order (rankA, rankB);
    return by == SortBy::name && ! forwards ? -n : n;
}
}
