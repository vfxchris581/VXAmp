// The single source of truth for every parameter in the product.
// The DSP engine, plugin host parameters, GUI, presets, tests and docs are all driven from this table.
#pragma once
#include <cstdint>
#include <string>

namespace gw {

enum EngineType { Room, Hall, Plate, Spring, Swell, Bloom, Cloud, Chorale, Shimmer, Magneto, Nonlinear, Reflections, kNumEngines };

enum class PType : uint8_t { Float, Choice, Bool };
enum class Section : uint8_t { Main, Engine, Space, Tone, Mod, Filter, Dynamics, Routing, Hold, Hidden };

constexpr uint32_t bit (EngineType e) { return 1u << (int) e; }
constexpr uint32_t kAll = 0xfff;
constexpr uint32_t kFdn = bit(Room)|bit(Hall)|bit(Plate)|bit(Swell)|bit(Bloom)|bit(Cloud)|bit(Chorale)|bit(Shimmer);
constexpr uint32_t kTank = kFdn | bit(Reflections);
constexpr uint32_t kDiff = bit(Room)|bit(Hall)|bit(Plate)|bit(Swell)|bit(Bloom)|bit(Cloud)|bit(Chorale)|bit(Shimmer);

// id, key, name, min, max, default, skew-midpoint (0 = linear), unit, type, engine mask, section, choices
#define GW_PARAMS(X) \
 X(Engine,"engine","Reverb Type",0,11,1,0,"",Choice,kAll,Main,"Room|Hall|Plate|Spring|Swell|Bloom|Cloud|Chorale|Shimmer|Magneto|Nonlinear|Reflections") \
 X(Decay,"decay","Decay",0,1,0.5f,0,"",Float,kAll,Main,"") \
 X(PreDelay,"predelay","Pre-Delay",0,1000,20,120,"ms",Float,kAll,Main,"") \
 X(Mix,"mix","Mix",0,100,35,0,"%",Float,kAll,Main,"") \
 X(Tone,"tone","Tone",-100,100,0,0,"%",Float,kAll,Main,"") \
 X(Mod,"mod","Modulation",0,100,30,0,"%",Float,kAll,Main,"") \
 X(Param1,"param1","Parameter 1",0,1,0.5f,0,"",Float,kAll,Main,"") \
 X(Param2,"param2","Parameter 2",0,1,0.5f,0,"",Float,kAll,Main,"") \
 X(InputLevel,"input","Input Level",-24,12,0,0,"dB",Float,kAll,Main,"") \
 X(OutputLevel,"output","Output Level",-24,12,0,0,"dB",Float,kAll,Main,"") \
 X(Width,"width","Stereo Width",0,200,100,0,"%",Float,kAll,Main,"") \
 X(LowFreq,"low","Low Frequency",-12,12,0,0,"dB",Float,kAll,Main,"") \
 X(HighFreq,"high","High Frequency",-12,12,0,0,"dB",Float,kAll,Main,"") \
 X(Freeze,"freeze","Freeze",0,1,0,0,"",Bool,kAll,Hold,"") \
 X(Infinite,"infinite","Infinite Sustain",0,1,0,0,"",Bool,kAll,Hold,"") \
 X(HoldRelease,"hold_release","Hold Release",0.05f,8,1,1,"s",Float,kAll,Hold,"") \
 X(Bypass,"bypass","Bypass",0,1,0,0,"",Bool,kAll,Hidden,"") \
 X(Tap,"tap","Tap Tempo",0,1,0,0,"",Bool,kAll,Hidden,"") \
 X(TapeSync,"tape_sync","Tape Sync",0,8,0,0,"",Choice,bit(Magneto),Engine,"Off|1/16|1/8T|1/8|1/8D|1/4|1/4D|1/2|1/1") \
 X(PreSync,"pre_sync","Pre-Delay Sync",0,8,0,0,"",Choice,kAll,Space,"Off|1/64|1/32|1/16T|1/16|1/8T|1/8|1/8D|1/4") \
 X(DryMode,"dry_mode","Mix Mode",0,2,0,0,"",Choice,kAll,Routing,"Insert|Parallel|Kill Dry") \
 X(InputMode,"input_mode","Input",0,3,0,0,"",Choice,kAll,Routing,"Stereo|Mono Sum|Left Only|Right Only") \
 X(Balance,"balance","Stereo Balance",-100,100,0,0,"%",Float,kAll,Routing,"") \
 X(Protect,"protect","Peak Protection",0,1,1,0,"",Bool,kAll,Routing,"") \
 X(Spill,"spill","Spillover",0,1,1,0,"",Bool,kAll,Routing,"") \
 X(SpillTime,"spill_time","Spillover Time",0.1f,30,8,5,"s",Float,kAll,Routing,"") \
 X(Persist,"persist","Persist On Bypass",0,1,1,0,"",Bool,kAll,Routing,"") \
 X(CabType,"cab","Cabinet Filter",0,4,0,0,"",Choice,kAll,Routing,"Off|1x12 Open|2x12 Combo|4x12 Closed|4x12 Modern") \
 X(CabRoute,"cab_route","Cabinet Path",0,1,0,0,"",Choice,kAll,Routing,"Reverb Only|Dry + Reverb") \
 X(Guitar,"guitar","Guitar Voicing",0,3,0,0,"",Choice,kAll,Filter,"Off|Clean|High Gain|Extended Range") \
 X(InLowCut,"in_lowcut","Input Low Cut",20,1000,60,180,"Hz",Float,kAll,Filter,"") \
 X(InHighCut,"in_highcut","Input High Cut",1000,20000,16000,6000,"Hz",Float,kAll,Filter,"") \
 X(OutLowCut,"out_lowcut","Output Low Cut",20,1000,20,180,"Hz",Float,kAll,Filter,"") \
 X(OutHighCut,"out_highcut","Output High Cut",1000,20000,20000,6000,"Hz",Float,kAll,Filter,"") \
 X(Drive,"drive","Reverb Saturation",0,100,0,0,"%",Float,kAll,Dynamics,"") \
 X(Duck,"duck","Reverb Envelope (Duck)",0,100,0,0,"%",Float,kAll,Dynamics,"") \
 X(DuckRelease,"duck_release","Envelope Release",30,2000,300,300,"ms",Float,kAll,Dynamics,"") \
 X(PreMod,"pre_mod","Pre-Delay Mod Depth",0,100,0,0,"%",Float,kAll,Mod,"") \
 X(PreModRate,"pre_mod_rate","Pre-Delay Mod Rate",0.05f,5,0.5f,0.7f,"Hz",Float,kAll,Mod,"") \
 X(ModRate,"mod_rate","Modulation Rate",0.05f,8,0.7f,1,"Hz",Float,kAll&~bit(Magneto),Mod,"") \
 X(Diffusion,"diffusion","Diffusion",0,100,70,0,"%",Float,kDiff,Space,"") \
 X(Density,"density","Density",0,100,70,0,"%",Float,bit(Room)|bit(Hall)|bit(Nonlinear)|bit(Reflections),Space,"") \
 X(EarlyLevel,"early","Early Reflections",0,100,60,0,"%",Float,bit(Room)|bit(Hall)|bit(Reflections),Space,"") \
 X(LateLevel,"late","Late Reverb",0,100,80,0,"%",Float,bit(Room)|bit(Hall)|bit(Reflections),Space,"") \
 X(LowDecay,"low_decay","Low Decay",0.2f,2,1,0,"x",Float,kTank,Tone,"") \
 X(HighDecay,"high_decay","High Decay",0.05f,1,0.4f,0,"x",Float,kTank,Tone,"") \
 X(LowXover,"low_xover","Low Crossover",60,800,220,220,"Hz",Float,kTank,Tone,"") \
 X(Damping,"damping","Damping Frequency",800,16000,5000,4500,"Hz",Float,kTank|bit(Spring)|bit(Nonlinear),Tone,"") \
 X(RoomType,"room_type","Room Type",0,3,1,0,"",Choice,bit(Room),Engine,"Booth|Studio|Live Room|Club") \
 X(HallType,"hall_type","Hall Type",0,2,0,0,"",Choice,bit(Hall),Engine,"Concert|Arena|Cathedral") \
 X(PlateReso,"plate_reso","Plate Resonance",0,100,25,0,"%",Float,bit(Plate),Engine,"") \
 X(SpringCount,"spring_count","Springs",0,2,2,0,"",Choice,bit(Spring),Engine,"1 Spring|2 Springs|3 Springs") \
 X(SpringColor,"spring_color","Spring Color",0,100,50,0,"%",Float,bit(Spring),Engine,"") \
 X(SpringReso,"spring_reso","Mechanical Resonance",0,100,35,0,"%",Float,bit(Spring),Engine,"") \
 X(SpringDrip,"spring_drip","Drip",0,100,45,0,"%",Float,bit(Spring),Engine,"") \
 X(SwellMode,"swell_mode","Swell Path",0,1,0,0,"",Choice,bit(Swell),Engine,"Reverb Only|Dry + Reverb") \
 X(SwellCurve,"swell_curve","Envelope Curve",0.3f,4,1.5f,1.5f,"",Float,bit(Swell),Engine,"") \
 X(SwellFall,"swell_fall","Envelope Fall",0.02f,4,0.4f,0.5f,"s",Float,bit(Swell),Engine,"") \
 X(Motion,"motion","Stereo Movement",0,100,30,0,"%",Float,bit(Swell)|bit(Cloud)|bit(Chorale)|bit(Magneto),Engine,"") \
 X(BloomInt,"bloom_intensity","Bloom Intensity",0,100,70,0,"%",Float,bit(Bloom),Engine,"") \
 X(CloudShift,"cloud_shift","Frequency Shift",-200,200,3,0,"Hz",Float,bit(Cloud),Engine,"") \
 X(CloudShiftMix,"cloud_shift_mix","Shift Amount",0,100,0,0,"%",Float,bit(Cloud),Engine,"") \
 X(CloudPitch,"cloud_pitch","Grain Pitch",0,5,4,0,"",Choice,bit(Cloud),Engine,"-12|-5|+5|+7|+12|+/-12") \
 X(CloudPitchMix,"cloud_pitch_mix","Pitched Grains",0,100,15,0,"%",Float,bit(Cloud),Engine,"") \
 X(CloudSpray,"cloud_spray","Grain Spray",10,1500,250,250,"ms",Float,bit(Cloud),Engine,"") \
 X(ChorVoices,"chorale_voices","Voices",2,8,6,0,"",Float,bit(Chorale),Engine,"") \
 X(ChorInterval,"chorale_interval","Choir Register",0,4,0,0,"",Choice,bit(Chorale),Engine,"Unison|+ Octave|- Octave|+ Fifth|Oct Up/Down") \
 X(ChorRegMix,"chorale_reg_mix","Register Mix",0,100,40,0,"%",Float,bit(Chorale),Engine,"") \
 X(ChorShift,"chorale_shift","Voice Character",-6,6,0,0,"st",Float,bit(Chorale),Engine,"") \
 X(ShimVoice1,"shimmer_v1","Voice 1",0,8,5,0,"",Choice,bit(Shimmer),Engine,"-24|-12|-5|+5|+7|+12|+19|+24|Off") \
 X(ShimVoice2,"shimmer_v2","Voice 2",0,8,4,0,"",Choice,bit(Shimmer),Engine,"-24|-12|-5|+5|+7|+12|+19|+24|Off") \
 X(ShimBlend,"shimmer_blend","Voice 2 Level",0,100,35,0,"%",Float,bit(Shimmer),Engine,"") \
 X(ShimDetune,"shimmer_detune","Voice Detune",0,30,6,0,"ct",Float,bit(Shimmer),Engine,"") \
 X(ShimSpread,"shimmer_spread","Pitch Spread",0,100,70,0,"%",Float,bit(Shimmer),Engine,"") \
 X(ShimTone,"shimmer_tone","Pitch Tone",800,16000,7000,5000,"Hz",Float,bit(Shimmer),Engine,"") \
 X(TapeHeads,"tape_heads","Heads",0,3,2,0,"",Choice,bit(Magneto),Engine,"1 Head|2 Heads|3 Heads|4 Heads") \
 X(TapeSpacing,"tape_spacing","Head Spacing",0,4,0,0,"",Choice,bit(Magneto),Engine,"Even|Triplet|Dotted|Golden|Clustered") \
 X(TapeSat,"tape_sat","Tape Saturation",0,100,30,0,"%",Float,bit(Magneto),Engine,"") \
 X(TapeWow,"tape_wow","Wow",0,100,30,0,"%",Float,bit(Magneto),Engine,"") \
 X(TapeFlutter,"tape_flutter","Flutter",0,100,20,0,"%",Float,bit(Magneto),Engine,"") \
 X(TapeLow,"tape_low","Tape Low Cut",20,600,70,150,"Hz",Float,bit(Magneto),Engine,"") \
 X(TapeHigh,"tape_high","Tape High Cut",1000,16000,5500,4500,"Hz",Float,bit(Magneto),Engine,"") \
 X(NlShape,"nl_shape","Shape",0,4,0,0,"",Choice,bit(Nonlinear),Engine,"Gate|Reverse|Ramp|Swoosh|Pulse") \
 X(NlFeedback,"nl_feedback","Feedback",0,100,0,0,"%",Float,bit(Nonlinear),Engine,"") \
 X(NlSweep,"nl_sweep","Tone Sweep",-100,100,0,0,"%",Float,bit(Nonlinear),Engine,"") \
 X(ReflShape,"refl_shape","Room Geometry",0,4,1,0,"",Choice,bit(Reflections),Engine,"Cube|Studio|Shoebox Hall|Corridor|Low Ceiling") \
 X(ReflMaterial,"refl_material","Material",0,5,1,0,"",Choice,bit(Reflections),Engine,"Concrete|Wood|Brick|Glass|Drywall|Curtain") \
 X(ReflAngle,"refl_angle","Source Angle",-90,90,0,0,"deg",Float,bit(Reflections),Engine,"") \
 X(ReflListener,"refl_listener","Listener Position",0,100,60,0,"%",Float,bit(Reflections),Engine,"") \
 X(ReflSpatial,"refl_spatial","Head Shadow",0,100,60,0,"%",Float,bit(Reflections),Engine,"")

namespace P {
enum Id : int {
#define X(id, ...) id,
    GW_PARAMS (X)
#undef X
    Count
};
}
constexpr int kNumParams = P::Count;

struct ParamDef {
    const char* key; const char* name;
    float min, max, def, mid;
    const char* unit; PType type; uint32_t engines; Section section; const char* choices;
};
const ParamDef& paramDef (int id);
int paramIndex (const std::string& key);               // -1 when unknown

// Decay, Parameter 1 and Parameter 2 are macro knobs whose meaning and range belong to the engine.
struct MacroDef { const char* name; float min, max; bool log; const char* unit; int decimals; };
struct EngineInfo { const char* name; const char* blurb; MacroDef decay, p1, p2; bool nativeHold; };
const EngineInfo& engineInfo (int engine);
const MacroDef* macroFor (int engine, int param);      // nullptr when not a macro
float macroValue (const MacroDef&, float norm);
float macroNorm  (const MacroDef&, float value);
std::string formatParam (int engine, int param, float value);
bool parseParam (int engine, int param, const std::string& text, float& value);
std::string paramName (int engine, int param);
std::string choiceName (int param, int index);
int numChoices (int param);
inline bool relevant (int engine, int param) { return (paramDef (param).engines >> engine) & 1u; }

} // namespace gw
