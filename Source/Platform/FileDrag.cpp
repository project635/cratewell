#if defined (_WIN32)
 #define NOMINMAX 1
 #include "DragOut.h"
 #include <ole2.h>
#endif
#include "FileDrag.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace cw
{
juce::File dragFolder()
{
   #if JUCE_WINDOWS
    const auto base = juce::File::getSpecialLocation (juce::File::windowsLocalAppData);
   #else
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #endif
    return base.getChildFile ("LowKei Audio").getChildFile ("Cratewell").getChildFile ("MIDI for DAWs");
}

namespace
{
    /** Puts every melodic channel on channel 1. Channel 10 is left out when anything else is
        present, since drum hits would otherwise turn into stray low notes. */
    bool writeMerged (const juce::File& in, const juce::File& out)
    {
        juce::FileInputStream stream (in);
        juce::MidiFile midi, merged;
        if (! stream.openedOk() || ! midi.readFrom (stream) || midi.getTimeFormat() <= 0) return false;

        bool melodic = false;
        for (int t = 0; t < midi.getNumTracks(); ++t)
            for (auto* e : *midi.getTrack (t)) melodic = melodic || (e->message.isNoteOn() && e->message.getChannel() != 10);

        juce::MidiMessageSequence all;
        for (int t = 0; t < midi.getNumTracks(); ++t)
            for (auto* e : *midi.getTrack (t))
            {
                auto m = e->message;
                if (m.isEndOfTrackMetaEvent() || m.isTrackMetaEvent() || (m.getChannel() == 10 && melodic) || m.isProgramChange()) continue;
                if (m.getChannel() > 0) m.setChannel (1);
                all.addEvent (m);
            }
        all.updateMatchedPairs();
        merged.setTicksPerQuarterNote (midi.getTimeFormat());
        merged.addTrack (all);
        juce::TemporaryFile temp (out);
        {
            juce::FileOutputStream o (temp.getFile());
            if (! o.openedOk() || ! merged.writeTo (o, 0)) return false;
        }
        return temp.overwriteTargetFileWithTemporary();
    }
}

juce::File prepareForDrag (const Sample& s, const DragOptions& options)
{
    const juce::File original (s.path());
    const bool merge = options.mergeMidi && s.midiChannels > 1;
    if (! s.isMidi() || (s.ext == "mid" && ! merge)) return original;

    // One folder per source file and version, so equal names from different packs never collide.
    const auto id = juce::String::toHexString ((s.path() + juce::String (s.modified) + (merge ? "1" : "")).hashCode64());
    const auto copy = dragFolder().getChildFile (id).getChildFile (s.name + ".mid");
    if (copy.existsAsFile()) return copy;
    copy.getParentDirectory().createDirectory();
    const bool ok = merge ? writeMerged (original, copy) : original.copyFileTo (copy);
    return ok ? copy : original;
}

bool startFileDrag (const juce::StringArray& paths, juce::Component& source, const DragOptions& options, std::function<void (DragOutcome)> finished)
{
   #if JUCE_WINDOWS
    std::vector<std::wstring> wide;
    for (auto& p : paths) wide.emplace_back (p.toWideCharPointer());
    // The shell object covers one folder at a time, so mixed selections use the plain file list.
    bool oneFolder = true;
    for (auto& p : paths) oneFolder = oneFolder && juce::File (p).getParentDirectory() == juce::File (paths[0]).getParentDirectory();
    const auto method = options.explorerStyle && oneFolder ? dragout::Method::explorer : dragout::Method::fileList;
    const auto window = static_cast<HWND> (source.getWindowHandle());

    // This must stay on the message thread. Windows tracks the mouse button per thread: on a new
    // thread the button reads as up, so the drag ends as a drop before it has left our window.
    // OLE's own loop keeps dispatching messages, so the window still paints. JUCE has already
    // called OleInitialize here.
    return juce::MessageManager::callAsync ([wide = std::move (wide), method, window, finished = std::move (finished)]
    {
        const auto r = dragout::dragFiles (window, wide, method);
        POINT at {}; GetCursorPos (&at);
        const bool overUs = GetAncestor (WindowFromPoint (at), GA_ROOT) == GetAncestor (window, GA_ROOT);
        finished (FAILED (r.code) ? DragOutcome::failed
                                  : r.dropped && r.effect == DROPEFFECT_NONE && ! overUs ? DragOutcome::refused : DragOutcome::done);
    });
   #else
    juce::ignoreUnused (options);
    return juce::DragAndDropContainer::performExternalDragDropOfFiles (paths, false, &source, [finished = std::move (finished)] { finished (DragOutcome::done); });
   #endif
}
}
