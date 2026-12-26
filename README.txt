Cratewell

Your sample and MIDI library, searchable in an instant. Cratewell scans your sample folders, works
out the BPM, key and length of every file, and lets you drag what you find straight into your DAW.

[Cratewell showing a sample library]

Get started

1.  Open Cratewell and click Choose your samples folder. Every folder inside it is included.
2.  Start browsing right away. Files appear at once, and details fill in as they are analyzed.
3.  Click a file to hear it, then drag it into your DAW.

Cratewell never changes, moves or renames your samples.

Find a sound

  To find                               Do this
  ------------------------------------- --------------------------------------------------------------------------------
  One-shots, loops, MIDI or favorites   Choose a view at the top left
  Everything in one pack                Click its folder in the tree. Then click One-shots, Loops or MIDI to narrow it
  A word in a name or folder            Type it in the search box
  A tempo                               Type 92, 90-100 or >120 in the BPM box
  A key or length                       Use the menus above the list

Click any column heading to sort, and click again to reverse. Files with the same BPM are ordered by
length. Right-click a heading to show or hide columns.

Search shortcuts

Combine these with ordinary words, for example snare len:<1 -rim.

  Type               To find
  ------------------ --------------------------------
  bpm:90-100         A tempo range
  len:<1.5           Files shorter than 1.5 seconds
  key:Am or key:8A   A key, by name or Camelot code
  type:mid           One file type
  folder:drums       Files in a matching folder
  "rim shot"         An exact phrase
  -vinyl             Files without that word

Drag into your DAW

Drag one row, or select several with Shift or Ctrl and drag them together. You can also drag from
the file name at the bottom left.

-   FL Studio does not accept the .midi extension, so Cratewell hands it a .mid copy.
-   Serato Studio takes files from other programs in its Library: drop them on the file list or on a
    crate. It reads only the first channel of a MIDI file. For files with several channels, turn on
    Settings > Dragging into a DAW > Merge multi-channel MIDI.
-   If a drop is refused, make sure neither program is running as administrator. Then try
    Explorer-style drag in the same menu.

BPM, key and kind

Cratewell trusts the file name first (Loop 92bpm Cm), then information stored in the file, then its
own detection. Rest the pointer on a BPM or key to see where it came from.

Detection is a strong guess, not a guarantee. The most common slip is a tempo heard at half or
double speed. Click ÷2 or ×2 to correct it, or right-click a file to set its BPM, key or kind. Your
corrections are always kept, even if the file moves to another folder in your library.

A file counts as a one-shot when its name or folder says so, or when it is under 2 seconds with no
tempo in its name. You can change that length in Settings.

Keyboard

  Key        Action
  ---------- ---------------------------------
  Up, Down   Previous or next file
  Space      Play or stop
  L          Loop on or off
  F          Add to or remove from favorites
  Ctrl+F     Search
  Esc        Clear the search

Good to know

-   File types: WAV, AIFF, MP3, FLAC, OGG, WMA and MIDI are analyzed and played. M4A, AAC, REX and
    RX2 files are listed and can be dragged, but not previewed.
-   MIDI sounds: previews use a built-in piano and drum kit. To use your own, load a SoundFont
    (.sf2) in Settings.
-   External drives: unplugging a drive does not remove its files, favorites or edits.
-   Your library is stored in %LOCALAPPDATA%\LowKei Audio\Cratewell. Copy that folder to back it up.

----------------------------------------------------------------------------------------------------

For developers

C++20 with JUCE 8.0.15 and SQLite. Audio analysis is written for this project and uses no copyleft
code.

    cmake -S . -B build -A x64
    cmake --build build --config Release --parallel
    ctest --test-dir build -C Release --output-on-failure

-   Source/Core: scanning, analysis, database and search, with no interface code
-   Source/Audio: file player and MIDI preview
-   Source/Platform: dragging out to other programs
-   Source/UI: the interface

To survey detection on your own files, run CoreTests <folder>. It prints what was found for each
one.

The GitHub build runs only when started by hand or when a version tag is pushed. Documentation is
written in Markdown; run python3 tools/build_docs.py to rebuild the text and PDF versions.

Copyright 2026 LowKei Audio. All rights reserved. Third-party notices are in ThirdParty/NOTICES.txt.
