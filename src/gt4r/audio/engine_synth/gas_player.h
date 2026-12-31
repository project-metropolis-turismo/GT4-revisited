#pragma once

// The full engine (gas_engine.h) for a car that is driven: on a thread of its own, a little ahead of the loudspeaker.
//
// One step of the engine takes about the time that its sound lasts on a slow processor, so it is not made on the audio
// thread: a thread keeps some milliseconds in hand, and the audio thread wakes it as it takes them. When it has nothing in
// hand, the sound fades out and comes back once there is enough again, and from then on more is kept. A processor that
// keeps falling behind goes to the light engine by itself, and from there gives up (the car's other live sound takes over).

#include "gt4r/audio/engine_synth/gas_engine.h"
#include "gt4r/audio/engine_synth/listening_level.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <semaphore>
#include <thread>
#include <vector>

namespace gt4r::audio::engine_synth {

enum class GasDetail { Off, Light, Full }; // Light: longer slices; less depth, for two thirds of the work

class GasPlayer {
public:
    static constexpr int kRate = 48000;

    // What the car's engine is doing: the throttle plate's opening as the pedal has it, the idle's revs, and the fuel, false
    // while the limiter or a gear change cuts it (with the plate shut over the idle the player cuts it by itself, kHold on).
    struct Drive {
        double rpm = 900, plate = 0, idle = 900;
        bool fuel = true;
    };

    // in_step: no thread, every sample is made as it is asked for (a recorded video, whose frames take the time they take).
    GasPlayer(const EngineParts& parts, bool in_step);
    ~GasPlayer();
    GasPlayer(const GasPlayer&) = delete;
    GasPlayer& operator=(const GasPlayer&) = delete;

    // Any thread. A change of the detail starts the engine again, and forgets that it gave up.
    void set_detail(GasDetail detail);
    // One step of the game: the revs and the plate go there over the next `glide` samples.
    void set(const Drive& drive, int glide);

    // The audio thread: whether this engine is what is heard now, and its next n samples, full scale 1, in both parts.
    bool heard() const { return wanted_.load(std::memory_order_relaxed) != GasDetail::Off && !gave_up_.load(std::memory_order_relaxed); }
    void read(float* exhaust, float* intake, int n);
    // How many samples the loudspeaker's device asks for at a time: at least that much is kept in hand.
    void expect(int frames) { burst_.store(frames, std::memory_order_relaxed); }

    // For the settings page and the counter: what runs (Light when Full was too much) and what was asked for, the share of a processor core it takes, and how
    // often the sound ran out.
    struct State {
        GasDetail detail = GasDetail::Off, asked = GasDetail::Off;
        bool gave_up = false;
        float cost = 0;
        int gaps = 0;
    };
    State state() const;

    static EngineParts at_detail(EngineParts parts, GasDetail detail);

private:
    static constexpr int kChunk = 64, kFirstAhead = 1440, kMoreAhead = 480, kMostAhead = 4800, kFade = 7200;
    static constexpr int kHold = kRate / 5;
    static constexpr int kOften = 5, kWithin = 15 * kRate; // so many gaps within this long are too many
    static constexpr unsigned kRing = 1u << 14;

    void work();
    void make(); // the next kChunk samples, into the ring
    void gap();
    unsigned in_hand() const;

    EngineParts parts_;
    bool in_step_;
    std::atomic<GasDetail> wanted_{GasDetail::Off};
    std::atomic<unsigned> asked_{0}; // counts the changes of the detail
    std::atomic<bool> gave_up_{false}, lighter_{false}, going_{true};
    std::atomic<int> gaps_{0}, ahead_{kFirstAhead}, burst_{0};
    std::atomic<float> cost_{0};

    std::mutex mutex_;
    Drive drive_;
    int glide_ = 0;
    unsigned serial_ = 0;

    // The engine's thread's (or the one reader's, in step).
    GasEngine engine_;
    ListeningLevel level_;
    GasDetail built_ = GasDetail::Off;
    unsigned asked_seen_ = 0, seen_ = 0;
    int gliding_ = 0, fade_ = 0, shut_ = 0; // (shut_: for how long the plate has been, samples)
    double rpm_ = 0, plate_ = 0;

    // From one thread to the other.
    std::vector<float> ring_[2];
    std::atomic<unsigned> made_{0}, played_{0};
    std::counting_semaphore<> wake_{0};

    // The audio thread's.
    bool playing_ = false;
    unsigned asked_read_ = 0;
    float open_ = 0, last_[2] = {};
    long long clock_ = 0, gap_at_[kOften] = {}; // samples asked for so far, and when the sound last ran out
    int gap_next_ = 0;

    std::thread thread_;
};

} // namespace gt4r::audio::engine_synth
