#include "Sidebar.h"

namespace cw
{
using juce::Graphics; using juce::String;

static void paintEntry (Graphics& g, juce::Rectangle<int> r, const String& name, const String& count, bool on, bool over)
{
    const auto& t = theme();
    if (on || over) { g.setColour (on ? t.selected : t.raised); g.fillRoundedRectangle (r.toFloat(), 5); }
    r.reduce (9, 0);
    g.setColour (t.soft); g.setFont (uiFont (12.5f));
    if (count.isNotEmpty()) g.drawText (count, r.removeFromRight (52), juce::Justification::centredRight, false);
    g.setColour (on ? t.accent : t.text); g.setFont (uiFont (14.5f, on));
    g.drawText (name, r, juce::Justification::centredLeft, true);
}

class Sidebar::ViewButton final : public juce::Button
{
public:
    ViewButton (View v, const String& n) : juce::Button (n), which (v) { setWantsKeyboardFocus (false); }
    void paintButton (Graphics& g, bool over, bool) override { paintEntry (g, getLocalBounds(), getButtonText(), String (count), getToggleState(), over); }
    const View which; int count = 0;
};

class Sidebar::FolderItem final : public juce::TreeViewItem
{
public:
    FolderItem (Sidebar& s, const FolderNode& n, bool root) : owner (s), node (n), isRoot (root) {}
    bool mightContainSubItems() override            { return ! node.children.empty(); }
    String getUniqueName() const override           { return node.path.isEmpty() ? "all" : node.path; }
    int getItemHeight() const override              { return 26; }
    String getTooltip() override                    { return node.path; }
    void itemOpennessChanged (bool open) override
    {
        // Children are made only when needed: packs can hold thousands of folders.
        if (open && getNumSubItems() == 0) for (auto& c : node.children) addSubItem (new FolderItem (owner, *c, node.path.isEmpty()));
    }
    void paintItem (Graphics& g, int w, int h) override { paintEntry (g, { 0, 1, w - 2, h - 2 }, node.name, String (node.count), owner.folder == node.path, false); }
    void paintOpenCloseButton (Graphics& g, const juce::Rectangle<float>& r, juce::Colour, bool) override
    {
        juce::Path p;
        const auto c = r.getCentre();
        if (isOpen()) p.addTriangle (c.x - 4.5f, c.y - 2.5f, c.x + 4.5f, c.y - 2.5f, c.x, c.y + 3.5f);
        else          p.addTriangle (c.x - 2.5f, c.y - 4.5f, c.x + 3.5f, c.y, c.x - 2.5f, c.y + 4.5f);
        g.setColour (theme().soft); g.fillPath (p);
    }
    void itemClicked (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) return owner.choose (owner.folder == node.path ? String() : node.path);
        juce::PopupMenu m;
        m.addItem ("Show in Explorer", [p = node.path] { juce::File (p).revealToUser(); });
        if (isRoot) m.addItem ("Remove from library...", [&o = owner, p = node.path] { if (o.onRemoveRoot) o.onRemoveRoot (p); });
        m.showMenuAsync ({});
    }
private:
    Sidebar& owner; const FolderNode& node; const bool isRoot;
};

Sidebar::Sidebar()
{
    for (auto [v, n] : std::initializer_list<std::pair<View, const char*>> { { View::all, "All files" }, { View::oneShots, "One-shots" }, { View::loops, "Loops" }, { View::midi, "MIDI" }, { View::favourites, "Favorites" } })
    {
        auto* b = views.add (new ViewButton (v, n));
        b->setToggleState (v == view, juce::dontSendNotification);
        b->onClick = [this, b]
        {
            view = b->which;
            for (auto* o : views) o->setToggleState (o == b, juce::dontSendNotification);
            if (onChange) onChange();
        };
        addAndMakeVisible (b);
    }
    tree.setRootItemVisible (false); tree.setIndentSize (14); tree.setDefaultOpenness (false);
    tree.setMultiSelectEnabled (false); tree.setWantsKeyboardFocus (false);
    addAndMakeVisible (tree); addAndMakeVisible (add);
    add.onClick = [this] { if (onAddFolder) onAddFolder(); };
}
Sidebar::~Sidebar() { tree.setRootItem (nullptr); }

void Sidebar::choose (const String& path) { folder = path; tree.repaint(); if (onChange) onChange(); }
void Sidebar::selectAllFolders()          { folder.clear(); tree.repaint(); }

void Sidebar::update (const LibraryModel& model, const juce::StringArray& roots)
{
    for (auto* b : views) { b->count = model.countOf (b->which); b->repaint(); }

    auto next = model.buildFolders (roots);
    String signature;
    std::function<void (const FolderNode&)> describe = [&] (const FolderNode& n) { signature << n.path << n.count << '|'; for (auto& c : n.children) describe (*c); };
    describe (*next);
    if (signature == shape) return;     // leave the tree alone unless something changed
    shape = signature;

    auto open = tree.getOpennessState (true);
    const int before = rootItem != nullptr ? rootItem->getNumSubItems() : 0;
    tree.setRootItem (nullptr);
    rootItem.reset();
    folders = std::move (next);
    rootItem = std::make_unique<FolderItem> (*this, *folders, false);
    tree.setRootItem (rootItem.get());
    rootItem->setOpen (true);
    if (before > 0 && open != nullptr) tree.restoreOpennessState (*open, true);
    if (before < rootItem->getNumSubItems()) for (int i = 0; i < rootItem->getNumSubItems(); ++i) rootItem->getSubItem (i)->setOpen (true);
}

void Sidebar::resized()
{
    auto r = getLocalBounds().reduced (10, 10);
    for (auto* v : views) v->setBounds (r.removeFromTop (30).withTrimmedBottom (2));
    r.removeFromTop (12);
    add.setBounds (r.removeFromTop (26).removeFromRight (26));
    r.removeFromTop (6);
    tree.setBounds (r);
}
void Sidebar::paint (Graphics& g)
{
    const auto& t = theme();
    g.fillAll (t.panel);
    g.setColour (t.line); g.fillRect (getWidth() - 1, 0, 1, getHeight());
    g.setColour (t.text); g.setFont (uiFont (13, true));
    g.drawText ("Folders", add.getBounds().withX (19).withWidth (150), juce::Justification::centredLeft);
}
}
