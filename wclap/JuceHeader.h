// In place of the header that JUCE's CMake functions generate for the original
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>

using namespace juce;

// The host connects the MIDI ports. The original opens devices of its own only as an application, here there are none.
// In place of juce_audio_devices:
struct MidiDeviceInfo
{
    String name, identifier;

    bool operator== (const MidiDeviceInfo& other) const { return identifier == other.identifier; }
    bool operator!= (const MidiDeviceInfo& other) const { return ! operator== (other); }
};

struct MidiInput;

struct MidiInputCallback
{
    virtual ~MidiInputCallback() = default;
    virtual void handleIncomingMidiMessage (MidiInput*, const MidiMessage&) = 0;
};

struct MidiInput
{
    static Array<MidiDeviceInfo> getAvailableDevices() { return {}; }
    static std::unique_ptr<MidiInput> openDevice (const String&, MidiInputCallback*) { return nullptr; }
    String getName() const { return {}; }
    void start() {}
    void stop() {}
};

struct MidiOutput
{
    static Array<MidiDeviceInfo> getAvailableDevices() { return {}; }
    static std::unique_ptr<MidiOutput> openDevice (const String&) { return nullptr; }
    String getName() const { return {}; }
    void sendMessageNow (const MidiMessage&) {}
    void sendBlockOfMessagesNow (const MidiBuffer&) {}
};
