#include "MainComponent.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace cw
{
using juce::Graphics; using juce::String; using juce::Justification;

MainComponent::MainComponent (Database& d, juce::PropertiesFile& p) : db (d), settings (p)
{
    setWantsKeyboardFocus (true);
    for (auto* c : std::initializer_list<juce::Component*> { &sidebar, &table, &playerPanel, &search, &bpmBox, &typeBox, &keyBox, &lengthBox,
                                                              &clearButton, &addButton, &rescanButton, &settingsButton, &firstFolder }) addAndMakeVisible (c);
    for (auto* e : { &search, &bpmBox })
    {
        e->setFont (uiFont (e == &search ? 16.0f : 14.0f)); e->setIndents (e == &search ? 34 : 8, 0); e->setJustification (Justification::centredLeft);
        e->setSelectAllWhenFocused (true);
        e->onTextChange = [this] { updateQuery(); };
        e->onEscapeKey = [this, e] { if (e->isEmpty()) table.focusList(); else e->clear(), updateQuery(); };
        e->onReturnKey = [this] { if (model.size() > 0) { table.selectRow (0); table.focusList(); } };
    }
    search.setTooltip ("Words match names and folders.\nAlso: bpm:90-100  len:<1.5  key:Am  type:mid  -exclude  \"exact words\"");
    bpmBox.setTooltip ("A tempo or range, such as 92, 90-100 or >120");
    bpmBox.setInputRestrictions (12, "0123456789.-<>= ");

    typeBox.addItem ("Any type", 1);
    int id = 2; for (auto* t : { "WAV", "MP3", "AIFF", "FLAC", "OGG", "MIDI" }) typeBox.addItem (t, id++);
    keyBox.addItem ("Any key", 1);
    for (int k = 0; k < 24; ++k) { const auto key = k / 2 + (k % 2) * 12; keyBox.addItem (key::name (key) + "  (" + key::camelot (key) + ")", key + 2); }
    lengthBox.addItem ("Any length", 1);
    id = 2; for (auto* t : { "Under 1 s", "1 to 2 s", "2 to 5 s", "5 to 15 s", "15 to 60 s", "Over 1 min" }) lengthBox.addItem (t, id++);
    for (auto* c : { &typeBox, &keyBox, &lengthBox }) { c->setSelectedId (1, juce::dontSendNotification); c->setWantsKeyboardFocus (false); c->onChange = [this] { updateQuery(); }; }

    for (auto* b : { &clearButton, &addButton, &firstFolder }) b->setWantsKeyboardFocus (false);
    addButton.getProperties().set ("primary", true); firstFolder.getProperties().set ("primary", true);
    clearButton.onClick = [this] { clearFilters(); };
    addButton.onClick = firstFolder.onClick = [this] { chooseFolder(); };
    rescanButton.onClick = [this] { rescan(); };
    settingsButton.onClick = [this] { showSettings(); };

    sidebar.onChange = [this]
    {
        // Each view opens in the order that suits it: one-shots by name, loops by tempo.
        static View shown = View::all;
        if (sidebar.getView() != shown) { shown = sidebar.getView(); table.setSort (shown == View::loops ? SampleTable::bpm : SampleTable::name, true); }
        updateQuery();
    };
    sidebar.onAddFolder = [this] { chooseFolder(); };
    sidebar.onRemoveRoot = [this] (String r) { removeRoot (r); };

    table.onSelect = [this] (const Sample& s) { playerPanel.show (s, playerPanel.autoPlay.getToggleState()); };
    table.onPlay = [this] (const Sample& s) { if (playerPanel.currentId() == s.id) playerPanel.togglePlay(); else playerPanel.show (s, true); };
    table.onDrag = [this] (auto ids) { dragOut (std::move (ids)); };
    table.onFavourite = [this] (juce::int64 i) { edit ({ i }, [] (Sample& s) { s.favourite = ! s.favourite; }); };
    table.onMenu = [this] (juce::Point<int> at) { showSampleMenu (at); };
    playerPanel.onPlayState = [this] (juce::int64 i) { table.setPlaying (i); };
    playerPanel.onDrag = [this] { dragOut ({ playerPanel.currentId() }); };
    playerPanel.onScaleBpm = [this] (double f) { edit ({ playerPanel.currentId() }, [f] (Sample& s) { if (s.bpm > 0) { s.bpm *= f; s.bpmOrigin = Origin::user; } }); };

    // Scanner callbacks arrive on its own thread. The weak reference covers closing mid-scan.
    juce::WeakReference<MainComponent> weak (this);
    scanner.onChanged = [weak] (std::vector<Sample> v) { juce::MessageManager::callAsync ([weak, v = std::move (v)]() mutable
    {
        if (weak == nullptr) return;
        const auto current = weak->playerPanel.currentId();
        const bool affects = std::any_of (v.begin(), v.end(), [&] (auto& s) { return s.id == current; });
        weak->model.merge (std::move (v)); weak->dirty = true;
        if (affects) if (auto* s = weak->model.find (current)) weak->playerPanel.updateDetails (*s);
    }); };
    scanner.onRemoved = [weak] (std::vector<juce::int64> v) { juce::MessageManager::callAsync ([weak, v = std::move (v)]
    {
        if (weak == nullptr) return;
        weak->model.remove (v); weak->dirty = true;
        if (std::find (v.begin(), v.end(), weak->playerPanel.currentId()) != v.end()) weak->playerPanel.clear();
    }); };
    scanner.onProgress = [weak] (Scanner::Progress pr) { juce::MessageManager::callAsync ([weak, pr]
    {
        if (weak == nullptr) return;
        weak->progress = pr;
        if (! pr.running) weak->notice = pr.note;
        weak->repaint (weak->statusArea);
    }); };

    playerPanel.autoPlay.setToggleState (settings.getBoolValue ("autoPlay", true), juce::dontSendNotification);
    playerPanel.volume.setValue (settings.getDoubleValue ("volume", 0.8));
    table.setLayout (settings.getValue ("columns"));
    if (const auto sf = settings.getValue ("soundFont"); sf.isNotEmpty() && ! player.setSoundFont (juce::File (sf)))
        notice = "The SoundFont could not be opened, so MIDI uses the built-in sounds.";
    const auto device = settings.getXmlValue ("audioDevice");
    if (const auto error = player.openDevice (device.get()); error.isNotEmpty()) notice = "No sound output: " + error;

    model.reset (db.loadAll());
    ready = true;
    updateQuery();
    refreshAll();
    startTimer (200);
    if (! db.getRoots().isEmpty()) rescan();
}

MainComponent::~MainComponent()
{
    scanner.stop();
    settings.setValue ("autoPlay", playerPanel.autoPlay.getToggleState());
    settings.setValue ("volume", playerPanel.volume.getValue());
    settings.setValue ("columns", table.getLayout());
    if (const auto xml = player.getDevices().createStateXml()) settings.setValue ("audioDevice", xml.get());
}

void MainComponent::themeChanged() { sendLookAndFeelChange(); search.applyColourToAllText (theme().text); bpmBox.applyColourToAllText (theme().text); for (auto* e : { &search, &bpmBox }) e->setTextToShowWhenEmpty (e == &search ? "Search names and folders" : "Any BPM", theme().soft); repaint(); }

//==============================================================================
void MainComponent::updateQuery()
{
    if (! ready) return;
    Query q;
    q.view = sidebar.getView(); q.folder = sidebar.getFolder();
    if (typeBox.getSelectedId() > 1) q.types.add (typeBox.getText().toLowerCase());
    if (keyBox.getSelectedId() > 1) q.key = keyBox.getSelectedId() - 2;
    static const char* const lengths[] { "0-0.9999", "1-2", "2-5", "5-15", "15-60", ">60" };
    if (lengthBox.getSelectedId() > 1) q.length = parseRange (lengths[lengthBox.getSelectedId() - 2]);
    if (bpmBox.getText().trim().isNotEmpty()) q.addText ("bpm:" + bpmBox.getText().removeCharacters (" "));
    q.addText (search.getText());
    model.setQuery (std::move (q));
    table.refresh();
    clearButton.setEnabled (! search.isEmpty() || ! bpmBox.isEmpty() || typeBox.getSelectedId() > 1 || keyBox.getSelectedId() > 1
                            || lengthBox.getSelectedId() > 1 || sidebar.getFolder().isNotEmpty());
    repaint();
}

void MainComponent::clearFilters()
{
    ready = false;
    search.clear(); bpmBox.clear(); sidebar.selectAllFolders();
    for (auto* c : { &typeBox, &keyBox, &lengthBox }) c->setSelectedId (1, juce::dontSendNotification);
    ready = true;
    updateQuery();
}

void MainComponent::refreshAll()
{
    const auto start = juce::Time::getMillisecondCounter();
    const auto roots = db.getRoots();
    sidebar.update (model, roots);
    table.refresh();
    const bool empty = roots.isEmpty();
    firstFolder.setVisible (empty); table.setVisible (! empty);
    dirty = false;
    lastRefresh = juce::Time::getMillisecondCounter();
    refreshCost = lastRefresh - start;
    repaint();
}

void MainComponent::timerCallback()
{
    // While scanning, redraw often enough to feel live without letting it dominate a huge library.
    if (dirty && juce::Time::getMillisecondCounter() - lastRefresh > juce::jmax (400u, refreshCost * 6)) refreshAll();
}

void MainComponent::rescan() { notice.clear(); progress = { 0, 0, true, "Looking for files..." }; scanner.start (oneShotSeconds()); repaint (statusArea); }

void MainComponent::addFolder (const juce::File& f)
{
    if (! f.isDirectory()) return;
    const auto path = f.getFullPathName();
    for (auto& r : db.getRoots())
        if (isInside (path, r)) { notice = "\"" + f.getFileName() + "\" is already in your library."; repaint (statusArea); return; }
    scanner.stop();
    // A parent folder replaces any of its subfolders that were added before; their files stay known.
    for (auto& r : db.getRoots()) if (isInside (r, path)) db.forgetRoot (r);
    db.addRoot (path);
    refreshAll(); rescan();
}

void MainComponent::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a folder of samples", juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& c) { if (c.getResult() != juce::File()) addFolder (c.getResult()); });
}

void MainComponent::removeRoot (const String& root)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Remove \"" + juce::File (root).getFileName() + "\" from your library?")
        .withMessage ("The files stay on your disk. Favorites and edits you made to them in Cratewell will be lost.")
        .withButton ("Remove").withButton ("Cancel").withAssociatedComponent (this),
        [this, root] (int r)
        {
            if (r != 1) return;
            scanner.stop(); playerPanel.clear(); db.removeRoot (root);
            model.reset (db.loadAll()); sidebar.selectAllFolders(); updateQuery(); refreshAll(); rescan();
        });
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    bool any = false;
    for (auto& f : files) if (juce::File (f).isDirectory()) { addFolder (juce::File (f)); any = true; }
    if (! any) notice = "Drop a folder here to add it. Single files are not added on their own.";
    repaint();
}

//==============================================================================
void MainComponent::edit (const std::vector<juce::int64>& ids, const std::function<void (Sample&)>& change)
{
    std::vector<Sample> changed;
    for (auto i : ids) if (auto* s = model.find (i)) { auto c = *s; change (c); changed.push_back (std::move (c)); }
    if (changed.empty()) return;
    db.save (changed);
    for (auto& s : changed) { model.replace (s); if (s.id == playerPanel.currentId()) playerPanel.updateDetails (s); }
    refreshAll();
}

void MainComponent::dragOut (std::vector<juce::int64> ids)
{
    if (draggingOut) return;
    const DragOptions options { settings.getBoolValue ("explorerDrag"), settings.getBoolValue ("mergeMidi") };
    juce::StringArray paths; int missing = 0;
    for (auto i : ids)
        if (auto* s = model.find (i))
        {
            const auto f = prepareForDrag (*s, options);
            if (f.existsAsFile()) paths.add (f.getFullPathName()); else ++missing;
        }
    if (missing > 0) { notice = String (missing) + (missing == 1 ? " file is" : " files are") + " no longer on disk. Rescan to update the list."; repaint (statusArea); }
    if (paths.isEmpty()) return;

    playerPanel.stopPlaying();      // so the preview does not play over the DAW
    draggingOut = true;
    juce::WeakReference<MainComponent> weak (this);
    if (! startFileDrag (paths, *this, options, [weak] { if (weak != nullptr) weak->draggingOut = false; })) draggingOut = false;
}

void MainComponent::askForBpm (std::vector<juce::int64> ids)
{
    auto* w = new juce::AlertWindow ("Set BPM", ids.size() > 1 ? "Applies to " + String (ids.size()) + " files." : String(), juce::MessageBoxIconType::NoIcon, this);
    auto* first = model.find (ids[0]);
    w->addTextEditor ("bpm", first != nullptr && first->bpm > 0 ? formatBpm (first->bpm) : String());
    w->getTextEditor ("bpm")->setInputRestrictions (6, "0123456789.");
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::WeakReference<MainComponent> weak (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([weak, w, ids] (int r)
    {
        const auto v = w->getTextEditorContents ("bpm").getDoubleValue();
        if (r == 1 && weak != nullptr && v >= 20 && v <= 400) weak->edit (ids, [v] (Sample& s) { s.bpm = v; s.bpmOrigin = Origin::user; });
    }), true);
}

void MainComponent::showSampleMenu (juce::Point<int> at)
{
    const auto ids = table.getSelectedIds();
    if (ids.empty()) return;
    const auto* first = model.find (ids[0]);
    if (first == nullptr) return;
    const bool one = ids.size() == 1, fav = first->favourite;

    juce::PopupMenu m, keys, kinds;
    if (! one) m.addSectionHeader (String (ids.size()) + " files");
    m.addItem (fav ? "Remove from favorites" : "Add to favorites", [=, this] { edit (ids, [fav] (Sample& s) { s.favourite = ! fav; }); });
    m.addSeparator();
    m.addItem ("Set BPM...", [=, this] { askForBpm (ids); });
    m.addItem (String::fromUTF8 ("BPM \xc3\x97""2"), first->bpm > 0, false, [=, this] { edit (ids, [] (Sample& s) { if (s.bpm > 0) { s.bpm *= 2; s.bpmOrigin = Origin::user; } }); });
    m.addItem (String::fromUTF8 ("BPM \xc3\xb7""2"), first->bpm > 0, false, [=, this] { edit (ids, [] (Sample& s) { if (s.bpm > 0) { s.bpm /= 2; s.bpmOrigin = Origin::user; } }); });
    keys.addItem ("No key", [=, this] { edit (ids, [] (Sample& s) { s.key = key::none; s.keyOrigin = Origin::user; }); });
    for (int mode = 0; mode < 3; ++mode)
    {
        keys.addColumnBreak();
        for (int k = 0; k < 12; ++k) { const int v = mode * 12 + k; keys.addItem (key::name (v), true, first->key == v, [=, this] { edit (ids, [v] (Sample& s) { s.key = v; s.keyOrigin = Origin::user; }); }); }
    }
    m.addSubMenu ("Set key", keys);
    if (! first->isMidi())
    {
        for (auto c : { SoundClass::oneShot, SoundClass::loop, SoundClass::other })
            kinds.addItem (className (c), true, first->soundClass == c, [=, this] { edit (ids, [c] (Sample& s) { if (! s.isMidi()) { s.soundClass = c; s.classByUser = true; } }); });
        m.addSubMenu ("Set kind", kinds);
    }
    m.addItem ("Undo my edits and detect again", [=, this]
    {
        edit (ids, [] (Sample& s) { s.analysed = false; s.classByUser = false; s.bpmOrigin = s.keyOrigin = Origin::none; });
        rescan();
    });
    m.addSeparator();
    m.addItem ("Show in Explorer", one, false, [p = first->path] { juce::File (p).revealToUser(); });
    m.addItem ("Copy file path", [=, this] { juce::StringArray all; for (auto i : ids) if (auto* s = model.find (i)) all.add (s->path); juce::SystemClipboard::copyTextToClipboard (all.joinIntoString ("\n")); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ at.x, at.y, 1, 1 }));
}

//==============================================================================
void MainComponent::showSettings()
{
    juce::PopupMenu m, cut, midi, drag;
    const auto now = oneShotSeconds();
    for (double s : { 0.5, 1.0, 1.5, 2.0, 3.0, 5.0 })
        cut.addItem ("Under " + String (s, 1).replace (".0", "") + " s", true, std::abs (now - s) < 0.01, [this, s]
        {
            settings.setValue ("oneShotSeconds", s); scanner.setOneShotSeconds (s);
            std::vector<Sample> changed; model.reclassify (s, changed); db.save (changed);
            refreshAll();
        });
    m.addSubMenu ("Short files count as one-shots", cut);

    const auto font = settings.getValue ("soundFont");
    midi.addItem ("Built-in piano and drums", true, font.isEmpty(), [this] { player.clear(); player.setSoundFont ({}); settings.setValue ("soundFont", ""); playerPanel.reload(); });
    midi.addItem (font.isEmpty() ? "SoundFont (.sf2)..." : "SoundFont: " + juce::File (font).getFileName() + "...", true, font.isNotEmpty(), [this] { chooseSoundFont(); });
    m.addSubMenu ("MIDI preview sound", midi);

    const bool merge = settings.getBoolValue ("mergeMidi"), shell = settings.getBoolValue ("explorerDrag");
    drag.addItem ("Merge multi-channel MIDI into one channel (drums left out)", true, merge, [this, merge] { settings.setValue ("mergeMidi", ! merge); });
    drag.addSeparator();
    drag.addItem ("Standard drag", true, ! shell, [this] { settings.setValue ("explorerDrag", false); });
    drag.addItem ("Explorer-style drag (if a DAW refuses drops)", true, shell, [this] { settings.setValue ("explorerDrag", true); });
    m.addSubMenu ("Dragging into a DAW", drag);
    m.addItem ("Audio output...", [this] { showAudioSettings(); });
    m.addSeparator();
    m.addItem ("About Cratewell", [this]
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Cratewell " + juce::JUCEApplication::getInstance()->getApplicationVersion())
            .withMessage ("Sample and MIDI library by LowKei Audio.\n\nBuilt with JUCE, SQLite and TinySoundFont (Bernhard Schelling, MIT license).").withButton ("OK").withAssociatedComponent (this), nullptr);
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (settingsButton));
}

void MainComponent::chooseSoundFont()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a SoundFont", juce::File (settings.getValue ("soundFont")), "*.sf2");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c)
    {
        const auto f = c.getResult();
        if (f == juce::File()) return;
        if (player.setSoundFont (f)) { settings.setValue ("soundFont", f.getFullPathName()); notice.clear(); playerPanel.reload(); }
        else notice = "\"" + f.getFileName() + "\" is not a SoundFont that Cratewell can read.";
        repaint (statusArea);
    });
}

void MainComponent::showAudioSettings()
{
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (player.getDevices(), 0, 0, 1, 2, false, false, true, false);
    selector->setSize (460, 300);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (selector.release()); o.dialogTitle = "Audio output"; o.componentToCentreAround = this;
    o.dialogBackgroundColour = theme().panel; o.useNativeTitleBar = true; o.resizable = false;
    o.launchAsync();
}

//==============================================================================
bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress ('f', juce::ModifierKeys::commandModifier, 0)) { search.grabKeyboardFocus(); return true; }
    if (k == juce::KeyPress::spaceKey) { playerPanel.togglePlay(); return true; }
    const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
    if (! k.getModifiers().isCommandDown() && c == 'l') { playerPanel.toggleLoop(); return true; }
    if (! k.getModifiers().isCommandDown() && c == 'f') { edit (table.getSelectedIds(), [] (Sample& s) { s.favourite = ! s.favourite; }); return true; }
    return false;
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    playerPanel.setBounds (r.removeFromBottom (138));
    auto top = r.removeFromTop (58).reduced (14, 10);
    titleArea = top.removeFromLeft (206);
    settingsButton.setBounds (top.removeFromRight (38)); top.removeFromRight (8);
    rescanButton.setBounds (top.removeFromRight (38)); top.removeFromRight (8);
    addButton.setBounds (top.removeFromRight (112)); top.removeFromRight (12);
    search.setBounds (top); searchIcon = top.withWidth (34);

    sidebar.setBounds (r.removeFromLeft (220));
    auto filters = r.removeFromTop (44).reduced (12, 7);
    typeBox.setBounds (filters.removeFromLeft (104)); filters.removeFromLeft (8);
    bpmBox.setBounds (filters.removeFromLeft (96)); filters.removeFromLeft (8);
    keyBox.setBounds (filters.removeFromLeft (128)); filters.removeFromLeft (8);
    lengthBox.setBounds (filters.removeFromLeft (118)); filters.removeFromLeft (8);
    clearButton.setBounds (filters.removeFromLeft (104)); filters.removeFromLeft (12);
    statusArea = filters;
    listArea = r;
    table.setBounds (r);
    firstFolder.setBounds (r.withSizeKeepingCentre (250, 44).translated (0, 44));
}

void MainComponent::paint (Graphics& g)
{
    const auto& t = theme();
    g.fillAll (t.back);
    g.setColour (t.panel); g.fillRect (0, 0, getWidth(), 58);
    g.setColour (t.line); g.fillRect (0, 57, getWidth(), 1);

    // Wordmark: a crate slat above the water line.
    auto title = titleArea;
    const auto mark = title.removeFromLeft (30).toFloat().withSizeKeepingCentre (26, 26);
    g.setColour (t.accent); g.fillRoundedRectangle (mark, 6);
    g.setColour (t.onAccent);
    for (int i = 0; i < 4; ++i) { const float h[] { 7, 15, 11, 5 }; g.fillRoundedRectangle (mark.getX() + 5 + (float) i * 4.5f, mark.getCentreY() - h[i] / 2, 2.6f, h[i], 1.3f); }
    title.removeFromLeft (8);
    g.setColour (t.text); g.setFont (uiFont (21, true)); g.drawText ("Cratewell", title, Justification::centredLeft);

    String status;
    if (progress.running) status = progress.total > 0 ? progress.note + " " + String (progress.done) + " of " + String (progress.total) : progress.note;
    else if (notice.isNotEmpty()) status = notice;
    else if (model.total() > 0) status = model.size() == model.total() ? String (model.total()) + " files" : String (model.size()) + " of " + String (model.total()) + " files";
    auto area = statusArea;
    if (progress.running && progress.total > 0)
    {
        const auto bar = area.removeFromRight (90).toFloat().withSizeKeepingCentre (90, 5);
        area.removeFromRight (10);
        g.setColour (t.line); g.fillRoundedRectangle (bar, 2.5f);
        g.setColour (t.accent); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) progress.done / (float) progress.total), 2.5f);
    }
    g.setColour (notice.isNotEmpty() && ! progress.running ? t.accent : t.text); g.setFont (uiFont (13.5f));
    g.drawFittedText (status, area, Justification::centredRight, 2, 0.9f);

    if (firstFolder.isVisible())
    {
        auto box = listArea.withSizeKeepingCentre (520, 70).translated (0, -36);
        g.setColour (t.text); g.setFont (uiFont (22, true)); g.drawText ("Your crate is empty", box.removeFromTop (34), Justification::centred);
        g.setColour (t.soft); g.setFont (uiFont (15));
        g.drawText ("Choose the folder that holds your samples and MIDI, or drop it here.", box, Justification::centredTop);
    }
}

void MainComponent::paintOverChildren (Graphics& g)
{
    const auto& t = theme();
    g.setColour (t.soft); g.fillPath (icon ("search"), juce::AffineTransform::scale (15).translated ((float) searchIcon.getX() + 11, (float) searchIcon.getCentreY() - 7.5f));
    if (table.isVisible() && model.size() == 0 && (model.total() > 0 || ! progress.running))
    {
        g.setFont (uiFont (15)); g.setColour (t.soft);
        g.drawText (model.total() == 0 ? "No audio or MIDI files were found in your folders" : "Nothing matches these filters", listArea, Justification::centred);
    }
    if (dropHover)
    {
        g.setColour (t.back.withAlpha (0.85f)); g.fillAll();
        g.setColour (t.accent); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (12), 10, 2.5f);
        g.setFont (uiFont (22, true)); g.drawText ("Drop a folder to add it to your library", getLocalBounds(), Justification::centred);
    }
}
}
