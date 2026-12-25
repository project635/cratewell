#include "LibraryModel.h"
#include "../Core/NameParser.h"
#include <algorithm>
#include <map>
#include <numeric>

namespace cw
{
void LibraryModel::reset (std::vector<Sample> all)
{
    samples = std::move (all);
    index.clear();
    for (size_t i = 0; i < samples.size(); ++i) index[samples[i].id] = i;
    ranksDirty = true;
}

void LibraryModel::merge (std::vector<Sample> incoming)
{
    for (auto& s : incoming)
    {
        const auto it = index.find (s.id);
        if (it == index.end())
        {
            index[s.id] = samples.size();
            samples.push_back (std::move (s));
            ranksDirty = true;
            continue;
        }
        auto& old = samples[it->second];
        s.favourite = old.favourite;
        if (old.bpmOrigin == Origin::user) { s.bpm = old.bpm; s.bpmOrigin = old.bpmOrigin; }
        if (old.keyOrigin == Origin::user) { s.key = old.key; s.keyOrigin = old.keyOrigin; }
        if (old.classByUser)               { s.soundClass = old.soundClass; s.classByUser = true; }
        ranksDirty = ranksDirty || old.path != s.path;
        old = std::move (s);
    }
}

void LibraryModel::remove (const std::vector<juce::int64>& ids)
{
    for (auto id : ids)
        if (const auto it = index.find (id); it != index.end())
        {
            const auto hole = it->second;
            index.erase (it);
            if (hole != samples.size() - 1) { samples[hole] = std::move (samples.back()); index[samples[hole].id] = hole; }
            samples.pop_back();
        }
    ranksDirty = true;
}

void LibraryModel::replace (const Sample& s) { if (const auto it = index.find (s.id); it != index.end()) samples[it->second] = s; }

void LibraryModel::reclassify (double seconds, std::vector<Sample>& changed)
{
    for (auto& s : samples)
        if (! s.classByUser)
            if (const auto c = classify (s, seconds); c != s.soundClass) { s.soundClass = c; changed.push_back (s); }
}

const Sample* LibraryModel::find (juce::int64 id) const { const auto it = index.find (id); return it != index.end() ? &samples[it->second] : nullptr; }

int LibraryModel::rowOf (juce::int64 id) const
{
    const auto it = index.find (id);
    if (it == index.end()) return -1;
    const auto v = std::find (visible.begin(), visible.end(), it->second);
    return v != visible.end() ? (int) (v - visible.begin()) : -1;
}

int LibraryModel::countOf (View v) const
{
    Query q; q.view = v;
    return (int) std::count_if (samples.begin(), samples.end(), [&] (auto& s) { return q.matches (s); });
}

// Natural name order ("Kick 2" before "Kick 10") is slow to compare, so each name's place is
// worked out once and every later sort just compares two numbers.
void LibraryModel::updateRanks()
{
    std::vector<size_t> order (samples.size());
    std::iota (order.begin(), order.end(), size_t (0));
    std::sort (order.begin(), order.end(), [this] (size_t a, size_t b)
    {
        const auto c = samples[a].name.compareNatural (samples[b].name);
        return c != 0 ? c < 0 : samples[a].id < samples[b].id;
    });
    nameRank.resize (samples.size());
    for (size_t i = 0; i < order.size(); ++i) nameRank[order[i]] = (int) i;
    ranksDirty = false;
}

void LibraryModel::refresh()
{
    if (ranksDirty || nameRank.size() != samples.size()) updateRanks();
    visible.clear();
    for (size_t i = 0; i < samples.size(); ++i) if (query.matches (samples[i])) visible.push_back (i);
    std::sort (visible.begin(), visible.end(), [this] (size_t a, size_t b)
               { return compare (samples[a], samples[b], sortBy, sortForwards, nameRank[a], nameRank[b]) < 0; });
}

std::unique_ptr<FolderNode> LibraryModel::buildFolders (const juce::StringArray& roots) const
{
    std::map<juce::String, int> direct;
    for (auto& s : samples) ++direct[s.folder];

    auto top = std::make_unique<FolderNode>();
    for (auto& root : roots)
    {
        auto node = std::make_unique<FolderNode>();
        node->path = root;
        node->name = juce::File (root).getFileName();
        if (node->name.isEmpty()) node->name = root;       // a whole drive, such as D:\ .
        for (auto& [folder, count] : direct)
        {
            if (! isInside (folder, root)) continue;
            node->count += count;
            auto* at = node.get();
            const auto parts = juce::StringArray::fromTokens (folder.substring (root.length()), "/\\", {});
            for (auto& part : parts)
            {
                if (part.isEmpty()) continue;
                auto child = std::find_if (at->children.begin(), at->children.end(), [&] (auto& c) { return c->name == part; });
                if (child == at->children.end())
                {
                    auto n = std::make_unique<FolderNode>();
                    n->name = part;
                    n->path = at->path + (at->path.endsWith (juce::File::getSeparatorString()) ? juce::String() : juce::String (juce::File::getSeparatorString())) + part;
                    at->children.push_back (std::move (n));
                    child = std::prev (at->children.end());
                }
                at = child->get();
                at->count += count;
            }
        }
        std::function<void (FolderNode&)> sort = [&] (FolderNode& n)
        {
            std::sort (n.children.begin(), n.children.end(), [] (auto& a, auto& b) { return a->name.compareNatural (b->name) < 0; });
            for (auto& c : n.children) sort (*c);
        };
        sort (*node);
        top->children.push_back (std::move (node));
    }
    return top;
}
}
