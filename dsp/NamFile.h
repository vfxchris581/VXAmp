#pragma once
#include "Capture.h"
#include <filesystem>
#include <string>

namespace vx
{
/** A .nam file (Neural Amp Modeler, A1 and A2 generations), run by the official NAM core. */
class NamFile
{
public:
    NamFile(); ~NamFile(); NamFile (NamFile&&) noexcept; NamFile& operator= (NamFile&&) noexcept;
    /** Returns an error text, or an empty string. */
    std::string load (const std::filesystem::path&);
    bool isLoaded() const;
    /** Builds a runnable instance for one sample rate. Throws nothing; returns null when the model can't run. */
    std::unique_ptr<Capture> make (double fs) const;
    struct Info { std::string architecture, name, gear, version; double sampleRate = 0; bool calibrated = false; };
    Info info;
private:
    struct Data; std::unique_ptr<Data> d;
};
}
