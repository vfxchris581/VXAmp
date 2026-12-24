#pragma once
/** The single list of every parameter. The plugin, the engine, the presets and the tests are all driven by it. */
namespace vx
{
enum class Kind { Float, Toggle, Choice };
struct ParamInfo { const char* id; const char* module; const char* name; float min, max, def, centre; const char* unit; Kind kind; const char* choices; const char* tip; };

#define VX_PARAMS(F, T, C) \
 F(in_gain,   "Input", "Input", -24, 24, 0, 0, "dB", "Manual input level, before everything else.") \
 C(in_source, "Input", "Source", 0, "Left|Right|Sum", "Which input channel carries the guitar.") \
 T(di_on,     "DI Match", "DI Match", 0, "Corrects the tone of your guitar's DI towards the chosen reference. Press Analyse and play first.") \
 C(di_profile,"DI Match", "Reference", 0, "Modern Ceramic 8|Tight Active 7|Baritone Alnico|Passive Bright 6|Percussive Fanned 8", "Target response the analysed DI is matched to.") \
 F(di_amount, "DI Match", "Amount", 0, 100, 100, 50, "%", "How much of the correction curve is applied.") \
 F(di_smooth, "DI Match", "Smooth", 0, 100, 35, 50, "%", "Rounds off the correction curve for a gentler match.") \
 T(ai_on,     "Auto Input", "Auto Input", 1, "Sets the level into the amp by itself: strum hard and it settles.") \
 F(ai_target, "Auto Input", "Target", -24, -3, -10, -12, "dB", "Level your hardest playing is brought to.") \
 C(ai_detect, "Auto Input", "Detect", 2, "Peak|RMS|Both", "What the level is measured from.") \
 T(ai_protect,"Auto Input", "Clip Guard", 1, "Rounds off input peaks that would clip.") \
 T(gate_on,   "Gate", "Gate", 1, "Noise gate built for fast staccato playing.") \
 F(gate_thr,  "Gate", "Threshold", -85, -15, -56, -50, "dB", "Signal above this opens the gate.") \
 F(gate_att,  "Gate", "Attack", 0.05, 20, 0.3, 2, "ms", "How fast the gate opens.") \
 F(gate_rel,  "Gate", "Release", 3, 500, 45, 60, "ms", "How fast the gate closes.") \
 F(gate_hold, "Gate", "Hold", 0, 250, 18, 40, "ms", "Time the gate stays open after the signal drops.") \
 F(gate_hyst, "Gate", "Hysteresis", 0, 16, 6, 8, "dB", "Gap between opening and closing level; stops chattering.") \
 F(gate_range,"Gate", "Range", 6, 100, 90, 50, "dB", "How far the gate turns the signal down.") \
 T(chug_on,   "Chug", "Chug", 1, "Tightens palm mutes and sharpens the pick before the amp.") \
 F(chug_amt,  "Chug", "Amount", 0, 100, 55, 50, "%", "Overall strength of the module.") \
 F(chug_att,  "Chug", "Attack", 0, 100, 50, 50, "%", "Extra pick attack on each new note.") \
 F(chug_tight,"Chug", "Tight", 0, 100, 55, 50, "%", "Holds back loose low end while it is loudest.") \
 F(chug_low,  "Chug", "Low", -12, 12, 0, 0, "dB", "Low end that reaches the amp.") \
 F(chug_sens, "Chug", "Sensitivity", 0, 100, 50, 50, "%", "How easily pick attacks and palm mutes are detected.") \
 F(chug_freq, "Chug", "Frequency", 400, 4000, 1100, 1200, "Hz", "Centre of the attack and bite range.") \
 T(ld_on,     "Low Dirt", "Low Dirt", 0, "Separate distortion for one band, laid under the amp's input.") \
 F(ld_drive,  "Low Dirt", "Drive", 0, 100, 55, 50, "%", "Gain into the dirt.") \
 F(ld_sat,    "Low Dirt", "Saturation", 0, 100, 45, 50, "%", "From soft tube-like grit to hard gated fuzz.") \
 F(ld_freq,   "Low Dirt", "Frequency", 60, 1500, 180, 300, "Hz", "Band that gets dirty: low for weight, high for scrape.") \
 F(ld_tone,   "Low Dirt", "Tone", 300, 8000, 2200, 1800, "Hz", "Brightness of the dirt.") \
 F(ld_blend,  "Low Dirt", "Blend", 0, 100, 35, 50, "%", "Dirt mixed with the clean path.") \
 F(ld_out,    "Low Dirt", "Output", -24, 12, 0, -6, "dB", "Level of the dirt.") \
 T(pitch_on,  "Pitch", "Pitch", 0, "Polyphonic pitch shifting: drop tuning, octaves and whammy.") \
 F(pitch_tune,"Pitch", "Tune", -12, 12, 0, 0, "st", "Shifts the whole guitar in semitones.") \
 C(pitch_oct, "Pitch", "Octave", 2, "-2|-1|0|+1|+2", "Shifts by whole octaves on top of Tune.") \
 F(pitch_wham,"Pitch", "Whammy", 0, 100, 0, 50, "%", "Pedal position. Automate it or drag it.") \
 F(pitch_rng, "Pitch", "Whammy Range", -24, 24, 12, 0, "st", "Pitch at full pedal travel.") \
 F(pitch_mix, "Pitch", "Blend", 0, 100, 100, 50, "%", "Shifted signal against the original.") \
 T(amp_on,    "Amplifier", "Amplifier", 1, "Five-stage high-gain amplifier.") \
 F(amp_drive, "Amplifier", "Drive", 0, 10, 5.5, 5, "", "Preamp gain between the first and second stage.") \
 F(amp_low,   "Amplifier", "Low", 0, 10, 5, 5, "", "Bass control of the tone stack.") \
 F(amp_mid,   "Amplifier", "Mid", 0, 10, 5.5, 5, "", "Middle control of the tone stack.") \
 F(amp_high,  "Amplifier", "High", 0, 10, 5.5, 5, "", "Treble control of the tone stack.") \
 F(amp_pres,  "Amplifier", "Presence", 0, 10, 5, 5, "", "Opens the power amp's top end by reducing its feedback.") \
 F(amp_out,   "Amplifier", "Output", -24, 12, 0, -6, "dB", "Level of the amplifier.") \
 T(thk_on,    "Thicken", "Thicken", 0, "Adds sub-octave and low-end weight under the amp.") \
 F(thk_sub,   "Thicken", "Sub Octave", 0, 100, 45, 50, "%", "Level of the generated octave below.") \
 F(thk_low,   "Thicken", "Low Boost", 0, 100, 40, 50, "%", "Level of the compressed low band.") \
 F(thk_sat,   "Thicken", "Saturation", 0, 100, 35, 50, "%", "Harmonics that make the lows audible on small speakers.") \
 F(thk_freq,  "Thicken", "Frequency", 50, 300, 130, 130, "Hz", "Top of the range that is thickened.") \
 F(thk_blend, "Thicken", "Blend", 0, 100, 50, 50, "%", "How much of it is added to the amp.") \
 T(par_on,    "Parallel Amp", "Parallel Amp", 0, "Second amplifier with its own cabinet, mixed beside the main one.") \
 F(par_gain,  "Parallel Amp", "Gain", 0, 10, 5, 5, "", "Gain of the second amplifier.") \
 F(par_low,   "Parallel Amp", "Low", 0, 10, 3, 5, "", "Bass of the second amplifier.") \
 F(par_mid,   "Parallel Amp", "Mid", 0, 10, 7, 5, "", "Middle of the second amplifier.") \
 F(par_high,  "Parallel Amp", "High", 0, 10, 5.5, 5, "", "Treble of the second amplifier.") \
 F(par_blend, "Parallel Amp", "Blend", 0, 100, 35, 50, "%", "Balance from the main amp to the parallel amp.") \
 F(par_lc,    "Parallel Amp", "Low Cut", 20, 500, 90, 120, "Hz", "Low cut after the parallel cabinet.") \
 F(par_hc,    "Parallel Amp", "High Cut", 2000, 20000, 9000, 8000, "Hz", "High cut after the parallel cabinet.") \
 F(par_align, "Parallel Amp", "Align", -2, 2, 0, 0, "ms", "Time offset against the main amp. Auto Align sets it for you.") \
 T(par_inv,   "Parallel Amp", "Invert", 0, "Flips the polarity of the parallel amp.") \
 T(cab_on,    "Cabinet", "Cabinet", 1, "Speaker cabinet or your own impulse response.") \
 F(cab_level, "Cabinet", "IR Level", -24, 12, 0, -6, "dB", "Level of the cabinet.") \
 F(cab_lc,    "Cabinet", "Low Cut", 20, 300, 60, 80, "Hz", "Removes rumble after the cabinet.") \
 F(cab_hc,    "Cabinet", "High Cut", 2500, 20000, 11000, 8000, "Hz", "Removes fizz after the cabinet.") \
 F(cab_width, "Cabinet", "Width", 0, 200, 100, 100, "%", "Stereo width. Only affects stereo impulse responses.") \
 T(lofi_on,   "Lo-Fi", "Lo-Fi", 0, "Radio and telephone effect.") \
 C(lofi_mode, "Lo-Fi", "Type", 0, "Radio|Telephone", "Shape of the filter.") \
 F(lofi_freq, "Lo-Fi", "Frequency", 300, 4000, 1100, 1100, "Hz", "Centre of the band that is left.") \
 F(lofi_dist, "Lo-Fi", "Distortion", 0, 100, 35, 50, "%", "Overloads the small speaker.") \
 F(lofi_blend,"Lo-Fi", "Blend", 0, 100, 100, 50, "%", "Effect against the full-range signal.") \
 T(cleanse,   "Global", "Cleanse", 0, "Switches Low Dirt and Thicken off together, and back again.") \
 F(out_gain,  "Output", "Output", -36, 12, 0, -9, "dB", "Final output level.") \
 T(out_limit, "Output", "Limiter", 1, "Keeps the output under 0 dBFS.") \
 T(tuner_on,  "Tuner", "Tuner", 0, "Opens the strobe tuner.") \
 T(tuner_mute,"Tuner", "Mute while tuning", 1, "Silences the output while the tuner is open.") \
 F(tuner_ref, "Tuner", "Reference", 420, 460, 440, 440, "Hz", "Tuning frequency of A4.") \
 C(quality,   "Global", "Oversampling", 1, "4x|8x|16x", "Higher settings reduce aliasing and use more CPU.")

enum Param {
#define F(id, ...) id,
VX_PARAMS (F, F, F)
#undef F
kNumParams };

inline const ParamInfo kParams[] = {
#define F(id, mod, name, lo, hi, def, centre, unit, tip) { #id, mod, name, (float) lo, (float) hi, (float) def, (float) centre, unit, Kind::Float, "", tip },
#define T(id, mod, name, def, tip) { #id, mod, name, 0, 1, def, 0.5f, "", Kind::Toggle, "Off|On", tip },
#define C(id, mod, name, def, ch, tip) { #id, mod, name, 0, 0, def, 0, "", Kind::Choice, ch, tip },
VX_PARAMS (F, T, C)
#undef F
#undef T
#undef C
};
}
