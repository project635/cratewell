#include "Query.h"
#include "Database.h"
#include <limits>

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

bool Query::sameFilters (const Query& o) const
{
    auto same = [] (const Range& a, const Range& b) { return a.active == b.active && a.low == b.low && a.high == b.high; };
    return view == o.view && folder == o.folder && words == o.words && excluded == o.excluded && types == o.types
        && folderWords == o.folderWords && key == o.key && same (bpm, o.bpm) && same (length, o.length);
}

Matcher::Matcher (const Query& query) : q (query)
{
    auto prepare = [] (const juce::StringArray& from, std::vector<Word>& to)
    {
        for (auto& w : from)
        {
            const auto lower = w.toLowerCase();
            bool ascii = true;
            for (auto* p = lower.toRawUTF8(); *p != 0; ++p) ascii = ascii && (*p & 0x80) == 0;
            to.push_back ({ lower, lower.toStdString(), ascii });
        }
    };
    prepare (q.words, words);
    prepare (q.excluded, excluded);
    if (words.size() > 32) words.resize (32);
}

bool Matcher::contains (const String& text, const Word& word)
{
    if (! word.ascii) return text.containsIgnoreCase (word.text);
    // Plain letters can be compared byte by byte, many times faster than full Unicode.
    const auto* w = word.lower.c_str();
    for (auto* p = text.toRawUTF8(); *p != 0; ++p)
    {
        int i = 0;
        for (; w[i] != 0; ++i)
        {
            auto c = p[i];
            if (c >= 'A' && c <= 'Z') c = (char) (c + 32);
            if (c != w[i]) break;
        }
        if (w[i] == 0) return true;
    }
    return false;
}

const Matcher::Folder& Matcher::folderOf (const Sample& s)
{
    const void* text = s.folder.getCharPointer().getAddress();
    if (text == lastText) return *last;
    const auto [it, isNew] = folders.try_emplace (text);
    if (isNew)
    {
        auto& f = it->second;
        f.allowed = q.folder.isEmpty() || isInside (s.folder, q.folder);
        for (auto& w : q.folderWords) f.allowed = f.allowed && s.folder.containsIgnoreCase (w);
        for (auto& w : excluded)      f.allowed = f.allowed && ! contains (s.folder, w);
        for (size_t i = 0; i < words.size(); ++i) if (contains (s.folder, words[i])) f.words |= 1u << i;
    }
    lastText = text; last = &it->second;
    return *last;
}

bool Matcher::operator() (const Sample& s)
{
    switch (q.view)
    {
        case View::all:        break;
        case View::oneShots:   if (s.soundClass != SoundClass::oneShot) return false; break;
        case View::loops:      if (s.soundClass != SoundClass::loop) return false; break;
        case View::midi:       if (! s.isMidi()) return false; break;
        case View::favourites: if (! s.favourite) return false; break;
    }
    if (q.bpm.active && (s.bpm <= 0 || ! q.bpm.contains (s.bpm))) return false;
    if (q.length.active && (s.length <= 0 || ! q.length.contains (s.length))) return false;
    // A bare note ("key:C") accepts the note itself and either mode on it.
    if (q.key != key::none && (q.key >= 24 ? s.key < 0 || s.key % 12 != q.key % 12 : s.key != q.key)) return false;
    if (! q.types.isEmpty())
    {
        bool ok = false;
        for (auto& t : q.types) ok = ok || s.ext.startsWith (t) || s.badge().equalsIgnoreCase (t);
        if (! ok) return false;
    }
    const auto& folder = folderOf (s);
    if (! folder.allowed) return false;
    // Words match the name first, but a pack's folder often holds the useful word ("Trap Kit/Snares/01.wav").
    for (size_t i = 0; i < words.size(); ++i)
        if (! (folder.words & (1u << i)) && ! contains (s.name, words[i]) && s.ext != words[i].text) return false;
    for (auto& w : excluded) if (contains (s.name, w)) return false;
    return true;
}

SortKey makeSortKey (const Sample& s, SortBy by, bool forwards, int nameRank, int folderRank)
{
    SortKey k;
    k.nameRank = nameRank;
    double v = 0; bool blank = false, lengthNext = false;
    switch (by)
    {
        case SortBy::name:       v = nameRank; break;
        case SortBy::type:       { const auto b = s.badge(); for (int i = 0; i < 4; ++i) v = v * 256 + (i < b.length() ? (double) (b[i] & 255) : 0); break; }
        case SortBy::bpm:        v = s.bpm; blank = s.bpm <= 0; lengthNext = true; break;
        case SortBy::key:        v = (s.key % 12) * 3 + s.key / 12; blank = s.key < 0; lengthNext = true; break;
        case SortBy::length:     v = s.length; blank = s.length <= 0; break;
        case SortBy::soundClass: v = (int) s.soundClass; lengthNext = true; break;
        case SortBy::folder:     v = folderRank; break;
        case SortBy::size:       v = (double) s.size; break;
        case SortBy::modified:   v = (double) s.modified; break;
        case SortBy::favourite:  v = s.favourite ? 0 : 1; break;
    }
    constexpr double last = std::numeric_limits<double>::max();
    k.first = blank ? last : forwards ? v : -v;
    if (lengthNext) k.second = s.length > 0 ? s.length : last;
    return k;
}
}
