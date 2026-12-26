#pragma once

// A live engine sound: the engine and exhaust of one car of a race made sample by sample as the car is driven
// (engine_synth/), in place of the car's two "ENGN" banks (docs/formats/sound.md "A live engine sound").
//
// A mod gives a car one with a text file beside its exhaust's bank: sound/<variant>_live/<id> for
// sound/<variant>/<id>. The file describes the engine (its cylinders, size, valves, chargers), how it is heard,
// and the exhaust as built. A car without the file plays its banks.
//
// The race's first car alone (the player's) takes one. The game's step gives it the engine's revs, throttle and
// fuel cut and the levels of the two places it is heard from: the exhaust's, and the engine's for the intake's and
// the chargers' own sounds. The sound itself is made on the audio thread (live_engine_output.h).

#include "gt4r/audio/engine_synth/engine_voice.h"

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
    double volume = 1;
};

// Reads a live engine sound's file: a first line "live engine sound 1", then lines of "name = value" ('#' starts a
// comment; names it does not know are passed over). None, with `why` set, when the text is not one or does not
// describe an engine.
std::optional<LiveEngineSpec> parse_live_engine(std::string_view text, std::string* why = nullptr);

// The file of the live engine sound beside an exhaust's bank: "sound/normal0/00123" gives
// "sound/normal0_live/00123". Empty for a path with no folder.
std::string live_engine_file(const std::string& exhaust_bank);

// What the engine is doing, from what a car's sounds follow: the revs (both ends of the block the same), the
// throttle heard, the throttle as the engine has it (what holds the idle with the clutch open and the pedal
// released), and the fuel, cut at the rev limit, through a gear change and on the overrun.
engine_synth::Running live_running(const CarSoundState& car);

class LiveEngine {
public:
    static constexpr int kRate = 48000;

    explicit LiveEngine(const LiveEngineSpec& spec);

    // Each side's level of the two places the engine is heard from (negative: that side inverted).
    struct Levels {
        float exhaust_left = 0, exhaust_right = 0, engine_left = 0, engine_right = 0;
    };
    // One step of the game. Any thread.
    void set(const engine_synth::Running& running, const Levels& levels);
    // Nothing is heard until the next set().
    void silence();
    Levels levels() const;

    // The game's own turbo and blow-off sounds are left out for this car: the live sound makes its chargers'.
    bool own_chargers() const { return own_chargers_; }

    // Fills out[0 .. 2 * frames) with the sound, left and right, at kRate; full scale 1. One thread at a time (the
    // audio thread's). The revs and the levels reach what the game last set over one step of the game, or over the
    // frames asked for when that is more; when the game stops setting them, the sound fades out.
    void render(float* out, int frames);
    // Frames made so far.
    std::uint64_t rendered() const { return rendered_.load(std::memory_order_relaxed); }

private:
    static constexpr int kBlock = 128;

    engine_synth::EngineSound sound_;
    double volume_;
    bool own_chargers_;

    mutable std::mutex mutex_;
    engine_synth::Running target_;
    Levels target_levels_;
    unsigned serial_ = 0;
    std::atomic<std::uint64_t> rendered_{0};

    // The audio thread's.
    unsigned seen_ = 0;
    bool started_ = false;
    int glide_ = 0, stale_ = 0;
    double rpm_ = 0, load_ = 0, charge_ = 0;
    Levels held_;
    float exhaust_[kBlock] = {}, direct_[kBlock] = {};
};

} // namespace gt4r::audio
