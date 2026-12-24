#pragma once
#include "Engine.h"
#include "NamFile.h"
#include "Midi.h"
#include "Presets.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>

class VXProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    VXProcessor(); ~VXProcessor() override;
    const juce::String getName() const override { return "VXAmp"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return engine.tailSeconds(); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    enum Slot { mainCab, parCab };
    /** `source` is "factory:<name>" or a file path. Returns an error text, empty when it worked. */
    juce::String loadIR (Slot, const juce::String& source);
    juce::String irSource (Slot s) const { const juce::ScopedLock l (irLock); return irs[s].source; }
    juce::String irName (Slot) const;
    vx::Impulse irCopy (Slot s) const { const juce::ScopedLock l (irLock); return irs[s].ready; }
    juce::String irError (Slot s) const { const juce::ScopedLock l (irLock); return irs[s].error; }
    std::atomic<int> irVersion { 0 };
    /** Loads a .nam file. Returns an error text, empty when it worked; the previous capture stays on an error. */
    juce::String loadNam (const juce::String& path);
    juce::String namPath() const { const juce::ScopedLock l (irLock); return namSource; } juce::String namError() const { const juce::ScopedLock l (irLock); return namErr; }
    vx::NamFile::Info namInfo() const { const juce::ScopedLock l (irLock); return nam.info; } bool hasNam() const { const juce::ScopedLock l (irLock); return nam.isLoaded(); }

    /** Sound settings only, as stored in presets. */
    juce::ValueTree getSound() const; void setSound (const juce::ValueTree&);
    static bool isPresetParam (int p);
    void selectAB (int); int currentAB() const { return ab; } void copyAB();
    void loadPreset (const Preset&); juce::String presetName { "Default" }; bool isModified() const; void markClean();

    vx::Engine engine; juce::AudioProcessorValueTreeState apvts; PresetLibrary presets; MidiControl midi { apvts };
    void stepPreset (int direction); void tapTempo(); void saveMidiSetup(); juce::File midiFile() const { return PresetLibrary::defaultRoot().getChildFile ("midi.xml"); }
private:
    void timerCallback() override; void rebuildIR (Slot); void reprepare(); void updateLatency(); void updateTempo();
    std::array<std::atomic<float>*, vx::kNumParams> raw {}; juce::CriticalSection irLock; mutable juce::CriticalSection prepareLock;
    struct IR { juce::String source, error; vx::Impulse original, ready; }; std::array<IR, 2> irs; vx::NamFile nam; juce::String namSource, namErr; void rebuildNam();
    std::array<juce::ValueTree, 2> slots; int ab = 0; juce::ValueTree clean; std::vector<float> scratch;
    double rate = 0; int preparedQuality = -1, midiSaved = 0, tick = 0; std::vector<double> taps;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VXProcessor)
};
