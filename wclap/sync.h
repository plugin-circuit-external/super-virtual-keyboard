/*
    What the editor (ui.wasm) and the engine (module.wasm) exchange beside the state. Both sides hold a complete SvkAudioProcessor.
    The editor's never plays.

        edit    UI -> module   the input map as it is in use (128 int16), then the state as the original saves it, after every change.
                               The map follows from the state except for layers that wait for "Apply"
        key     UI -> module   Key, played on the virtual keyboard. Not the kit's midi frame: that is input and would be mapped
        held    module -> UI   NoteRouter::Held, the notes at the input, when they have changed
        file    both           a file of the user, see wclap_juce/file_sync.h
        ready   module -> UI   after the files, when a page opens

    Everything here runs on the main thread.
*/

#pragma once

#include "PluginProcessor.h"

#include <wclap_juce/file_sync.h>
#include <wclap_juce/protocol.h>

#include <cstring>

namespace svk_sync
{
enum Frame : uint8_t
{
    kEdit = juce::webclap::protocol::firstPluginType,
    kKey,
    kHeld,
    kFile,
    kReady
};

struct Key
{
    uint8_t isOn, channel, number, velocity;
};

using NoteTable = std::array<int16_t, 128>;

inline NoteTable readMap (const SvkAudioProcessor& p)
{
    NoteTable table {};
    for (int i = 0; i < 128; ++i)
        table[(size_t) i] = (int16_t) juce::jlimit (-32768, 32767, p.getMidiInputFilterMap()->getValue (i));
    return table;
}

/** The settings and the folder of the user's modes. */
inline juce::File getLibrary()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SuperVirtualKeyboard");
}
} // namespace svk_sync
