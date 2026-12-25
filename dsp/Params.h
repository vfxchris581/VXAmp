#pragma once
#include "GravewakeParams.h"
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
 T(nam_on,    "NAM", "NAM", 0, "Plays a Neural Amp Modeler capture (A1 or A2) inside the chain.") \
 C(nam_mode,  "NAM", "Use As", 1, "Pedal|Amp|Full rig", "Pedal feeds the VX amp. Amp takes its place and uses the cabinet. Full rig is for captures that already contain a cabinet.") \
 T(nam_match, "NAM", "Match Level", 1, "Feeds the capture the level it was made with and evens out its loudness.") \
 F(nam_in,    "NAM", "Input", -24, 24, 0, 0, "dB", "Level into the capture: more means more gain.") \
 F(nam_out,   "NAM", "Output", -24, 24, 0, 0, "dB", "Level after the capture.") \
 F(nam_blend, "NAM", "Blend", 0, 100, 100, 50, "%", "Capture against the signal it replaces. In Amp mode that is the VX amp, so you can mix both.") \
 T(nam2_on,    "NAM 2", "NAM 2", 0, "Slot 2 for a Neural Amp Modeler capture (A1 or A2). Pedals run in order; amps can be blended with Blend.") \
 C(nam2_mode,  "NAM 2", "Use As", 1, "Pedal|Amp|Full rig", "Pedal feeds the VX amp. Amp takes its place and uses the cabinet. Full rig is for captures that already contain a cabinet.") \
 T(nam2_match, "NAM 2", "Match Level", 1, "Feeds the capture the level it was made with and evens out its loudness.") \
 F(nam2_in,    "NAM 2", "Input", -24, 24, 0, 0, "dB", "Level into the capture: more means more gain.") \
 F(nam2_out,   "NAM 2", "Output", -24, 24, 0, 0, "dB", "Level after the capture.") \
 F(nam2_blend, "NAM 2", "Blend", 0, 100, 100, 50, "%", "Capture against the signal it replaces. In Amp mode that is the VX amp, so you can mix both.") \
 T(nam3_on,    "NAM 3", "NAM 3", 0, "Slot 3 for a Neural Amp Modeler capture (A1 or A2). Pedals run in order; amps can be blended with Blend.") \
 C(nam3_mode,  "NAM 3", "Use As", 1, "Pedal|Amp|Full rig", "Pedal feeds the VX amp. Amp takes its place and uses the cabinet. Full rig is for captures that already contain a cabinet.") \
 T(nam3_match, "NAM 3", "Match Level", 1, "Feeds the capture the level it was made with and evens out its loudness.") \
 F(nam3_in,    "NAM 3", "Input", -24, 24, 0, 0, "dB", "Level into the capture: more means more gain.") \
 F(nam3_out,   "NAM 3", "Output", -24, 24, 0, 0, "dB", "Level after the capture.") \
 F(nam3_blend, "NAM 3", "Blend", 0, 100, 100, 50, "%", "Capture against the signal it replaces. In Amp mode that is the VX amp, so you can mix both.") \
 T(amp_on,    "Amplifier", "Amplifier", 1, "High-gain tube amplifier. Nine models.") \
 C(amp_model, "Amplifier", "Model", 0, "VX Modern|Overlord|Guillotine|Monarch|Tar Pit|Warhead|Black Ice|Colossus|Classic", "Amplifier circuit. Every model has its own gain stages, tone stack and power amp.") \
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
 C(par_model, "Parallel Amp", "Model", 8, "VX Modern|Overlord|Guillotine|Monarch|Tar Pit|Warhead|Black Ice|Colossus|Classic", "Circuit of the second amplifier.") \
 F(par_gain,  "Parallel Amp", "Gain", 0, 10, 5, 5, "", "Gain of the second amplifier.") \
 F(par_low,   "Parallel Amp", "Low", 0, 10, 3, 5, "", "Bass of the second amplifier.") \
 F(par_mid,   "Parallel Amp", "Mid", 0, 10, 7, 5, "", "Middle of the second amplifier.") \
 F(par_high,  "Parallel Amp", "High", 0, 10, 5.5, 5, "", "Treble of the second amplifier.") \
 F(par_blend, "Parallel Amp", "Blend", 0, 100, 35, 50, "%", "Balance from the main amp to the parallel amp.") \
 F(par_lc,    "Parallel Amp", "Low Cut", 20, 500, 90, 120, "Hz", "Low cut after the parallel cabinet.") \
 F(par_hc,    "Parallel Amp", "High Cut", 2000, 20000, 9000, 8000, "Hz", "High cut after the parallel cabinet.") \
 F(par_align, "Parallel Amp", "Align", -2, 2, 0, 0, "ms", "Time offset against the main amp. Auto Align sets it for you.") \
 T(pnam_on,   "Parallel Amp", "NAM Capture", 0, "Uses a NAM capture (A1 or A2) as the parallel amp. Gain, Low, Mid and High belong to the built-in amp and rest meanwhile.") \
 C(pnam_mode, "Parallel Amp", "NAM Is", 0, "Amp|Full rig", "Amp uses the parallel cabinet. Full rig is for captures that already contain one.") \
 F(pnam_in,   "Parallel Amp", "NAM Input", -24, 24, 0, 0, "dB", "Level into the capture: more means more gain.") \
 F(pnam_out,  "Parallel Amp", "NAM Output", -24, 24, 0, 0, "dB", "Level after the capture. Loudness is already matched.") \
 T(par_inv,   "Parallel Amp", "Invert", 0, "Flips the polarity of the parallel amp.") \
 T(cab_on,    "Cabinet", "Cabinet", 1, "Speaker cabinet or your own impulse response.") \
 F(cab_level, "Cabinet", "IR Level", -24, 12, 0, -6, "dB", "Level of the cabinet.") \
 F(cab_lc,    "Cabinet", "Low Cut", 20, 300, 60, 80, "Hz", "Removes rumble after the cabinet.") \
 F(cab_hc,    "Cabinet", "High Cut", 2500, 20000, 11000, 8000, "Hz", "Removes fizz after the cabinet.") \
 F(cab_width, "Cabinet", "Width", 0, 200, 100, 100, "%", "Stereo width. Only affects stereo impulse responses.") \
 T(org_on,    "Organ", "Organ", 0, "Turns your playing into a drawbar organ with a rotating speaker. Chords work.") \
 F(org_b1,    "Organ", "16'", 0, 8, 6, 4, "", "Sub octave.") \
 F(org_b2,    "Organ", "5 1/3'", 0, 8, 4, 4, "", "Fifth above the note.") \
 F(org_b3,    "Organ", "8'", 0, 8, 8, 4, "", "The note you play.") \
 F(org_b4,    "Organ", "4'", 0, 8, 5, 4, "", "One octave up.") \
 F(org_b5,    "Organ", "2 2/3'", 0, 8, 0, 4, "", "Octave and a fifth up.") \
 F(org_b6,    "Organ", "2'", 0, 8, 3, 4, "", "Two octaves up.") \
 F(org_b7,    "Organ", "1 3/5'", 0, 8, 0, 4, "", "Two octaves and a third up.") \
 F(org_b8,    "Organ", "1 1/3'", 0, 8, 0, 4, "", "Two octaves and a fifth up.") \
 F(org_b9,    "Organ", "1'", 0, 8, 2, 4, "", "Three octaves up.") \
 F(org_click, "Organ", "Click", 0, 100, 30, 50, "%", "Key click at the start of each note.") \
 F(org_att,   "Organ", "Attack", 1, 300, 8, 40, "ms", "How fast the organ speaks. Slow settings swell in.") \
 F(org_sus,   "Organ", "Sustain", 0, 100, 65, 50, "%", "Evens out the string's decay so notes hold like keys.") \
 F(org_drive, "Organ", "Drive", 0, 100, 25, 50, "%", "Overdrive of the organ's tube cabinet.") \
 F(org_mix,   "Organ", "Mix", 0, 100, 60, 50, "%", "From guitar only to organ only.") \
 C(org_rot,   "Organ", "Rotary", 1, "Off|Slow|Fast", "Speed of the rotating speaker. It takes a moment to speed up and slow down.") \
 C(org_route, "Organ", "Plays Through", 0, "Own speaker|Guitar amp", "Own speaker keeps the organ clean beside the guitar. Guitar amp feeds it into the amplifier.") \
 T(eq_on,     "EQ", "EQ", 0, "16-band graphic equaliser after the cabinet.") \
 F(eq_b01,   "EQ", "30 Hz", -12, 12, 0, 0, "dB", "Boost or cut around 30 Hz.") \
 F(eq_b02,   "EQ", "45 Hz", -12, 12, 0, 0, "dB", "Boost or cut around 45 Hz.") \
 F(eq_b03,   "EQ", "70 Hz", -12, 12, 0, 0, "dB", "Boost or cut around 70 Hz.") \
 F(eq_b04,   "EQ", "105 Hz", -12, 12, 0, 0, "dB", "Boost or cut around 105 Hz.") \
 F(eq_b05,   "EQ", "160 Hz", -12, 12, 0, 0, "dB", "Boost or cut around 160 Hz.") \
 F(eq_b06,   "EQ", "240 Hz", -12, 12, 0, 0, "dB", "Boost or cut around 240 Hz.") \
 F(eq_b07,   "EQ", "370 Hz", -12, 12, 0, 0, "dB", "Boost or cut around 370 Hz.") \
 F(eq_b08,   "EQ", "560 Hz", -12, 12, 0, 0, "dB", "Boost or cut around 560 Hz.") \
 F(eq_b09,   "EQ", "850 Hz", -12, 12, 0, 0, "dB", "Boost or cut around 850 Hz.") \
 F(eq_b10,   "EQ", "1.3 kHz", -12, 12, 0, 0, "dB", "Boost or cut around 1.3 kHz.") \
 F(eq_b11,   "EQ", "2 kHz", -12, 12, 0, 0, "dB", "Boost or cut around 2 kHz.") \
 F(eq_b12,   "EQ", "3 kHz", -12, 12, 0, 0, "dB", "Boost or cut around 3 kHz.") \
 F(eq_b13,   "EQ", "4.5 kHz", -12, 12, 0, 0, "dB", "Boost or cut around 4.5 kHz.") \
 F(eq_b14,   "EQ", "7 kHz", -12, 12, 0, 0, "dB", "Boost or cut around 7 kHz.") \
 F(eq_b15,   "EQ", "10.5 kHz", -12, 12, 0, 0, "dB", "Boost or cut around 10.5 kHz.") \
 F(eq_b16,   "EQ", "16 kHz", -12, 12, 0, 0, "dB", "Boost or cut around 16 kHz.") \
 F(eq_level, "EQ", "Level", -12, 12, 0, 0, "dB", "Level after the equaliser.") \
 T(lofi_on,   "Lo-Fi", "Lo-Fi", 0, "Radio and telephone effect.") \
 C(lofi_mode, "Lo-Fi", "Type", 0, "Radio|Telephone", "Shape of the filter.") \
 F(lofi_freq, "Lo-Fi", "Frequency", 300, 4000, 1100, 1100, "Hz", "Centre of the band that is left.") \
 F(lofi_dist, "Lo-Fi", "Distortion", 0, 100, 35, 50, "%", "Overloads the small speaker.") \
 F(lofi_blend,"Lo-Fi", "Blend", 0, 100, 100, 50, "%", "Effect against the full-range signal.") \
 T(flt_on,    "Flutter", "Flutter", 0, "Warbling pitch, from worn tape to a shaken whammy bar.") \
 F(flt_depth, "Flutter", "Flutter Depth", 0, 100, 35, 40, "%", "Size of the fast warble, up to one semitone.") \
 F(flt_rate,  "Flutter", "Speed", 2, 20, 6.3, 7, "Hz", "Speed of the fast warble.") \
 F(flt_wow,   "Flutter", "Wow", 0, 100, 30, 50, "%", "Slow pitch drift, like an uneven tape reel.") \
 F(flt_rand,  "Flutter", "Random", 0, 100, 35, 50, "%", "Makes the movement irregular.") \
 F(flt_vol,   "Flutter", "Volume Flutter", 0, 100, 0, 50, "%", "Lets the volume flutter along with the pitch.") \
 F(flt_blend, "Flutter", "Blend", 0, 100, 100, 50, "%", "Flutter against the steady signal.") \
 T(cho_on,    "Chorus", "Chorus", 0, "Stereo chorus with two voices per side.") \
 F(cho_rate,  "Chorus", "Rate", 0.05, 6, 0.6, 0.8, "Hz", "Speed of the movement.") \
 F(cho_depth, "Chorus", "Depth", 0, 100, 45, 50, "%", "Amount of detuning.") \
 F(cho_low,   "Chorus", "Low Keep", 20, 600, 180, 180, "Hz", "Everything below stays dry, so the low end stays tight.") \
 F(cho_tone,  "Chorus", "Tone", 1000, 16000, 8000, 5000, "Hz", "Brightness of the chorus voices.") \
 F(cho_width, "Chorus", "Width", 0, 100, 100, 50, "%", "Spreads the voices left and right.") \
 F(cho_blend, "Chorus", "Blend", 0, 100, 50, 50, "%", "Level of the chorus voices.") \
 T(sht_on,    "Stutter-Shutter", "Stutter-Shutter", 0, "Chops the sound in rhythm, or grabs a slice and repeats it.") \
 F(sht_i1,    "Stutter-Shutter", "1", -24, 24, 0, 0, "st", "Interval played on step 1. Key and Scale keep it in tune.") \
 F(sht_i2,    "Stutter-Shutter", "2", -24, 24, 0, 0, "st", "Interval played on step 2. Key and Scale keep it in tune.") \
 F(sht_i3,    "Stutter-Shutter", "3", -24, 24, 0, 0, "st", "Interval played on step 3. Key and Scale keep it in tune.") \
 F(sht_i4,    "Stutter-Shutter", "4", -24, 24, 0, 0, "st", "Interval played on step 4. Key and Scale keep it in tune.") \
 F(sht_i5,    "Stutter-Shutter", "5", -24, 24, 0, 0, "st", "Interval played on step 5. Key and Scale keep it in tune.") \
 F(sht_i6,    "Stutter-Shutter", "6", -24, 24, 0, 0, "st", "Interval played on step 6. Key and Scale keep it in tune.") \
 F(sht_i7,    "Stutter-Shutter", "7", -24, 24, 0, 0, "st", "Interval played on step 7. Key and Scale keep it in tune.") \
 F(sht_i8,    "Stutter-Shutter", "8", -24, 24, 0, 0, "st", "Interval played on step 8. Key and Scale keep it in tune.") \
 F(sht_steps, "Stutter-Shutter", "Steps", 1, 8, 8, 4, "", "Length of the interval sequence.") \
 F(sht_rate,  "Stutter-Shutter", "Rate", 1, 40, 8, 9, "Hz", "Speed of the shutter when Tempo Sync is off.") \
 F(sht_open,  "Stutter-Shutter", "Open", 5, 100, 50, 50, "%", "How long the shutter stays open in each step.") \
 F(sht_edge,  "Stutter-Shutter", "Smooth", 0.3, 40, 2, 5, "ms", "Softens the edges, from hard chop to tremolo.") \
 F(sht_depth, "Stutter-Shutter", "Depth", 0, 100, 100, 50, "%", "How far the shutter closes.") \
 F(sht_mix,   "Stutter-Shutter", "Mix", 0, 100, 100, 50, "%", "0% is your original amp signal, 100% only the stutter. In between you hear both.") \
 F(sht_rep,   "Stutter-Shutter", "Repeats", 2, 16, 4, 5, "", "Repeat mode: how often a slice plays before a new one is grabbed.") \
 C(sht_mode,  "Stutter-Shutter", "Mode", 0, "Chop|Repeat", "Chop cuts the live sound. Repeat grabs a slice and stutters it.") \
 T(sht_sync,  "Stutter-Shutter", "Tempo Sync", 1, "Locks the shutter to the tempo of the host or the metronome.") \
 C(sht_div,   "Stutter-Shutter", "Note", 3, "1/4|1/8|1/8T|1/16|1/16T|1/32|1/64", "Length of one step with Tempo Sync.") \
 C(sht_pat,   "Stutter-Shutter", "Pattern", 0, "Steady|Gallop|Offbeat|Three-Three-Two|Syncopated|Breakdown", "Which steps open.") \
 C(sht_key,   "Stutter-Shutter", "Key", 4, "C|C#|D|D#|E|F|F#|G|G#|A|A#|B", "Key the intervals stay in.") \
 C(sht_scale, "Stutter-Shutter", "Scale", 0, "Chromatic|Major|Minor|Harmonic Minor|Phrygian|Phrygian Dominant|Locrian|Dorian|Minor Pentatonic|Diminished", "Chromatic plays the exact intervals. A scale moves them to the nearest note in key, following what you play.") \
 T(dly_on,    "Delay", "Delay", 0, "Studio delay with six characters. Repeats ring out when you switch it off.") \
 C(dly_mode,  "Delay", "Mode", 0, "Digital|Tape|Analog|Mod|Reverse|Dual", "Character of the repeats.") \
 T(dly_sync,  "Delay", "Tempo Sync", 0, "Takes the time from the host tempo and the note value.") \
 C(dly_div,   "Delay", "Note", 5, "1/1|1/2|1/4.|1/4|1/4T|1/8.|1/8|1/8T|1/16", "Note length used with Tempo Sync.") \
 T(dly_ping,  "Delay", "Ping-Pong", 0, "Repeats jump between left and right.") \
 F(dly_time,  "Delay", "Time", 20, 2000, 400, 400, "ms", "Time between repeats, when Tempo Sync is off.") \
 F(dly_fb,    "Delay", "Feedback", 0, 98, 35, 50, "%", "How many repeats you hear.") \
 F(dly_mix,   "Delay", "Mix", 0, 100, 25, 30, "%", "Level of the repeats.") \
 F(dly_duck,  "Delay", "Duck", 0, 100, 30, 50, "%", "Turns the repeats down while you play.") \
 F(dly_lc,    "Delay", "Low Cut", 20, 1000, 150, 150, "Hz", "Removes lows from the repeats.") \
 F(dly_hc,    "Delay", "High Cut", 800, 20000, 7000, 5000, "Hz", "Removes highs from the repeats.") \
 F(dly_diff,  "Delay", "Diffusion", 0, 100, 0, 50, "%", "Smears the repeats towards a reverb.") \
 F(dly_mdep,  "Delay", "Mod Depth", 0, 100, 15, 50, "%", "Pitch movement of the repeats.") \
 F(dly_mrate, "Delay", "Mod Rate", 0.05, 10, 0.6, 1, "Hz", "Speed of that movement.") \
 T(rvb_on,    "Reverb", "Reverb", 0, "Studio reverb with six spaces. The tail rings out when you switch it off.") \
 C(rvb_prog,  "Reverb", "Space", 3, "Ambience|Room|Chamber|Hall|Plate|Cathedral", "Type of space.") \
 F(rvb_decay, "Reverb", "Decay", 0.2, 15, 2, 2, "s", "Time the tail takes to fade away.") \
 F(rvb_pre,   "Reverb", "Pre-Delay", 0, 200, 20, 40, "ms", "Gap before the reverb starts.") \
 F(rvb_size,  "Reverb", "Size", 0, 100, 65, 50, "%", "Size of the space.") \
 F(rvb_mix,   "Reverb", "Mix", 0, 100, 20, 30, "%", "Level of the reverb.") \
 F(rvb_early, "Reverb", "Early", 0, 100, 50, 50, "%", "Level of the first reflections.") \
 F(rvb_diff,  "Reverb", "Diffusion", 0, 100, 75, 50, "%", "Density of the tail.") \
 F(rvb_mod,   "Reverb", "Movement", 0, 100, 35, 50, "%", "Gentle motion inside the tail.") \
 F(rvb_lowrt, "Reverb", "Low Decay", 0.5, 2, 0.8, 1, "x", "Decay of the lows compared with the mids.") \
 F(rvb_hirt,  "Reverb", "High Decay", 0.1, 1, 0.5, 0.45, "x", "Decay of the highs compared with the mids.") \
 F(rvb_lc,    "Reverb", "Low Cut", 20, 1000, 180, 180, "Hz", "Removes lows from the reverb.") \
 F(rvb_hc,    "Reverb", "High Cut", 1000, 20000, 7500, 5000, "Hz", "Removes highs from the reverb.") \
 F(rvb_width, "Reverb", "Width", 0, 150, 100, 75, "%", "Stereo width of the reverb.") \
 T(cleanse,   "Global", "Cleanse", 0, "Switches Low Dirt and Thicken off together, and back again.") \
 F(out_gain,  "Output", "Output", -36, 12, 0, -9, "dB", "Final output level.") \
 T(out_limit, "Output", "Limiter", 1, "Keeps the output under 0 dBFS.") \
 T(tuner_on,  "Tuner", "Tuner", 0, "Opens the strobe tuner.") \
 T(tuner_mute,"Tuner", "Mute while tuning", 1, "Silences the output while the tuner is open.") \
 F(tuner_ref, "Tuner", "Reference", 420, 460, 440, 440, "Hz", "Tuning frequency of A4.") \
 C(tuner_view,"Tuner", "Display", 0, "Strobe|Needle|Meter", "Strobe for precision, Needle like a standard tuner, Meter like a pedal tuner.") \
 T(met_on,    "Metronome", "Metronome", 0, "Starts and stops the click. It is never printed into a bounce.") \
 F(met_bpm,   "Metronome", "Tempo", 30, 300, 120, 130, "BPM", "Tempo when it doesn't follow the host. Tempo Sync in the delay uses it too.") \
 T(met_sync,  "Metronome", "Follow Host", 1, "Uses the tempo and position of your DAW while it plays.") \
 C(met_beats, "Metronome", "Beats", 3, "1|2|3|4|5|6|7|8|9|10|11|12", "Beats in a bar.") \
 C(met_sub,   "Metronome", "Clicks", 0, "1/4|1/8|Triplets|1/16", "Clicks between the beats.") \
 C(met_sound, "Metronome", "Sound", 0, "Click|Wood|Beep", "Sound of the click.") \
 T(met_accent,"Metronome", "Accent", 1, "Marks the first beat of the bar.") \
 F(met_vol,   "Metronome", "Volume", 0, 100, 70, 50, "%", "Level of the click.") \
 C(quality,   "Global", "Oversampling", 1, "4x|8x|16x", "Higher settings reduce aliasing and use more CPU.") \
 C(rvb_type,  "Reverb", "Engine", 0, "Studio|Gravewake", "Studio is the original reverb. Gravewake adds twelve more, from rooms and springs to shimmer and frozen clouds.") \
 VX_GRAVEWAKE_PARAMS(F, T, C)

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
