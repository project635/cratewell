#pragma once
#include "../Core/Sample.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace cw
{
struct DragOptions
{
    bool explorerStyle = false;     // hand over exactly what Explorer would, for fussy hosts
    bool mergeMidi = false;         // send multi-channel MIDI as one channel (Serato Studio reads only the first)
};

/** Where files made for dragging are kept. Permanent: a DAW may read a dropped file later. */
juce::File dragFolder();

/** The file to hand to the DAW: the original, except for MIDI that needs help.
    ".midi" gets a ".mid" copy because FL Studio refuses the longer extension. */
juce::File prepareForDrag (const Sample&, const DragOptions&);

/** Starts a system drag. "finished" is called on the message thread. */
bool startFileDrag (const juce::StringArray& paths, juce::Component& source, const DragOptions&, std::function<void()> finished);
}
