#pragma once
#include "Engine.h"
#include "GravewakeBank.h"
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
    juce::String loadNam (int unit, const juce::String& path); // unit 0..2: NAM, NAM 2, NAM 3; 3: the parallel amp's
    static constexpr int kNams = 4; static const char* namKey (int u) { static const char* k[] { "nam", "nam2", "nam3", "pnam" }; return k[u]; } static juce::String namSwitch (int u) { return juce::String (namKey (u)) + "_on"; }
    juce::String namPath (int u) const { const juce::ScopedLock l (irLock); return nams[(size_t) u].source; } juce::String namError (int u) const { const juce::ScopedLock l (irLock); return nams[(size_t) u].error; }
    vx::NamFile::Info namInfo (int u) const { const juce::ScopedLock l (irLock); return nams[(size_t) u].file.info; } bool hasNam (int u) const { const juce::ScopedLock l (irLock); return nams[(size_t) u].file.isLoaded(); }

    /** Order of the movable modules as text, e.g. "Gate|Chug|...". Reading tolerates names missing from older files. */
    static juce::String orderText (const vx::ChainOrder&); static vx::ChainOrder orderFrom (const juce::String&);

    /** Sound settings only, as stored in presets. */
    juce::ValueTree getSound() const; void setSound (const juce::ValueTree&);
    static bool isPresetParam (int p);
    void selectAB (int); int currentAB() const { return ab; } void copyAB();
    void loadPreset (const Preset&); juce::String presetName { "Default" }; bool isModified() const; void markClean();

    void loadGravewake (const GravewakeBank::Item&); void stepGravewake (int direction); juce::String gravewakeName; juce::SharedResourcePointer<GravewakeBank> gravewakeBank;
    std::shared_ptr<std::atomic<int>> gravewakeType = std::make_shared<std::atomic<int>> (1); // the names and units of its knobs depend on it

    vx::Engine engine; juce::AudioProcessorValueTreeState apvts; PresetLibrary presets; MidiControl midi { apvts };
    void stepPreset (int direction); void tapTempo(); void saveMidiSetup(); juce::File midiFile() const { return PresetLibrary::defaultRoot().getChildFile ("midi.xml"); }
private:
    void timerCallback() override; void rebuildIR (Slot); void reprepare(); void updateLatency(); void updateTempo();
    std::array<std::atomic<float>*, vx::kNumParams> raw {}; juce::CriticalSection irLock; mutable juce::CriticalSection prepareLock;
    struct IR { juce::String source, error; vx::Impulse original, ready; }; std::array<IR, 2> irs; struct Nam { vx::NamFile file; juce::String source, error; }; std::array<Nam, kNams> nams; void rebuildNam (int unit);
    std::array<juce::ValueTree, 2> slots; int ab = 0; juce::ValueTree clean; std::vector<float> scratch;
    double rate = 0; int preparedQuality = -1, midiSaved = 0, tick = 0; std::vector<double> taps;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VXProcessor)
};
