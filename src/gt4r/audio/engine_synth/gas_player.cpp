#include "gt4r/audio/engine_synth/gas_player.h"

#include <SDL3/SDL_thread.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace gt4r::audio::engine_synth {

namespace {
double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
} // namespace

EngineParts GasPlayer::at_detail(EngineParts parts, GasDetail detail) {
    if (detail == GasDetail::Light) parts.slice *= 1.6, parts.intake_slice *= 1.2;
    return parts;
}

GasPlayer::GasPlayer(const EngineParts& parts, bool in_step) : parts_(parts), in_step_(in_step) {
    for (std::vector<float>& r : ring_) r.resize(kRing);
    std::fill(std::begin(gap_at_), std::end(gap_at_), -(long long)kWithin - 1);
}

GasPlayer::~GasPlayer() {
    going_ = false;
    wake_.release();
    if (thread_.joinable()) thread_.join();
}

void GasPlayer::set_detail(GasDetail detail) {
    if (wanted_.exchange(detail) == detail) return;
    lighter_ = false, gave_up_ = false;
    ++asked_;
    if (detail == GasDetail::Off || in_step_) return;
    if (!thread_.joinable()) thread_ = std::thread([this] { work(); });
    wake_.release();
}

void GasPlayer::set(const Drive& drive, int glide) {
    std::lock_guard lock(mutex_);
    drive_ = drive, glide_ = glide;
    ++serial_;
}

GasPlayer::State GasPlayer::state() const {
    State s;
    const GasDetail wanted = wanted_;
    s.detail = wanted == GasDetail::Full && lighter_ ? GasDetail::Light : wanted;
    s.asked = wanted, s.gave_up = gave_up_, s.cost = cost_, s.gaps = gaps_;
    return s;
}

unsigned GasPlayer::in_hand() const { return made_.load(std::memory_order_acquire) - played_.load(std::memory_order_acquire); }

void GasPlayer::make() {
    if (const unsigned asked = asked_; asked != asked_seen_) {
        asked_seen_ = asked;
        const GasDetail detail = wanted_ == GasDetail::Full && lighter_ ? GasDetail::Light : wanted_.load();
        if (detail != built_) engine_.build(at_detail(parts_, built_ = detail));
        fade_ = 0;
    }
    Drive d;
    {
        std::lock_guard lock(mutex_);
        d = drive_;
        if (serial_ != seen_) {
            if (seen_ == 0) rpm_ = d.rpm, plate_ = d.plate, engine_.set_revs(rpm_, plate_);
            seen_ = serial_, gliding_ = std::max(kChunk, glide_);
        }
    }
    if (seen_ == 0) rpm_ = d.rpm;
    // The revs reach the game's over one of its steps. The plate follows the pedal, quicker to open than to shut, and near
    // the idle lets in what holds it.
    rpm_ += (d.rpm - rpm_) * (gliding_ > 0 ? std::min(1.0, double(kChunk) / gliding_) : 1.0);
    gliding_ = std::max(0, gliding_ - kChunk);
    const bool low = rpm_ < 1.5 * d.idle;
    shut_ = d.plate > 0.02 || low ? 0 : std::min(shut_ + kChunk, kHold);
    const bool fuel = d.fuel && shut_ < kHold;
    const double idle = fuel && low ? parts_.idle_throttle + std::max(0.0, d.idle - rpm_) * 0.00004 : 0, want = std::max(d.plate, idle);
    plate_ += (want - plate_) * (want > plate_ ? 0.074 : 0.038);
    float exhaust[kChunk], intake[kChunk];
    engine_.run(exhaust, intake, kChunk, rpm_, plate_, fuel, idle > 0 && d.plate <= idle);
    level_.run(exhaust, intake, kChunk);
    const unsigned to = made_.load(std::memory_order_relaxed);
    for (int k = 0; k < kChunk; k++) {
        const float open = fade_ < kFade ? float(fade_++) / kFade : 1.0f;
        ring_[0][(to + unsigned(k)) % kRing] = exhaust[k] * open, ring_[1][(to + unsigned(k)) % kRing] = intake[k] * open;
    }
    made_.store(to + kChunk, std::memory_order_release);
}

void GasPlayer::work() {
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_TIME_CRITICAL);
    double spent = 0;
    int made = 0;
    while (going_) {
        if (!heard() || in_hand() >= unsigned(std::max(ahead_.load(), burst_ + kFirstAhead / 2))) {
            wake_.acquire();
            while (wake_.try_acquire()) {}
            continue;
        }
        const double t = seconds();
        make();
        spent += seconds() - t, made += kChunk;
        if (made >= kRate / 2) cost_ = float(spent * kRate / made), spent = 0, made = 0;
    }
}

// The sound ran out: from now on more is kept in hand. Too often, and the engine is made lighter, or left.
void GasPlayer::gap() {
    ++gaps_;
    ahead_ = std::min(kMostAhead, ahead_ + kMoreAhead);
    gap_at_[gap_next_] = clock_, gap_next_ = (gap_next_ + 1) % kOften;
    if (clock_ - gap_at_[gap_next_] > kWithin) return; // (the oldest of the last few)
    std::fill(std::begin(gap_at_), std::end(gap_at_), clock_ - kWithin - 1);
    if (wanted_ == GasDetail::Full && !lighter_) lighter_ = true, ++asked_;
    else gave_up_ = true;
}

void GasPlayer::read(float* exhaust, float* intake, int n) {
    const unsigned asked = asked_;
    if (asked != asked_read_) { // (what is left in hand is another engine's)
        asked_read_ = asked;
        played_.store(made_.load(std::memory_order_acquire), std::memory_order_release);
        playing_ = false;
    }
    clock_ += n;
    if (in_step_)
        while (in_hand() < unsigned(n)) make();
    for (int k = 0; k < n; k++) {
        const unsigned at = played_.load(std::memory_order_relaxed), there = made_.load(std::memory_order_acquire) - at;
        if (!playing_ && (in_step_ || there >= unsigned(std::max(ahead_.load(), burst_ + kFirstAhead / 2) - kChunk))) playing_ = true;
        if (playing_ && there) {
            open_ = std::min(1.0f, open_ + 1.0f / 256);
            last_[0] = ring_[0][at % kRing] * open_, last_[1] = ring_[1][at % kRing] * open_;
            played_.store(at + 1, std::memory_order_release);
        } else {
            if (playing_) playing_ = false, gap();
            open_ = 0;
            for (float& v : last_) v = std::fabs(v) > 1e-6f ? v * 0.98f : 0.0f;
        }
        exhaust[k] = last_[0], intake[k] = last_[1];
    }
    if (!in_step_) wake_.release();
}

} // namespace gt4r::audio::engine_synth
