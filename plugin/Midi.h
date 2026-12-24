#pragma once
#include "Engine.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>

/** Foot controllers: assigns footswitches and expression pedals to parameters and actions.
    Messages arrive on the audio thread (host) or a MIDI thread (device opened directly) and are handled without locks. */
class MidiControl : private juce::MidiInputCallback
{
public:
    enum Kind { cc, note, program };
    enum Mode { automatic, toggle, momentary, pedal }; // automatic: pedal for knobs, toggle for switches
    enum Action { nextPreset = 1000, prevPreset, abSwitch, tapTempo, lastAction };
    struct Binding { int kind = cc, channel = 0, number = 0, target = 0, mode = automatic; float from = 0, to = 1; bool operator== (const Binding&) const = default; }; // channel 0: any
    static juce::String targetName (int target); static juce::String messageName (const Binding&); static bool isSwitch (int target);
    static constexpr int kModes = 4; static const char* modeName (int m) { static const char* n[] { "Automatic", "Switch", "Hold", "Pedal" }; return n[m]; }

    explicit MidiControl (juce::AudioProcessorValueTreeState&); ~MidiControl() override;

    // any real-time thread
    void handle (const juce::MidiMessage&);
    /** Audio thread: the value of a parameter, including pedal moves the host hasn't seen yet. */
    float valueOf (int p, float host) const { const float v = live[(size_t) p].load (std::memory_order_relaxed); return v > -1e8f ? v : host; }

    // message thread
    void flush(); // passes pedal moves on to the host and the screen
    int takeAction (int action) { return actions[(size_t) (action - nextPreset)].exchange (0); }
    int takeProgram() { return programRequest.exchange (-1); }
    void learn (int target) { learnFor = target; learned.store (0); } int learning() const { return learnFor; } void cancelLearn() { learnFor = -1; }
    std::vector<Binding> bindings() const { return *table.load(); } void setBindings (std::vector<Binding>); void remove (int target); const Binding* find (int target) const;
    juce::String lastMessage() const; std::atomic<int> activity { 0 }, version { 0 };
    bool programSelects = true;

    juce::ValueTree save() const; void restore (const juce::ValueTree&);
    // a controller opened by VXAmp itself, for hosts that don't pass MIDI to effects
    void setDevice (const juce::String& name); juce::String device() const { return wanted; } bool deviceOpen() const { return input != nullptr; } void checkDevice();
private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override { handle (m); }
    void apply (const Binding&, int value, bool press, bool release);
    juce::AudioProcessorValueTreeState& state; std::array<std::atomic<float>*, vx::kNumParams> raw {}; std::array<std::atomic<float>, vx::kNumParams> live; std::array<std::atomic<bool>, vx::kNumParams> dirty; std::array<juce::RangedAudioParameter*, vx::kNumParams> params {};
    std::vector<std::unique_ptr<std::vector<Binding>>> tables; std::atomic<const std::vector<Binding>*> table { nullptr }; // old tables stay alive, so readers never need a lock
    std::array<std::atomic<int>, lastAction - nextPreset> actions {}; std::atomic<int> programRequest { -1 }, learnFor { -1 }; std::atomic<uint32_t> learned { 0 }, last { 0 };
    std::array<std::atomic<bool>, 16 * 128> down {}; juce::String wanted; std::unique_ptr<juce::MidiInput> input;
};
