/*
    SuperVirtualKeyboard as module.wasm: the original's processor, wrapped by the kit's plugin.cpp. SVK_HEADLESS leaves out the
    editor, which is ui.wasm (editor.cpp), and the library of modes. sync.h lists what the two exchange beside the state.
*/

#include "sync.h"

#include <wclap_juce/plugin.h>

#include <clap/plugin-features.h>

#include <optional>

namespace
{
using namespace svk_sync;

NoteRouter& getRouter (const juce::AudioProcessor& processor)
{
    return static_cast<const SvkAudioProcessor&> (processor).getMidiProcessor()->getNoteRouter();
}

/** Runs on the main thread, while the audio thread may be processing. */
struct Page final : wclap_juce::PageExtension
{
    void receive (juce::AudioProcessor& processor, std::uint8_t type, const void* payload, std::size_t size) override
    {
        if (type == kEdit && size > sizeof (NoteTable))
        {
            NoteTable table;
            std::memcpy (table.data(), payload, sizeof (table));
            processor.setStateInformation (static_cast<const char*> (payload) + sizeof (table), (int) (size - sizeof (table)));

            juce::Array<int> map;
            for (const auto note : table)
                map.add (note);
            static_cast<SvkAudioProcessor&> (processor).setMidiInputMap (NoteMap (map), false);
            pageEditedState = true;
        }
        else if (type == kKey && size == sizeof (Key))
        {
            Key key;
            std::memcpy (&key, payload, sizeof (key));
            getRouter (processor).playKey (key.isOn != 0, key.channel, key.number, (juce::uint8) juce::jmin<int> (127, key.velocity));
        }
        else if (type == kFile)
        {
            files.receive (payload, size);
        }
    }

    void opened() override
    {
        files.forget();
        justOpened = true;
        sentHeld.reset();
    }

    void update (juce::AudioProcessor& processor, const Sender& send) override
    {
        lastUpdate = juce::Time::getMillisecondCounter();

        if (justOpened)
            getRouter (processor).releaseKeys(); // of a page that is gone

        // Other instances may have changed the files
        if (justOpened || lastUpdate - lastLook >= 1000)
        {
            lastLook = lastUpdate;
            if (! files.sendChanges ([&] (const auto& frame) { send (kFile, frame.data(), frame.size()); }, 1 << 20))
            {
                lastLook = lastUpdate - 1000;
                return;
            }
        }

        if (std::exchange (justOpened, false))
            send (kReady, nullptr, 0);

        const auto held = getRouter (processor).getHeld();
        if (! sentHeld || std::memcmp (&held, &*sentHeld, sizeof (held)) != 0)
        {
            sentHeld = held;
            send (kHeld, &held, sizeof (held));
        }
    }

    /** A page that closes can't let go of its keys. */
    void runMainThread (juce::AudioProcessor& processor) override
    {
        if (getRouter (processor).hasKeysDown() && juce::Time::getMillisecondCounter() - lastUpdate > 500)
            getRouter (processor).releaseKeys();
    }

    bool needsMainThread (juce::AudioProcessor& processor) const noexcept override { return getRouter (processor).hasKeysDown(); }

private:
    wclap_juce::FileSync files { getLibrary() };
    std::optional<NoteRouter::Held> sentHeld;
    juce::uint32 lastLook = 0, lastUpdate = 0;
    bool justOpened = false;
};
} // namespace

std::unique_ptr<wclap_juce::PageExtension> wclap_juce::createPageExtension() { return std::make_unique<Page>(); }

const wclap_juce::PluginInfo& wclap_juce::getPluginInfo()
{
    static const char* const features[] = { CLAP_PLUGIN_FEATURE_NOTE_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr };

    static const PluginInfo info {
        "com.everytone.supervirtualkeyboard", // the original's bundle id, it has no CLAP
        "SuperVirtualKeyboard",
        "Everytone",
        "https://github.com/vsicurella/SuperVirtualKeyboard",
        JucePlugin_VersionString,
        "Keyboard for microtonal scales, which also maps the notes of an ordinary one to them",
        features,
        "/ui/index.html",
        1000,
        210
    };

    return info;
}
