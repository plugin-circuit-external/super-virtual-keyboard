/*
  ==============================================================================

    NoteRouter.h

    What runs on the audio thread: incoming notes through the input map, notes of
    the virtual keyboard through the transposition. The message thread hands the
    settings over in atomics and the played keys in a queue, so that nothing here
    waits or allocates. Every note off goes to where its note on went, also if the
    map, the transposition or the channel has changed in between.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>

#include <array>
#include <atomic>

class NoteRouter
{
public:

    /** The notes held at the input, before and after the map: a bit for every channel. */
    struct Held
    {
        std::array<uint16, 128> original {}, remapped {};
    };

    NoteRouter()
    {
        for (int i = 0; i < 128; ++i)
            map[(size_t) i] = i;
        for (auto& channel : inputTargets)
            channel.fill(nothing);
        keyTargets.fill({ 1, nothing });
        output.ensureSize(bufferSize);
    }

    //==============================================================================
    // Message thread

    void setMap(const Array<int>& notesOut)
    {
        for (int i = 0; i < 128; ++i)
            map[(size_t) i].store(notesOut[i], std::memory_order_relaxed);
    }

    void setShift(int steps) { shift.store(steps, std::memory_order_relaxed); }

    /** A key of the virtual keyboard. */
    void playKey(bool isOn, int channel, int key, uint8 velocity)
    {
        if (!isPositiveAndBelow(key, 128) || channel < 1 || channel > 16)
            return;

        // While no audio runs the queue fills up: there is always room for the note offs
        if (isOn ? queue.getFreeSpace() <= 256 : !keysDown[(size_t) key])
            return;

        if (keysDown[(size_t) key] != isOn)
            numKeysDown += isOn ? 1 : -1;
        keysDown[(size_t) key] = isOn;

        const auto scope = queue.write(1);
        if (scope.blockSize1 + scope.blockSize2 > 0)
            played[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] =
                { isOn, (uint8) channel, (uint8) key, velocity };
    }

    /** Lets go of all keys of the virtual keyboard. */
    void releaseKeys()
    {
        for (int key = 0; key < 128; ++key)
            playKey(false, 1, key, 0);
    }

    /** Any thread. */
    bool hasKeysDown() const { return numKeysDown.load(std::memory_order_relaxed) > 0; }

    /** Any thread: the next block ends every note. */
    void releaseAll() { shouldReleaseAll = true; }

    Held getHeld() const
    {
        Held held;
        for (size_t i = 0; i < 128; ++i)
        {
            held.original[i] = original[i].load(std::memory_order_relaxed);
            held.remapped[i] = remapped[i].load(std::memory_order_relaxed);
        }
        return held;
    }

    /** For an editor whose processor runs elsewhere. */
    void setHeld(const Held& held)
    {
        for (size_t i = 0; i < 128; ++i)
        {
            original[i].store(held.original[i], std::memory_order_relaxed);
            remapped[i].store(held.remapped[i], std::memory_order_relaxed);
        }
    }

    //==============================================================================
    // Audio thread

    void process(MidiBuffer& midi, int numSamples)
    {
        output.clear();

        if (shouldReleaseAll.exchange(false))
            endAllNotes();

        for (const auto event : midi)
        {
            const auto status = event.data[0] & 0xf0;

            if (event.numBytes == 3 && (status == 0x80 || status == 0x90) && event.data[1] < 128)
                processInput(event);
            else
                output.addEvent(event.data, event.numBytes, event.samplePosition);
        }

        const auto scope = queue.read(queue.getNumReady());
        int position = 0;
        scope.forEach([&](int index)
        {
            processKey(played[(size_t) index], jlimit(0, jmax(0, numSamples - 1), position++));
        });

        midi.swapWith(output);
    }

private:

    struct PlayedKey
    {
        bool isOn;
        uint8 channel, key, velocity;
    };

    struct KeyTarget
    {
        int channel, note;
    };

    void add(int status, int channel, int note, int velocity, int position)
    {
        const uint8 data[] { (uint8) (status | (channel - 1)), (uint8) note, (uint8) velocity };
        output.addEvent(data, 3, position);
    }

    static bool isNote(int note) { return isPositiveAndBelow(note, 128); }

    void processInput(const MidiMessageMetadata& event)
    {
        const int channel = (event.data[0] & 0x0f) + 1;
        const int note = event.data[1];
        const bool isOn = (event.data[0] & 0xf0) == 0x90 && event.data[2] > 0;
        const auto bit = (uint16) (1 << (channel - 1));

        auto& target = inputTargets[(size_t) (channel - 1)][(size_t) note];
        const int mapped = map[(size_t) note].load(std::memory_order_relaxed);

        if (isOn && isNote(target) && target != mapped)
            endInputNote(channel, target, event.samplePosition);

        const int noteOut = isOn || target == nothing ? mapped : target;
        target = isOn ? (isNote(mapped) ? mapped : silent) : nothing;

        setBit(original[(size_t) note], bit, isOn);

        if (isNote(noteOut)) // the map leaves notes out with numbers beyond the range
        {
            setBit(remapped[(size_t) noteOut], bit, isOn);
            add(event.data[0] & 0xf0, channel, noteOut, event.data[2], event.samplePosition);
        }
    }

    void endInputNote(int channel, int note, int position)
    {
        setBit(remapped[(size_t) note], (uint16) (1 << (channel - 1)), false);
        add(0x80, channel, note, 0, position);
    }

    void processKey(const PlayedKey& k, int position)
    {
        auto& target = keyTargets[k.key];
        const int note = k.key + shift.load(std::memory_order_relaxed);

        if (isNote(target.note) && (!k.isOn || target.note != note || target.channel != k.channel))
            add(0x80, target.channel, target.note, k.isOn ? 0 : k.velocity, position);

        target = { k.channel, k.isOn && isNote(note) ? note : nothing };

        if (target.note != nothing)
            add(0x90, k.channel, note, k.velocity, position);
    }

    void endAllNotes()
    {
        for (int channel = 1; channel <= 16; ++channel)
        {
            for (int note = 0; note < 128; ++note)
            {
                auto& target = inputTargets[(size_t) (channel - 1)][(size_t) note];
                if (isNote(target))
                    endInputNote(channel, target, 0);
                target = nothing;
            }
        }

        for (auto& target : keyTargets)
        {
            if (isNote(target.note))
                add(0x80, target.channel, target.note, 0, 0);
            target.note = nothing;
        }

        for (auto& note : original)
            note.store(0, std::memory_order_relaxed);
    }

    /** Only the audio thread changes the bits. */
    static void setBit(std::atomic<uint16>& bits, uint16 bit, bool isOn)
    {
        const auto before = bits.load(std::memory_order_relaxed);
        bits.store((uint16) (isOn ? before | bit : before & ~bit), std::memory_order_relaxed);
    }

    static constexpr int nothing = -1, silent = -2;
    static constexpr int bufferSize = 65536; // of MIDI data in a block, before it allocates

    std::array<std::atomic<int>, 128> map;
    std::atomic<int> shift { 0 };
    std::atomic<bool> shouldReleaseAll { false };
    std::array<std::atomic<uint16>, 128> original {}, remapped {};

    AbstractFifo queue { 1024 };
    std::array<PlayedKey, 1024> played {};
    std::array<bool, 128> keysDown {}; // message thread
    std::atomic<int> numKeysDown { 0 };

    std::array<std::array<int, 128>, 16> inputTargets; // where the held notes went
    std::array<KeyTarget, 128> keyTargets;
    MidiBuffer output;
};
