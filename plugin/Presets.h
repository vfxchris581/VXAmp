#pragma once
#include <juce_data_structures/juce_data_structures.h>

struct Preset { juce::String name, category, info; bool factory = false; juce::File file; juce::ValueTree sound; };

/** Factory presets live in the program; user presets are files the user can copy, share and back up. */
class PresetLibrary
{
public:
    explicit PresetLibrary (juce::File root = defaultRoot());
    static juce::File defaultRoot();
    static juce::ValueTree baseSound(); // every preset parameter at its default
    void refresh();
    const std::vector<Preset>& all() const { return list; }
    const Preset* find (const juce::String& name) const;
    juce::StringArray categories() const;
    /** `text` searches name, category and description. Category may be "All", "Favorites" or "User". */
    std::vector<const Preset*> filter (const juce::String& category, const juce::String& text) const;
    juce::String save (const juce::String& name, const juce::String& category, const juce::ValueTree& sound); // returns an error, or empty
    juce::String importFile (const juce::File&);
    static juce::String exportFile (const Preset&, const juce::File&);
    bool remove (const Preset&);
    bool isFavorite (const juce::String& n) const { return favorites.contains (n); }
    void toggleFavorite (const juce::String&);
    juce::File presetFolder() const { return root.getChildFile ("Presets"); }
    juce::File namFolder() const { return root.getChildFile ("NAM Captures"); }
    juce::File irFolder() const { return root.getChildFile ("Impulse Responses"); }
private:
    static bool read (const juce::File&, Preset&);
    juce::File root; std::vector<Preset> list; juce::StringArray favorites;
};
