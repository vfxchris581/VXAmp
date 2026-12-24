#include "NamFile.h"
#include "TestRiff.h"
#include "fx/SincResampler.h"
#include "NAM/get_dsp.h"
#include "NAM/container.h"
#include "NAM/convnet.h"
#include "NAM/linear.h"
#include "NAM/lstm.h"
#include "NAM/sequential.h"
#include "NAM/wavenet/model.h"
#include <fstream>

namespace vx
{
struct NamFile::Data { nlohmann::json json; };
// Each architecture registers itself when its object file is linked. Naming one function of each keeps the linker from dropping them.
using Parser = std::unique_ptr<nam::ModelConfig> (*) (const nlohmann::json&, double);
Parser volatile const kArchitectures[] { nam::linear::create_config, nam::lstm::create_config, nam::convnet::create_config, nam::container::create_config, nam::sequential::create_config, nam::wavenet::create_config };
NamFile::NamFile() { for (auto& p : kArchitectures) (void) p; } NamFile::~NamFile() = default; NamFile::NamFile (NamFile&&) noexcept = default; NamFile& NamFile::operator= (NamFile&&) noexcept = default;
bool NamFile::isLoaded() const { return d != nullptr; }

namespace
{
struct NamCapture : Capture
{
    std::unique_ptr<nam::DSP> dsp; vfxa::ResamplingPair rs; std::vector<NAM_SAMPLE> a, b; OnePole dc;
    void model (const float* in, float* out, int n)
    { for (int i = 0; i < n; ++i) a[(size_t) i] = (NAM_SAMPLE) in[i]; NAM_SAMPLE* pi[] { a.data() }; NAM_SAMPLE* po[] { b.data() }; dsp->process (pi, po, n); for (int i = 0; i < n; ++i) out[i] = (float) dc.hp (b[(size_t) i]); } // some captures carry an offset
    void process (const float* in, float* out, int n) override { rs.process (in, out, n, [this] (const float* x, float* y, int k) { model (x, y, k); }); }
};
double rateOf (const nam::DSP& m) { const double r = m.GetExpectedSampleRate(); return r > 1000 ? r : 48000; }
std::string text (const nlohmann::json& j, const char* k) { return j.is_object() && j.contains (k) && j[k].is_string() ? j[k].get<std::string>() : std::string(); }
}

std::string NamFile::load (const std::filesystem::path& p)
{
    const auto name = p.filename().u8string(); const std::string n (name.begin(), name.end());
    try
    {
        std::ifstream f (p, std::ios::binary); if (! f) return n + " was not found.";
        auto x = std::make_unique<Data>(); f >> x->json;
        if (! x->json.is_object() || ! x->json.contains ("architecture") || ! x->json.contains ("weights")) return n + " is not a NAM capture.";
        nam::DspLoadOptions o; o.prewarm = false; const auto m = nam::get_dsp (x->json, o); if (m == nullptr) return n + " can't be loaded.";
        if (m->NumInputChannels() != 1 || m->NumOutputChannels() != 1) return n + " isn't a mono capture.";
        const auto meta = x->json.contains ("metadata") ? x->json["metadata"] : nlohmann::json(); Info i; i.architecture = text (x->json, "architecture"); i.version = text (x->json, "version"); i.name = text (meta, "name"); i.gear = text (meta, "gear_type"); i.sampleRate = rateOf (*m); i.calibrated = m->HasInputLevel();
        info = i; d = std::move (x); return {};
    }
    catch (const std::exception& e) { std::string w = e.what(); if (w.size() > 90) w = w.substr (0, 90) + "..."; return n + " can't be loaded: " + w; }
    catch (...) { return n + " can't be loaded."; }
}

std::unique_ptr<Capture> NamFile::make (double fs) const
{
    if (! d) return nullptr;
    try
    {
        auto c = std::make_unique<NamCapture>(); nam::DspLoadOptions o; o.prewarm = false; c->dsp = nam::get_dsp (d->json, o);
        const double r = c->dsp->SupportsArbitrarySampleRate() ? fs : rateOf (*c->dsp);
        c->rs.prepare (fs, r, 16); c->dc.set (8, r); c->latency = c->rs.latencySamples(); const int max = std::max (16, c->rs.maxInnerBlock()); c->a.assign ((size_t) max, 0); c->b.assign ((size_t) max, 0);
        // 0 dBFS inside VXAmp stands for 3 V peak at the jack = 8.75 dBu. Captures that state their level get exactly that.
        if (c->dsp->HasInputLevel()) c->calibration = dbToGain (clampv (8.75 - c->dsp->GetInputLevel(), -24.0, 24.0));
        c->dsp->ResetAndPrewarm (r, max);
        const auto riff = TestRiff::render (r); const int n = (int) std::min (riff.size(), (size_t) (r * 1.2)); std::vector<float> x ((size_t) max), y ((size_t) max); double si = 0, so = 0;
        for (int i = 0; i + max <= n; i += max) { for (int k = 0; k < max; ++k) x[(size_t) k] = (float) (riff[(size_t) (i + k)] * 0.9 * c->calibration); c->model (x.data(), y.data(), max); for (int k = 0; k < max; ++k) { si += std::pow (riff[(size_t) (i + k)] * 0.9, 2); so += std::pow (y[(size_t) k], 2); } }
        c->rmsIn = std::sqrt (si / n); c->rmsOut = std::max (std::sqrt (so / n), 1e-5); if (! std::isfinite (c->rmsOut)) return nullptr;
        c->dsp->ResetAndPrewarm (r, max); c->dc.reset(); return c;
    }
    catch (...) { return nullptr; }
}
}
