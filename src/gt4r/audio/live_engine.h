#pragma once

// A live engine sound: the engine and exhaust of one car of a race made sample by sample as the car is driven
// (engine_synth/), in place of the car's two "ENGN" banks (docs/formats/sound.md "A live engine sound").
//
// A mod gives a car one with a text file under the car's own label, sound/live/<label>/<muffler>, or beside its
// exhaust's bank: sound/<variant>_live/<id> for sound/<variant>/<id>. The file describes the engine (its cylinders, size, valves, chargers), how it is heard,
// and the exhaust as built. A car without the file plays its banks.
//
// The race's first car alone (the player's) takes one. The game's step gives it the engine's revs, throttle and
// fuel cut and the levels of the two places it is heard from: the exhaust's, and the engine's for the intake's and
// the chargers' own sounds. The sound itself is made on the audio thread (live_engine_output.h).

#include "audio/spu_reverb.h"
#include "gt4r/audio/engine_synth/engine_voice.h"
#include "gt4r/audio/engine_synth/gas_player.h"
#include "formats/sound/engn.h"
#include "gt4r/base/types.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gt4r::audio {

struct CarSoundState;

// A live engine sound as its file gives it. volume: its level against a bank's samples at full scale.
struct LiveEngineSpec {
    engine_synth::Layout layout;
    engine_synth::Build build;
    engine_synth::Sound sound;
    engine_synth::PipeSpec pipe;
    std::vector<engine_synth::NoteEdit> edits;
    double volume = 1;
    // The parts of the full engine, when the file has them (its "gas_" lines), its level as `volume` and `level` are, and
    // its intake's beside its exhaust's.
    std::optional<engine_synth::EngineParts> gas;
    double gas_volume = 1, gas_level = 0, gas_intake = 0;
    // How loud the sound is by itself at `level_rpm` with the throttle open (rms, of full scale), for the game to bring
    // it to the loudness of the car's own banks there (matched()). 0: `volume` is all.
    double level = 0, level_rpm = 0;
    // How far a car whose own banks are quiet is brought up to kLoudBank: 0 not at all, 1 all the way (matched()).
    double raise = 0;
    // The game's own wind (in the car, its rush too), gear whine and tires around this car, and the course's ambience,
    // 0 .. 1 of what they are.
    double wind = 1, gear_whine = 1, tires = 1, course = 1;
};

// Reads a live engine sound's file: a first line "live engine sound 1" (2: a rotary's), then lines of "name = value" ('#' starts a
// comment; names it does not know are passed over). None, with `why` set, when the text is not one or does not
// describe an engine.
std::optional<LiveEngineSpec> parse_live_engine(std::string_view text, std::string* why = nullptr);

// A live engine sound for a turbine kit other than the one its file describes. sold, fitted: the boost caps of the
// car's kit as sold and of the one it carries (tenths, CarSoundFiles::boost; 0: no turbo).
//  Both turbos: the file's boost goes by fitted / sold, and each turbo's size with the air it then moves.
//  A turbo fitted to an engine sold without one: one turbo at the fitted cap (as bar), its size from the engine's;
//  on a lift its charge is let out by a valve, unless the file says otherwise by naming the flutter.
//  The same cap, or no turbo fitted: the file as it is.
// The full engine has no turbo: with another kit it is left out.
LiveEngineSpec with_turbine_kit(LiveEngineSpec spec, int sold, int fitted);

// The file of the live engine sound beside an exhaust's bank: "sound/normal0/00123" gives
// "sound/normal0_live/00123". Empty for a path with no folder.
std::string live_engine_file(const std::string& exhaust_bank);

// The files of a car's live engine sound by its label, the one for its muffler (0 .. 3) first, then the car's as sold.
// None for a label that is not one (letters, digits, '_' and '-').
std::vector<std::string> live_engine_files(const std::string& label, int muffler);

// A bank's loudness at some revs, as recorded: each layer's rms by its volume, of full scale, and between two layers
// along the line from one to the other (revs and loudness both by their logarithms). 0 for a bank with no layers.
double bank_loudness(const gt3r::sound::EngineBank& bank, double rpm);
// The sound at the loudness of the car's two banks together, when its file says how loud it is by itself (level).
// With `raise`, a loudness under kLoudBank (rms, of full scale: a loud car's two banks) comes nearer to it, by that share
// of the way in decibels; the order of the cars stays, and one at or over it stays as it is.
inline constexpr double kLoudBank = 0.25;
LiveEngineSpec matched(LiveEngineSpec spec, const gt3r::sound::EngineBank* engine, const gt3r::sound::EngineBank* exhaust);

// What the engine is doing, from what a car's sounds follow: the revs (both ends of the block the same), the
// throttle heard, the throttle as the engine has it (what holds the idle with the clutch open and the pedal
// released), and the fuel, cut at the rev limit, through a gear change and on the overrun.
engine_synth::Running live_running(const CarSoundState& car);
// The same for the full engine, whose throttle plate stays where the pedal has it through a cut of the fuel.
engine_synth::GasPlayer::Drive live_drive(const CarSoundState& car);

// The player's own levels of a live engine sound, over the ones in its file: the whole in decibels, its parts as shares
// of what they are there.
struct LiveMix {
    float decibels = 0;
    float exhaust = 1, intake = 1; // (the intake's pulses and its air's noise together)
    float suction = 1;             // the air's noise alone
    float turbo = 1;               // the whistle, and the charge let go
    float blower = 1;              // a supercharger's whine
    engine_synth::GasDetail gas = engine_synth::GasDetail::Off; // the full engine, for a car whose file has its parts
    bool operator==(const LiveMix&) const = default;
};
engine_synth::Sound mixed(engine_synth::Sound sound, const LiveMix& mix);

class LiveEngine {
public:
    static constexpr int kRate = 48000;

    // in_step: nothing is made ahead on another thread (a recorded video takes the sound a frame at a time).
    explicit LiveEngine(const LiveEngineSpec& spec, bool in_step = false);

    // Each side's level of the two places the engine is heard from (negative: that side inverted).
    struct Levels {
        float exhaust_left = 0, exhaust_right = 0, engine_left = 0, engine_right = 0;
    };
    // One step of the game. doppler: the car's Doppler factor from the camera (1: none; held to a half .. 2): the
    // sound is heard that much higher. Any thread.
    void set(const engine_synth::Running& running, const Levels& levels, float doppler = 1.0f);
    // The same step for the full engine, before set().
    void drive(const engine_synth::GasPlayer::Drive& drive);
    // What the full engine is doing; none for a car whose file does not have one.
    std::optional<engine_synth::GasPlayer::State> gas_state() const;
    // The engine that is heard (Off: the simple one), whether the one asked for was too slow here, the share of a processor core it
    // takes, and how often the full engine's sound ran out.
    struct Load {
        engine_synth::GasDetail engine = engine_synth::GasDetail::Off, asked = engine_synth::GasDetail::Off;
        float cost = 0;
        int breaks = 0;
    };
    Load load() const;
    // The player's levels, at any time and from any thread.
    void set_mix(const LiveMix& mix);
    // Nothing is heard until the next set().
    void silence();
    Levels levels() const;
    float doppler() const;
    // The reverb the game's voices have now (the mixer's: gt3r::SpuReverb's mode, and its return level, 0x7FFF: 1):
    // the live sound goes through one of its own, set the same. Any thread.
    void set_reverb(int mode, s16 depth);
    s16 reverb_depth() const;

    // The game's own turbo and blow-off sounds are left out for this car: the live sound makes its chargers'.
    bool own_chargers() const { return own_chargers_; }
    // How much of the game's wind, gear whine, tires and course ambience is left with this sound, 0 .. 1.
    float wind() const { return wind_; }
    float gear_whine() const { return gear_whine_; }
    float tires() const { return tires_; }
    float course() const { return course_; }

    // Fills out[0 .. 2 * frames) with the sound, left and right, at kRate; full scale 1. One thread at a time (the
    // audio thread's). The revs, the levels and the Doppler factor reach what the game last set over one step of
    // the game, or over the frames asked for when that is more; when the game stops setting them, the sound fades
    // out. The Doppler factor is the pace the engine's own samples are read at, a curve drawn through four of them.
    // The reverb takes what is heard on each side, as it takes a voice's.
    void render(float* out, int frames);
    // Frames made so far.
    std::uint64_t rendered() const { return rendered_.load(std::memory_order_relaxed); }

private:
    static constexpr int kBlock = 128;

    engine_synth::Sound own_; // the sound as its file has it
    engine_synth::EngineSound sound_;
    std::unique_ptr<engine_synth::GasPlayer> gas_; // the full engine, when the file has one
    double volume_, gas_volume_;
    float gas_intake_;
    bool own_chargers_;
    float wind_, gear_whine_, tires_, course_;

    mutable std::mutex mutex_;
    engine_synth::Running target_;
    Levels target_levels_;
    LiveMix target_mix_;
    float target_pitch_ = 1;
    int target_reverb_mode_ = gt3r::SpuReverb::Off;
    s16 target_reverb_depth_ = 0;
    unsigned serial_ = 0;
    std::atomic<std::uint64_t> rendered_{0};
    std::atomic<float> cost_{0}; // the simple engine's share of a processor core

    // The audio thread's.
    unsigned seen_ = 0;
    bool started_ = false;
    int glide_ = 0, rev_glide_ = 0, stale_ = 0;
    double rpm_ = 0, load_ = 0, charge_ = 0;
    Levels held_;
    LiveMix mix_;
    float gain_;
    bool gas_heard_ = false;
    std::atomic<int> asked_{0}; // the frames the device asks for at a time
    // The engine's own samples, a block at a time, and the last four of each part, read between them.
    void more(const engine_synth::Running& target);
    float exhaust_[kBlock] = {}, direct_[kBlock] = {};
    int source_at_ = 0, source_count_ = 0;
    float last_exhaust_[4] = {}, last_direct_[4] = {};
    double pitch_ = 1, phase_ = 0;
    double spent_ = 0; // seconds, on this many of the simple engine's samples
    int made_ = 0;
    gt3r::SpuReverb reverb_;
};

// The sound load counter's line for a race: "Sound CPU 35% | Full | 0 breaks"; none: a car with the game's own sound.
std::string sound_load_text(const std::optional<LiveEngine::Load>& load);

} // namespace gt4r::audio
