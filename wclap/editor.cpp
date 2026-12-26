/*
    SuperVirtualKeyboard's editor as ui.wasm.

    The original editor runs on the original's processor, which never plays here. What it would hand to the audio thread goes to
    the module instead, see sync.h. The user's settings and modes are a folder in the page's memory, the module keeps it.

    The exports at the end are called from webclap-ui.js.
*/

#include <emscripten.h>

#include <wclap_juce/editor.h>
#include <wclap_juce/editor_bridge.h>

#include "WebFonts.h"
#include "sync.h"

EM_JS (void, wclap_js_send, (const void* data, int size), {
    const host = Module["webclapHost"];
    if (host && host.send) host.send (HEAPU8.slice (data, data + size));
});

namespace
{
using namespace svk_sync;

struct App
{
    std::unique_ptr<juce::ScopedJuceInitialiser_GUI> juce;
    std::unique_ptr<SvkAudioProcessor> processor;
    std::unique_ptr<juce::webclap::ProcessorBridge> bridge;
    std::unique_ptr<wclap_juce::FileSync> files;
    std::unique_ptr<juce::AudioProcessorEditor> editor;

    // What the module has
    juce::ValueTree preset;
    NoteTable map {};

    bool isReady = false;
    int lastWidth = 0, lastHeight = 0;
    double pixelRatio = 1.0, startTime = -1.0, lastLook = 0.0;
};

App* app = nullptr;

void sendToHost (const void* data, size_t size) { wclap_js_send (data, (int) size); }

//==============================================================================
void createEditor()
{
    app->editor.reset (app->processor->createEditorIfNeeded());
    app->editor->setTopLeftPosition (0, 0);
    app->lastWidth = app->editor->getWidth();
    app->lastHeight = app->editor->getHeight();
    juce::webclap::setDesktop (app->lastWidth, app->lastHeight, app->pixelRatio);

    app->editor->addToDesktop (0);
    app->editor->setVisible (true);
    app->bridge->sendResize (app->lastWidth, app->lastHeight);
}

void followSize()
{
    const auto width = app->editor->getWidth(), height = app->editor->getHeight();

    if (width == app->lastWidth && height == app->lastHeight)
        return;

    app->lastWidth = width;
    app->lastHeight = height;
    app->bridge->sendResize (width, height);
}

//==============================================================================
void rememberState()
{
    app->preset = app->processor->getState().getPresetNode();
    app->map = readMap (*app->processor);
}

/** The original's processor doesn't say when the editor has changed something. Its getStateInformation() isn't used to look: it
    applies layers that wait for "Apply". */
void sendEdits()
{
    const auto preset = app->processor->getState().getPresetNode();
    const auto map = readMap (*app->processor);
    if (map == app->map && preset.isEquivalentTo (app->preset))
        return;

    app->preset = preset;
    app->map = map;

    juce::ValueTree plugin (SvkProperty::pluginStateNode), root (SvkProperty::svkParentNode);
    plugin.setProperty (SvkProperty::pluginPresetVersion, SVK_PRESET_VERSION, nullptr);
    plugin.appendChild (preset.createCopy(), nullptr);
    root.appendChild (plugin, nullptr);

    juce::MemoryOutputStream frame;
    frame.write (map.data(), sizeof (map));
    root.writeToStream (frame);
    app->bridge->sendPluginFrame (kEdit, frame.getData(), frame.getDataSize());
}

void playKey (bool isOn, int channel, int number, juce::uint8 velocity)
{
    sendEdits(); // the transposition may have just changed
    const Key key { isOn, (uint8_t) channel, (uint8_t) number, velocity };
    app->bridge->sendPluginFrame (kKey, &key, sizeof (key));
}

void receiveFrame (juce::uint8 type, const juce::uint8* payload, size_t size)
{
    if (type == kFile)
    {
        const auto path = app->files->receive (payload, size);
        if (path.endsWith (".svksettings"))
            app->processor->getPluginSettings()->loadSettingsFile();
        else if (path.endsWith (".svk"))
            app->processor->getPresetManager()->reloadModeLibrary();
    }
    else if (type == kReady)
    {
        app->isReady = true;
    }
    else if (type == kHeld && size == sizeof (NoteRouter::Held))
    {
        NoteRouter::Held held;
        std::memcpy (&held, payload, sizeof (held));
        app->processor->getMidiProcessor()->getNoteRouter().setHeld (held);
    }
}
} // namespace

extern "C"
{
EMSCRIPTEN_KEEPALIVE void wclap_ui_set_screen (int width, int height)
{
    juce::webclap::setScreenSize (width, height);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_init (double pixelRatio)
{
    if (app != nullptr)
        return 1;

    app = new App();
    app->pixelRatio = pixelRatio;

    juce::webclap::registerFont (WebFonts::DejaVuSans_ttf, (size_t) WebFonts::DejaVuSans_ttfSize, true);
    juce::webclap::setDesktop (16, 16, pixelRatio);

    app->juce = std::make_unique<juce::ScopedJuceInitialiser_GUI>();
    app->processor = std::make_unique<SvkAudioProcessor>();
    app->processor->getMidiProcessor()->onKeyPlayed = playKey;
    app->files = std::make_unique<wclap_juce::FileSync> (getLibrary());

    app->bridge = std::make_unique<juce::webclap::ProcessorBridge> (*app->processor, sendToHost);
    app->bridge->onPluginFrame = receiveFrame;
    app->bridge->onRemoteState = rememberState;
    rememberState();
    app->bridge->sendHello();
    return 1;
}

/** Returns the number of dirty rectangles to copy to the canvas. */
EMSCRIPTEN_KEEPALIVE int wclap_ui_frame (double timeMs)
{
    if (app == nullptr)
        return 0;

    if (app->startTime < 0)
        app->startTime = timeMs;

    // Without an answer from the module after a second, it shows the defaults
    if (app->editor == nullptr
        && ((app->bridge->getSnapshotsReceived() > 0 && app->isReady) || timeMs - app->startTime > 1000.0))
        createEditor();

    const auto changed = juce::webclap::tick (timeMs);

    if (app->editor != nullptr)
    {
        followSize();
        if (timeMs - app->lastLook >= 50.0)
        {
            app->lastLook = timeMs;
            sendEdits();
            app->files->sendChanges ([] (const auto& frame) { app->bridge->sendPluginFrame (kFile, frame.data(), frame.size()); }, 4 << 20);
        }
    }

    app->bridge->flush();

    return changed ? (int) juce::webclap::getDirtyRects().size() : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_set_desktop (int width, int height, double pixelRatio)
{
    if (app != nullptr)
        app->pixelRatio = pixelRatio;

    juce::webclap::setDesktop (width, height, pixelRatio);
}

EMSCRIPTEN_KEEPALIVE const uint8_t* wclap_ui_framebuffer() { return juce::webclap::getFramebuffer(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_width()      { return juce::webclap::getFramebufferWidth(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_height()     { return juce::webclap::getFramebufferHeight(); }

/** x, y, width, height per rectangle, physical pixels. */
EMSCRIPTEN_KEEPALIVE const int* wclap_ui_dirty_rects()
{
    return reinterpret_cast<const int*> (juce::webclap::getDirtyRects().data());
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_mouse (int type, float x, float y, int buttons, int modifiers)
{
    juce::webclap::mouse ((juce::webclap::MouseEventType) type, x, y, buttons, modifiers);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_wheel (float x, float y, float deltaX, float deltaY, int isSmooth, int modifiers)
{
    return juce::webclap::wheel (x, y, deltaX, deltaY, isSmooth != 0, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_key (int isDown, int keyCode, int textCharacter, int modifiers)
{
    return juce::webclap::key (isDown != 0, keyCode, (juce::juce_wchar) textCharacter, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_focus (int hasFocus) { juce::webclap::focus (hasFocus != 0); }

EMSCRIPTEN_KEEPALIVE void wclap_ui_clipboard (const char* utf8)
{
    juce::webclap::setClipboardText (juce::String::fromUTF8 (utf8));
}

/** A protocol frame from the DSP side (relayed by the host). */
EMSCRIPTEN_KEEPALIVE void wclap_ui_receive (const uint8_t* data, int size)
{
    if (app == nullptr)
        return;

    app->bridge->receive (data, (size_t) size);
}

/** Parameter list as JSON, for test hosts that have no DSP module to ask. Not part of the protocol. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_describe()
{
    static std::string json;

    if (app == nullptr)
        return "[]";

    juce::Array<juce::var> list;

    for (auto* parameter : app->processor->getParameters())
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("id", (juce::int64) juce::webclap::ProcessorBridge::clapIdFor (*parameter));
        object->setProperty ("name", parameter->getName (64));
        object->setProperty ("value", parameter->getValue());
        object->setProperty ("text", parameter->getCurrentValueAsText());
        list.add (juce::var (object));
    }

    json = juce::JSON::toString (juce::var (list), true).toStdString();
    return json.c_str();
}

/** Display text for a normalised value, for the same test hosts. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_value_text (uint32_t clapId, double value)
{
    static std::string text;

    if (app == nullptr)
        return "";

    if (auto* parameter = app->bridge->findParameter (clapId))
        text = parameter->getText ((float) value, 32).toStdString();
    else
        text.clear();

    return text.c_str();
}
}
