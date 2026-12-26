# SuperVirtualKeyboard

A WCLAP port of [SuperVirtualKeyboard](https://github.com/vsicurella/SuperVirtualKeyboard) by Vincenzo Sicurella (Everytone; public
domain by the Unlicense, release v0.4.1-alpha). It is not an official build.

Build: `scripts/build-port.sh ../super-virtual-keyboard` in `circuit-forge`. No submodules are needed.

## What works

It is a note effect: a keyboard on the screen that plays notes, and a map that sends the notes of an ordinary keyboard to the keys of
a microtonal scale. It needs no transport and has no parameters: scales, mappings and colours are in the state. There is no audio
output, only the application used one.

Tried by script in the kit's test page, in Chromium, Firefox and WebKit: playing with the mouse, chords held with Shift, moving them
with the arrow keys, transposition, period and channel, scales by hand and from the library, all three kinds of mapping, colours, all
dialogs, loading states with each of the dialogs and menus open, reopening the editor, closing it with keys held, and all of it while
the audio is suspended.

The notes and the states were compared natively with the unchanged original for 60 settings, blocks of 1 to 1000 samples and 16
channels: every event is identical, but for the faults named below.

## What doesn't

- Save > Mode, Save > Preset and Load > Preset do nothing, as in the original.
- The General settings are left out: they choose folders, and a page has none. Load > Mode keeps a copy of the file, so that it stays in
  the menu under User. These copies stay between sessions only if the host gives the plugin a folder.
- Exports are downloads.
- The editor opens at 1000x210 each time. It grows while a dialog is open that is higher than that.
- Clicks always have the velocity 127, as in the original.

Not tested: the page in a native host.

## What was changed

- `NoteRouter.h` is new and does what `processMidi` did, without locks, waiting or allocations. A note off goes where its note on went:
  in the original notes hung when the map, the transposition or the channel changed while they were held, and when the host
  stopped the plugin.
- Notes that the map sends beyond 0 to 127 are left out. The original sent the number's lowest bits, another note.
- A new instance keeps its mapping in the state. In the original it was lost unless a state had been loaded before.
- A period shift follows a change of the scale.
- Mapping keys by hand works, and so do the table in the Mapping settings and Reset: the original's editor waited for an answer
  that nobody gave. The buttons Layers and Apply are shown for By Key Layers instead of Mode To Mode.
- Damaged states and files change nothing, and neither do scales without steps or with single steps above 128 or more than 1024 in all.
- Chords end when Shift goes up also after they were moved, over any part of the editor and in edit mode, and when the page loses the
  focus. The lowest key ends when the mouse goes up. Loading a state ends the keys held in the editor.
- Repairs of what crashed: closing the settings while colours were edited, dialogs whose scale is gone after a state load.
- Exports propose the scale's name as the file name, and the MIDI file isn't appended to an older one.
- The editor draws only the keys that have changed, not the whole keyboard 30 times a second.
- The editor is left out with `SVK_HEADLESS` in `module.wasm`; `SVK_WEB` marks what is different in `ui.wasm`. That one holds a second
  processor, whose edits and keys go to the module, see `sync.h`.
- `index.html` reports Shift, Ctrl and Alt when they go up, which the kit does only with the next movement of the mouse.

## Licences in the source tree

The editor draws everything itself. The scales in `Resources/FactoryModes.txt` are the author's.
