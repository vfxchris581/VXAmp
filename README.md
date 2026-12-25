# VXAmp

A modern high-gain guitar amplifier for low-tuned metal. Standalone app, VST3 and Audio Unit for macOS and Windows.

VXAmp is an independent project with its own code, circuits, presets and cabinets. It is not affiliated with Odeholm Audio or any other manufacturer, and it comes with no captured gear or third-party impulse responses.

## Signal chain

Input → DI Match → Auto Input → Gate → Chug → Low Dirt → Pitch → NAM → NAM 2 → NAM 3 → Amplifier → Thicken → Parallel Amp → Cabinet → Organ → EQ → Lo-Fi → Flutter → Chorus → Stutter-Shutter → Delay → Reverb → Output

This is the standard order. Everything from Gate to Reverb can be dragged to any other place, amplifier and cabinet included; right-click a module to nudge it or to restore the standard order. Presets, A/B and sessions store the order. The two amps, Thicken and full-rig captures stay time-aligned wherever things are moved. Chug, Low Dirt, Pitch, NAM and the amps work in mono, so stereo effects in front of them are summed; the cabinet keeps stereo.

| Module | How it works |
|---|---|
| DI Match | Measures six seconds of your playing in 16 bands and corrects it towards a target curve. The targets were drawn for this project; they aren't measurements of real guitars. |
| Auto Input | Peak and RMS detection, slow upward and fast downward gain, dead band, soft clip guard. |
| Gate | Hysteresis, hold, range, and faster closing when a string is hand-stopped. |
| Chug | Onset and palm-mute detection drive low-end compression and pick emphasis. |
| Low Dirt | Band-limited distortion mixed with the clean path at 4x oversampling. |
| Pitch | Time-domain polyphonic shifter. Splices are placed by correlation and re-synchronised on pick attacks. |
| NAM, NAM 2, NAM 3 | Each plays a Neural Amp Modeler capture (A1 or A2) with the official engine, as a pedal, as the amp, or as a full rig. Pedals run in series; amps can be blended. Matches levels and converts sample rates. |
| Amplifier | Nine models: VX Modern, Overlord, Guillotine, Monarch, Tar Pit, Warhead, Black Ice, Colossus and Classic, each with its own component values. Three to five triode stages solved from tube equations and component values, with grid conduction, cathode dynamics and cold clippers; follower, passive tone stack; push-pull power stage with supply sag, feedback and speaker load. |
| Thicken | Sub-octave divider and compressed, saturated lows. |
| Parallel Amp | A second amplifier with the same choice of models, or its own NAM capture, with its own cabinet, filters, offset, polarity and automatic alignment. |
| Cabinet | Zero-latency partitioned convolution; mono and stereo WAV, AIFF and FLAC; any sample rate. |
| Organ | A bank of 56 complex filters follows every partial and multiplies its phase, which plays nine drawbars from chords without pitch tracking. Key click, tube drive and a two-rotor rotating speaker. |
| EQ | 16 bands from 30 Hz to 16 kHz, +/-12 dB; bit-exact when flat. |
| Lo-Fi | Radio and telephone bands with distortion. |
| Flutter | Pitch flutter up to a semitone, slow wow, random movement and volume flutter. |
| Chorus | Two voices per side; the low end stays dry and centred. |
| Stutter-Shutter | Rhythmic chopping or slice repeats, locked to tempo, with an 8-step interval sequence that follows the played note and stays in the chosen key and scale. Mix blends it with the untouched signal. |
| Delay | Six modes (digital, tape, analog, mod, reverse, dual), tempo sync, ping-pong, ducking, diffusion. |
| Reverb | Two engines. *Studio* is a 16-line feedback delay network with six spaces and separate low and high decay. *Gravewake* adds twelve reverbs with a structure of their own (Room, Hall, Plate, Spring, Swell, Bloom, Cloud, Chorale, Shimmer, Magneto, Nonlinear, Reflections), 315 reverb presets, Freeze and Infinite. |

The tuner has strobe, needle and meter displays. The metronome has beats, subdivisions, sounds and tap tempo, and follows the host.

Delay, reverb, graphic EQ, delay lines, filters and resampler (`dsp/fx`) come from the author's Nam KNoB project. Gravewake (`dsp/gravewake`) comes from the author's reverb plugin of that name (repository `Bigsky`); `tools/gen_gravewake_params.py` explains how to update it.

The ten factory cabinets are calculated from a speaker and room model (`dsp/FactoryCabs.h`).

## Foot controllers

Press MIDI, choose *Assign a control*, and move the pedal or press the switch; or right-click any knob, switch or module. Control Change, notes and Program Change are supported, with switch, hold and pedal behaviour and an adjustable range. Assignments are stored for all new instances and inside each session.

The app listens to every connected controller. In a DAW, VST3 receives MIDI from the host if the host sends MIDI to effects. For hosts that don't, and for the Audio Unit, select the controller on the MIDI page and VXAmp opens it directly. On Windows a controller can usually be opened by only one program at a time.

## Performance

Total delay is 11 samples at 48 kHz. Pitch adds 3 ms when shifting down and 14 ms when shifting up, Flutter adds 5.5 ms, and a NAM capture adds a few milliseconds only when the session doesn't run at the capture's sample rate; the host is told about all of it. When shifting up, the true delay moves a few milliseconds around that figure. The audio callback doesn't allocate, lock or touch the disk. Live playing uses 8x oversampling by default; bounces use 16x.

## Building

CMake 3.22+ and a C++20 compiler. JUCE 8.0.12 and NeuralAmpModelerCore 0.6.2 are downloaded automatically.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release
    ctest --test-dir build -C Release --output-on-failure

`dsp/` is the engine; only `NamFile.cpp` has dependencies. `plugin/` is the JUCE plugin and interface. `tests/engine_tests.cpp` measures every module and checks that every parameter changes the audio; `tests/plugin_tests.cpp` covers presets, impulse responses, session state and the interface.

## Compatibility

Intel builds need macOS 10.15 or newer and Apple Silicon builds macOS 11 or newer, so every Mac from 2015 on is covered. Windows 10 and 11, 64-bit. GitHub Actions builds and validates on Intel and Apple Silicon Macs and on Windows Server 2022 and 2025, the server editions of Windows 10 and 11's generation.

## Licences

JUCE is used under its AGPLv3 / commercial dual licence: distributing VXAmp as closed source requires a JUCE licence. NeuralAmpModelerCore and nlohmann/json are under the MIT licence, Eigen under MPL 2.0. The Barlow typeface is under the SIL Open Font License (`plugin/fonts/OFL.txt`).
