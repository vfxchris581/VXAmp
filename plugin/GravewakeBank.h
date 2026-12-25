#pragma once
#include "GravewakeModule.h"
#include <juce_core/juce_core.h>

/** Gravewake's presets: its factory bank, plus the user's own from the Gravewake plugin if it is installed. */
class GravewakeBank
{
public:
    struct Item { juce::String name, category; std::vector<std::pair<int, float>> values; }; // VXAmp parameter, natural value
    GravewakeBank(); const std::vector<Item>& factory() const { return bank; } std::vector<Item> user() const; static juce::File userFolder(); static bool read (const juce::var&, Item&);
    /** Settings a reverb preset leaves alone: held tails and how old tails ring out. */
    static bool belongs (int p) { return p != vx::gw_freeze && p != vx::gw_infinite && p != vx::gw_spill && p != vx::gw_spill_time; }
private:
    std::vector<Item> bank;
};
