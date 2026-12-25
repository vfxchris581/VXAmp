#pragma once
#include "Look.h"
#include "Processor.h"

class RigView;
struct StarButton : juce::Button
{
    StarButton() : juce::Button ("Favorite") {}
    void paintButton (juce::Graphics& g, bool over, bool) override
    { getLookAndFeel().drawButtonBackground (g, *this, col::raised, over, false); juce::Path s; s.addStar (getLocalBounds().toFloat().getCentre(), 5, 4.2f, 9.5f, 0); g.setColour (getToggleState() ? col::ember : col::dim); if (getToggleState()) g.fillPath (s); else g.strokePath (s, juce::PathStrokeType (1.4f)); }
};
/** Window shell: keeps the aspect ratio and scales the fixed-size rig view, so every size stays sharp. */
class VXEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget
{
public:
    static constexpr int W = 1180, H = 720;
    explicit VXEditor (VXProcessor&); ~VXEditor() override;
    void resized() override; void paint (juce::Graphics&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override; void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override; void fileDragExit (const juce::StringArray&) override;
    RigView& view() { return *rig; }
private:
    VXProcessor& proc; Look look; std::unique_ptr<RigView> rig; std::unique_ptr<juce::TooltipWindow> tips; bool dragging = false;
};

/** The whole interface at its design size. */
class RigView : public juce::Component, private juce::Timer
{
public:
    explicit RigView (VXProcessor&, juce::AudioProcessorEditor&); ~RigView() override;
    void paint (juce::Graphics&) override; void resized() override;
    void select (const juce::String& module); juce::String selected() const { return current; }
    enum Page { none, presetPage, irPage, namPage, metroPage, midiPage, tunerPage, settingsPage, gravewakePage };
    void open (Page, VXProcessor::Slot slot = VXProcessor::mainCab, int unit = 0); void close(); Page page() const { return openPage; }
    void moveModule (const juce::String& module, int position); // position among the movable modules
    void tick(); void setDropHint (bool b) { dropHint = b; repaint(); }
    VXProcessor& proc; juce::AudioProcessorEditor& window;
    std::function<void (bool)> tooltipsChanged;
private:
    void timerCallback() override { tick(); } void step (int); void paintOverChildren (juce::Graphics&) override;
    struct Tile; friend struct Tile; void dragTile (Tile&, int x); void dropTile(); void layoutChain (bool glide = false); void resetOrder(); juce::Rectangle<int> slot (int) const; bool dragging = false; vx::ChainOrder shownOrder = vx::defaultOrder(); struct AmpFace; struct Panel; struct Meter; juce::OwnedArray<Tile> tiles; std::unique_ptr<AmpFace> face; std::unique_ptr<Panel> panel; std::unique_ptr<Meter> inMeter, outMeter;
    juce::TextButton prev { "<" }, next { ">" }, preset, save { "Save" }, a { "A" }, b { "B" }, copy { "A > B" }, cleanse { "Cleanse" }, tuner { "Tuner" }, metro { "Metronome" }, midiB { "MIDI" }, riff { "Test riff" }, settings { "Settings" }; StarButton fav;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> cleanseAtt; std::unique_ptr<juce::Component> overlay; juce::String current { "Gate" }; Page openPage = none; bool dropHint = false; int midiScan = 0;
};
