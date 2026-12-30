// A live engine sound (ours): its file, the engine's state from a car's, the sound as the audio thread makes it,
// and a car with one in place of its banks. No disc.

#include "test_framework.h"

#include "audio/voice_mixer.h"
#include "gt4r/audio/car_sound.h"
#include "gt4r/audio/live_engine.h"
#include "gt4r/audio/live_engine_output.h"
#include "gt4r/audio/race_sound.h"
#include "vfs/vfs.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace gt4r;

namespace {

bool near(double a, double b, double by) { return std::abs(a - b) <= by; }

const char* const kFour = R"(live engine sound 1
# a two-liter four
angles = 0 360 180 540
sides = 1 1 1 1
strength = 1 0.97 1.02 0.99
header = 0.55 0.6 0.62 0.58
pipe = 2.6
displacement = 2
compression = 10
exhaust_length = 3.6
exhaust_diameter = 0.057
converters = 1
silencers = through none chamber
)";

double rms(const std::vector<float>& x, int channel) {
    double sum = 0;
    for (size_t k = size_t(channel); k < x.size(); k += 2) sum += double(x[k]) * x[k];
    return std::sqrt(sum / double(x.size() / 2));
}

} // namespace

TEST(live_engine_file) {
    CHECK(audio::live_engine_file("sound/normal0/00123") == "sound/normal0_live/00123");
    CHECK(audio::live_engine_file("sound/turbo3/00007") == "sound/turbo3_live/00007");
    CHECK(audio::live_engine_file("00007").empty());

    std::string why;
    const auto four = audio::parse_live_engine(kFour, &why);
    CHECK(four.has_value());
    if (!four) return;
    CHECK(four->layout.angles == (std::vector<double>{0, 360, 180, 540}) && four->layout.sides == (std::vector<int>{1, 1, 1, 1}));
    CHECK(four->layout.header[2] == 0.62 && four->layout.pipe == 2.6 && four->layout.burble == 0.5);
    CHECK(four->build.displacement == 2 && four->build.compression == 10 && four->build.valves == 4 && !four->build.turbo);
    CHECK(four->pipe.length == 3.6 && four->pipe.cats == 1 && four->pipe.bends == 4);
    CHECK(four->pipe.silencers[0] == audio::engine_synth::Silencer::Through && four->pipe.silencers[1] == audio::engine_synth::Silencer::None &&
          four->pipe.silencers[2] == audio::engine_synth::Silencer::Chamber);
    // What the file leaves out is as the engine's sound has it by itself.
    const audio::engine_synth::Sound plain;
    CHECK(four->sound.jitter == plain.jitter && four->sound.loudness == plain.loudness && !four->sound.intake_on && !four->sound.turbo_on && four->volume == 1);

    // Everything a file can say; names it does not know are passed over; figures are held to what the sound takes.
    const std::string full = std::string(kFour) +
                             "boost = 1.1\nturbo = 1\nturbos = 2\nblower = roots2\nvalves = 9\ncam = 0.7\nratio = 1.1\n"
                             "jitter = 0.2\nfar_side = 0.8\napart = 1.7\ncrossed = x\nlift = flutter\nlift_tone = 0.4\nturbine = 0.7\n"
                             "intake = 1\nintake_kind = throttles_race\nrunner = 0.14\nunequal = 1\nplastic = 1\nchargers = 1\n"
                             "shape = megaphone\nmetal = titanium\nbends = 40\nvolume = 2.5\nsomething_new = 12\n";
    const auto all = audio::parse_live_engine(full, &why);
    CHECK(all.has_value());
    if (!all) return;
    CHECK(all->build.boost == 1.1 && all->build.turbo && all->build.turbos == 2 && all->build.blower == audio::engine_synth::Blower::Roots2);
    CHECK(all->build.valves == 4 && all->build.cam == 0.7 && all->build.ratio == 1.1 && all->build.turbo_size > 0);
    const auto blades = audio::parse_live_engine(std::string(kFour) + "turbo_blades = 4\n", &why);
    CHECK(blades && blades->build.turbo_blades == 4 && all->build.turbo_blades == 6);
    const auto geared = audio::parse_live_engine(std::string(kFour) + "boost = 1.5\nturbo = 1\nblower = roots2up\nspool_volume = 0.3\n", &why);
    const auto apart = audio::parse_live_engine(std::string(kFour) + "spool_volume = 0.3\nblower_volume = 0.9\nchop = 0.5\nchop_kind = angry\nidles = 1600\n", &why);
    CHECK(geared && geared->sound.blower_volume == 0.3 && apart && apart->sound.spool_volume == 0.3 && apart->sound.blower_volume == 0.9 && apart->sound.chop == 0.5 && apart->sound.bursts == audio::engine_synth::Chop::Angry && apart->sound.idles == 1600 && geared->sound.chop == 0);
    CHECK(geared && geared->build.turbo && geared->build.blower == audio::engine_synth::Blower::Roots2Up);
    const auto road = audio::parse_live_engine(std::string(kFour) + "boost = 0.5\nblower = roots2road\nhandover = 6000\n", &why);
    CHECK(road && road->build.blower == audio::engine_synth::Blower::Roots2Road && road->sound.handover == 6000 && geared->sound.handover == 4500);
    const auto calm = audio::parse_live_engine(std::string(kFour) + "wind = 0.4\ngear_whine = -1\ntires = 0.3\ncourse = 0.5\nraise = 2\n", &why);
    CHECK(calm && calm->wind == 0.4 && calm->gear_whine == 0 && calm->tires == 0.3 && all->wind == 1 && all->gear_whine == 1 && all->tires == 1);
    CHECK(calm && calm->course == 0.5 && calm->raise == 1 && all->course == 1 && all->raise == 0);
    const auto turn = audio::parse_live_engine(std::string(kFour) + "boost = 0.8\nturbo = 1\nturbos = 2\nturbo_second = 4500\nturbo_dip = 0.9\n", &why);
    CHECK(turn && turn->build.second == 4500 && turn->build.dip == 0.9 && all->build.second == 0);
    CHECK(all->sound.jitter == 0.2 && all->sound.sides == 0.8 && all->sound.apart == 1.7 && all->sound.crossed == audio::engine_synth::Crossed::X);
    CHECK(all->sound.lift == audio::engine_synth::Lift::Flutter && all->sound.lift_tone == 0.4 && all->sound.turbine == 0.7);
    CHECK(all->sound.intake_on && all->sound.intake == audio::engine_synth::Intake::ThrottlesRace && all->sound.runner == 0.14 && all->sound.unequal &&
          all->sound.plastic && all->sound.turbo_on);
    CHECK(all->pipe.shape == audio::engine_synth::Shape::Megaphone && all->pipe.metal == audio::engine_synth::Metal::Titanium && all->pipe.bends == 12);
    CHECK(all->volume == 2.5);

    // A rotary's: three chambers to a rotor.
    const std::string rotary = "live engine sound 2\nangles = 0 240 480 120 360 600\nrotors = 2\nports = bridge\ndisplacement = 2.6\n";
    const auto two = audio::parse_live_engine(rotary, &why);
    CHECK(two && two->layout.rotors == 2 && two->layout.turns() == 3 && two->build.ports == audio::engine_synth::Ports::Bridge && four->layout.rotors == 0 && four->layout.turns() == 2);
    CHECK(!audio::parse_live_engine(rotary + "rotors = 3\n", &why) && !audio::parse_live_engine(rotary + "ports = none\n", &why) && !audio::parse_live_engine("live engine sound 3\nangles = 0\n", &why));

    // What is not a live engine sound's file, and what does not describe an engine.
    CHECK(!audio::parse_live_engine("", &why) && !audio::parse_live_engine("angles = 0 360\n", &why));
    CHECK(!audio::parse_live_engine("live engine sound 1\n", &why) && why.find("angles") != std::string::npos);
    CHECK(!audio::parse_live_engine("live engine sound 1\nangles = 0 360\nsides = 1\n", &why));
    CHECK(!audio::parse_live_engine("live engine sound 1\nangles = 0 x\n", &why));
    CHECK(!audio::parse_live_engine(std::string(kFour) + "displacement = big\n", &why) && why.find("displacement") != std::string::npos);
    CHECK(!audio::parse_live_engine(std::string(kFour) + "metal = wood\n", &why) && !audio::parse_live_engine(std::string(kFour) + "no equals sign\n", &why));
    std::string seventeen = "live engine sound 1\nangles =";
    for (int i = 0; i < 17; ++i) seventeen += " " + std::to_string(i * 40);
    CHECK(!audio::parse_live_engine(seventeen + "\n", &why));
}

TEST(live_engine_running) {
    audio::CarSoundState s;
    s.idle_rpm = 800, s.rev_limit = 7000, s.torque_full = 3, s.torque_friction = 1;
    // Full throttle in gear.
    s.rpm = 5000, s.engine_throttle = 1, s.clutch = 1;
    auto r = audio::live_running(s);
    CHECK(r.rpm0 == 5000 && r.rpm1 == 5000 && r.load == 1 && r.charge == 1 && r.fuel && r.idle == 800 && r.limit == 7000);
    // The pedal released at speed: the fuel is cut.
    s.engine_throttle = 0;
    r = audio::live_running(s);
    CHECK(r.load == 0 && r.charge == 0 && !r.fuel);
    // At idle with the clutch open: the throttle that balances the friction holds the revs, more below the idle.
    s.rpm = 800, s.clutch = 0;
    r = audio::live_running(s);
    CHECK(r.load == 0 && near(r.charge, 0.25, 1e-9) && r.fuel);
    s.rpm = 700;
    CHECK(near(audio::live_running(s).charge, 0.75, 1e-9));
    // The limiter cuts the fuel whatever the pedal; so does a gear change.
    s.rpm = 7000, s.engine_throttle = 1, s.clutch = 1, s.fuel_cut = true;
    r = audio::live_running(s);
    CHECK(r.load == 0 && r.charge == 0 && !r.fuel);
    s.fuel_cut = false, s.clutch = 3;
    r = audio::live_running(s);
    CHECK(r.load == 0 && !r.fuel);
    // Without the engine's own throttle, the load stands in (a boosted engine's can pass 1); without the idle and
    // the limit, a usual engine's; a stopped engine turns at half its idle.
    audio::CarSoundState bare;
    bare.rpm = 0, bare.throttle = 1.6f;
    r = audio::live_running(bare);
    CHECK(r.load == 1 && r.idle == 900 && r.limit == 8000 && r.rpm1 == 450);
}

TEST(live_engine_render) {
    const auto spec = audio::parse_live_engine(kFour);
    CHECK(spec.has_value());
    if (!spec) return;
    audio::LiveEngine live(*spec);
    CHECK(!live.own_chargers());
    std::vector<float> out(2 * 4800);
    // Nothing before the game's first step.
    out.assign(out.size(), 1.0f);
    live.render(out.data(), 4800);
    CHECK(rms(out, 0) == 0 && rms(out, 1) == 0);

    // A step of the game at full throttle, the exhaust heard more on the left: sound on both sides in that share.
    audio::engine_synth::Running running;
    running.rpm0 = running.rpm1 = 5000, running.load = running.charge = 1, running.idle = 800, running.limit = 7000;
    const audio::LiveEngine::Levels levels{1.0f, 0.5f, 0, 0};
    double left = 0, right = 0;
    for (int step = 0; step < 30; ++step) { // (half a second, the game stepping as the sound is made)
        live.set(running, levels);
        live.render(out.data(), 800);
        if (step >= 20) left += rms(std::vector<float>(out.begin(), out.begin() + 1600), 0), right += rms(std::vector<float>(out.begin(), out.begin() + 1600), 1);
    }
    left /= 10, right /= 10;
    std::printf("  live engine: left %.4f, right %.4f\n", left, right);
    CHECK(left > 0.05 && left < 0.3 && near(right / left, 0.5, 0.02));
    for (int k = 0; k < 1600; ++k) CHECK(std::abs(out[size_t(k)]) < 1);
    CHECK(live.levels().exhaust_left == 1.0f && live.levels().exhaust_right == 0.5f);

    // The game stops stepping: the sound fades out within a third of a second.
    live.render(out.data(), 4800);
    CHECK(rms(out, 0) > 0);
    live.render(out.data(), 4800);
    live.render(out.data(), 4800);
    live.render(out.data(), 4800);
    CHECK(rms(out, 0) == 0 && rms(out, 1) == 0);
    // It steps again: the sound is back; silenced: gone within a step or two.
    live.set(running, levels);
    live.render(out.data(), 4800);
    CHECK(rms(out, 0) > 0.02);
    live.silence();
    live.render(out.data(), 4800);
    live.render(out.data(), 4800);
    CHECK(rms(out, 0) == 0);

    // The volume scales it; the intake is heard from the engine's place.
    audio::LiveEngineSpec loud = *spec;
    loud.volume = 2, loud.sound.intake_on = true;
    audio::LiveEngine twice(loud), engine_only(loud);
    double sum = 0, intake = 0;
    for (int step = 0; step < 30; ++step) {
        twice.set(running, levels), engine_only.set(running, audio::LiveEngine::Levels{0, 0, 1.0f, 0});
        twice.render(out.data(), 800);
        if (step >= 20) sum += rms(std::vector<float>(out.begin(), out.begin() + 1600), 0);
        engine_only.render(out.data(), 800);
        if (step >= 20) {
            intake += rms(std::vector<float>(out.begin(), out.begin() + 1600), 0);
            CHECK(rms(std::vector<float>(out.begin(), out.begin() + 1600), 1) == 0);
        }
    }
    std::printf("  live engine: at twice the volume %.4f, its intake alone %.4f\n", sum / 10, intake / 10);
    CHECK(sum / 10 > 1.5 * left && intake > 0);

    // With a charger and its sounds on, the game's own are left out.
    audio::LiveEngineSpec turbo = *spec;
    turbo.build.boost = 1, turbo.build.turbo = true, turbo.sound.turbo_on = true;
    CHECK(audio::LiveEngine(turbo).own_chargers());
    turbo.sound.turbo_on = false;
    CHECK(!audio::LiveEngine(turbo).own_chargers());
}

// A car with a live engine sound: its banks are silent and the live sound takes their places at the level each has at
// full throttle. Without one the car's gains are the game's.
TEST(live_engine_car_sound) {
    // One layer over every rev, on a silent looping sample.
    const auto bank = [] {
        auto b = std::make_shared<gt3r::sound::EngineBank>();
        gt3r::sound::EngineLayer l;
        l.base_rpm = 4000, l.lo_rpm = 0, l.hi_rpm = 32767, l.volume = 0x3FFF, l.pitch = 0x1000;
        b->layers.push_back(l);
        Bytes data(64, 0);
        data[1] = 0x06, data[16 + 1] = 0x02, data[32 + 1] = 0x03; // the loop's start, its body, its end
        b->adpcm = std::make_shared<const Bytes>(std::move(data));
        return std::shared_ptr<const gt3r::sound::EngineBank>(std::move(b));
    }();
    gt3r::Vfs vfs(nullptr);
    auto mix = std::make_shared<audio::RaceMix>();
    mix->tables.params.engine_level = mix->tables.params.exhaust_level = 1.0f;
    mix->master = 0.1f; // (so that no side's level reaches 1, where it is held)
    const auto spec = audio::parse_live_engine(kFour);
    CHECK(spec.has_value());
    if (!spec) return;
    const auto settle = [&](std::shared_ptr<audio::LiveEngine> live, float throttle, bool in_race = true) {
        gt3r::VoiceMixer mixer;
        auto banks = std::make_shared<audio::EngineBanks>();
        (*banks)["sound/engine/00001"] = bank, (*banks)["sound/normal0/00001"] = bank, (*banks)["sound/roadnoiz.es"] = nullptr;
        audio::CarSound car(vfs, mixer);
        car.share_banks(banks);
        car.set_mix(mix);
        CHECK(car.load(1, 0));
        car.set_live(live);
        audio::CarSoundState s;
        s.live = in_race;
        s.rpm = 4000, s.throttle = throttle, s.torque_full = 3, s.torque_friction = 1, s.position = {3, 0, 10};
        for (int i = 0; i < 60; ++i) car.update(s, audio::SoundListener{}, false);
        const audio::CarSound::Report r = car.report();
        if (live) CHECK(car.live() == live);
        car.stop();
        return r;
    };
    const auto stock = settle(nullptr, 1.0f), stock_shut = settle(nullptr, 0.0f);
    CHECK(!stock.live && stock.engine_gain > 0 && stock.exhaust_gain > 0 && stock_shut.exhaust_gain < stock.exhaust_gain);

    auto live = std::make_shared<audio::LiveEngine>(*spec);
    const auto with = settle(live, 0.0f);
    CHECK(with.live && with.engine_gain == 0 && with.exhaust_gain == 0 && with.engine_level == 0 && with.exhaust_level == 0);
    // (stopping the car silenced it; what the last step set is read from a car still running)
    {
        gt3r::VoiceMixer mixer;
        auto banks = std::make_shared<audio::EngineBanks>();
        (*banks)["sound/engine/00001"] = bank, (*banks)["sound/normal0/00001"] = bank, (*banks)["sound/roadnoiz.es"] = nullptr;
        audio::CarSound car(vfs, mixer);
        car.share_banks(banks);
        car.set_mix(mix);
        CHECK(car.load(1, 0));
        car.set_live(live);
        audio::CarSoundState s;
        s.rpm = 4000, s.throttle = 0, s.torque_full = 3, s.torque_friction = 1, s.position = {3, 0, 10};
        car.update(s, audio::SoundListener{}, false);
        const audio::LiveEngine::Levels l = live->levels();
        const audio::CarSound::Report r = car.report();
        std::printf("  live levels: exhaust %.4f %.4f, engine %.4f %.4f; the banks' at full throttle: exhaust %.4f, engine %.4f\n", double(l.exhaust_left),
                    double(l.exhaust_right), double(l.engine_left), double(l.engine_right), double(stock.exhaust_gain), double(stock.engine_gain));
        // Whatever the throttle: the level of each bank at full throttle (127 of 64; the banks settle at 126), on
        // each side by its place.
        CHECK(near(l.exhaust_left, r.exhaust.left * stock.exhaust_gain * 127 / 126, 2e-3) && near(l.exhaust_right, r.exhaust.right * stock.exhaust_gain * 127 / 126, 2e-3));
        CHECK(near(l.engine_left, r.engine.left * stock.engine_gain * 127 / 126, 2e-3) && near(l.engine_right, r.engine.right * stock.engine_gain * 127 / 126, 2e-3));
        CHECK(l.exhaust_right > l.exhaust_left && l.exhaust_left > 0); // (the car is ahead and to the right)
        // A car out of the session is silent.
        s.live = false;
        car.update(s, audio::SoundListener{}, false);
        CHECK(live->levels().exhaust_left == 0 && live->levels().exhaust_right == 0 && live->levels().engine_left == 0);
        s.live = true;
        car.update(s, audio::SoundListener{}, false);
        CHECK(live->levels().exhaust_right > 0);
        // A side's level is held to 1, as a layer player's is.
        auto loud = std::make_shared<audio::RaceMix>(*mix);
        loud->master = 1.0f;
        car.set_mix(loud);
        car.update(s, audio::SoundListener{}, false);
        CHECK(live->levels().exhaust_right > 0.99f && live->levels().exhaust_right < 1.0f && live->levels().exhaust_left > 0.99f);
        car.set_mix(mix);
        // Taking the live sound away gives the car its banks back.
        car.set_live(nullptr);
        CHECK(live->levels().exhaust_right == 0);
        for (int i = 0; i < 60; ++i) car.update(s, audio::SoundListener{}, false);
        CHECK(!car.report().live && near(car.report().exhaust_gain, stock_shut.exhaust_gain, 1e-4) && near(car.report().engine_gain, stock_shut.engine_gain, 1e-4));
    }
}

// A race without a host for the stream gives no car a live engine sound.
TEST(live_engine_race_without_host) {
    gt3r::Vfs vfs(nullptr);
    gt3r::VoiceMixer mixer;
    audio::SoundDriver driver(mixer);
    audio::RaceSound race(vfs, mixer, driver, nullptr, audio::RaceSoundTables::flat());
    race.add_car(1, 0);
    CHECK(race.live_engine() == nullptr);
}

// The stream on SDL's device that plays to nowhere: it opens, the audio thread asks the engine for its sound while
// the game steps, and stops with the stream.
TEST(live_engine_output) {
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
        SKIP("SDL's sound does not start here");
    }
    const auto spec = audio::parse_live_engine(kFour);
    CHECK(spec.has_value());
    if (spec) {
        auto live = std::make_shared<audio::LiveEngine>(*spec);
        float volume = 0.8f;
        int asked = 0;
        {
            audio::LiveEngineOutput out(live, {[&] { return ++asked, u32(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK); }, [&] { return volume; }});
            CHECK(out.ok() && asked > 0);
            audio::engine_synth::Running running;
            running.rpm0 = running.rpm1 = 3000, running.load = running.charge = 1;
            for (int step = 0; step < 120 && live->rendered() < 9600; ++step) {
                live->set(running, audio::LiveEngine::Levels{0.5f, 0.5f, 0, 0});
                out.follow();
                volume = step % 2 ? 0.8f : 0.6f; // (the volume setting moved: taken at the next step)
                SDL_Delay(16);
            }
            std::printf("  live engine output: %llu frames made\n", static_cast<unsigned long long>(live->rendered()));
            CHECK(live->rendered() >= 9600);
        }
        const std::uint64_t made = live->rendered();
        SDL_Delay(100);
        CHECK(live->rendered() == made);
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
}

// The Doppler factor: at 1 the sound is the engine's own samples; else the whole sound is higher or lower by it. A
// car's is passed on as the camera hears the car.
TEST(live_engine_doppler) {
    const auto spec = audio::parse_live_engine(kFour);
    CHECK(spec.has_value());
    if (!spec) return;
    audio::engine_synth::Running running;
    running.rpm0 = running.rpm1 = 3000, running.load = running.charge = 1, running.idle = 800, running.limit = 7000;
    const audio::LiveEngine::Levels levels{0.5f, 0.25f, 0, 0};
    // A second and a half of the left side, the game stepping as the sound is made.
    const auto heard = [&](float doppler) {
        audio::LiveEngine live(*spec);
        std::vector<float> all, out(2 * 800);
        for (int step = 0; step < 90; ++step) {
            live.set(running, levels, doppler);
            live.render(out.data(), 800);
            for (int k = 0; k < 800; ++k) all.push_back(out[size_t(2 * k)]);
        }
        return all;
    };
    // How strong a note is in the last second.
    const auto strength = [](const std::vector<float>& x, double hz) {
        double re = 0, im = 0;
        for (size_t k = x.size() - 48000; k < x.size(); ++k) {
            const double a = 2 * 3.14159265358979323846 * hz * double(k) / 48000;
            re += x[k] * std::cos(a), im += x[k] * std::sin(a);
        }
        return std::sqrt(re * re + im * im) / 24000;
    };
    // A four at 3,000 rpm fires 100 times a second.
    const auto plain = heard(1.0f), higher = heard(1.25f), lower = heard(0.8f);
    std::printf("  doppler: the notes at 80, 100 and 125 Hz: at 1 %.4f %.4f %.4f; at 1.25 %.4f %.4f %.4f; at 0.8 %.4f %.4f %.4f\n", strength(plain, 80),
                strength(plain, 100), strength(plain, 125), strength(higher, 80), strength(higher, 100), strength(higher, 125), strength(lower, 80), strength(lower, 100),
                strength(lower, 125));
    CHECK(strength(plain, 100) > 4 * strength(plain, 125) && strength(plain, 100) > 4 * strength(plain, 80));
    CHECK(strength(higher, 125) > 4 * strength(higher, 100) && strength(lower, 80) > 4 * strength(lower, 100));
    CHECK(near(strength(higher, 125) / strength(plain, 100), 1, 0.25) && near(strength(lower, 80) / strength(plain, 100), 1, 0.25));

    // At 1: the engine's own samples, two samples later, at the level set.
    audio::engine_synth::EngineSound own(audio::LiveEngine::kRate, spec->layout, spec->build, spec->sound, spec->pipe);
    std::vector<float> exhaust(72000), direct(128);
    for (int at = 0; at + 128 <= 72000; at += 128) own.render(exhaust.data() + at, direct.data(), 128, running);
    bool same = true;
    for (size_t k = 2000; k < 71000; ++k) same = same && plain[k] == float(audio::engine_synth::soft_clip(exhaust[k - 2] * 0.5f));
    CHECK(same);

    // What is given is held to a half .. 2; what is not a number counts as 1.
    audio::LiveEngine live(*spec);
    live.set(running, levels, 9.0f);
    CHECK(live.doppler() == 2.0f);
    live.set(running, levels, 0.0f);
    CHECK(live.doppler() == 0.5f);
    live.set(running, levels, std::nanf(""));
    CHECK(live.doppler() == 1.0f);
    live.set(running, levels);
    CHECK(live.doppler() == 1.0f);

    // A car coming at the camera is heard higher, one going away lower: the car's own Doppler factor.
    gt3r::Vfs vfs(nullptr);
    gt3r::VoiceMixer mixer;
    auto banks = std::make_shared<audio::EngineBanks>();
    (*banks)["sound/engine/00001"] = nullptr, (*banks)["sound/normal0/00001"] = nullptr, (*banks)["sound/roadnoiz.es"] = nullptr;
    audio::CarSound car(vfs, mixer);
    car.share_banks(banks);
    auto shared = std::make_shared<audio::LiveEngine>(*spec);
    car.set_live(shared);
    audio::CarSoundState s;
    s.rpm = 4000, s.throttle = 1, s.position = {0, 0, 50}, s.velocity = {0, 0, -40};
    car.update(s, audio::SoundListener{}, false);
    CHECK(shared->doppler() > 1.05f && near(shared->doppler(), car.report().doppler, 1e-6));
    s.velocity = {0, 0, 40};
    car.update(s, audio::SoundListener{}, false);
    CHECK(shared->doppler() < 0.95f && near(shared->doppler(), car.report().doppler, 1e-6));
    s.velocity = {40, 0, 0}; // (across the line of sight)
    car.update(s, audio::SoundListener{}, false);
    CHECK(near(shared->doppler(), 1, 1e-6));
}

// A turbine kit other than the one a file describes: the boost by the kits' caps, each turbo's size with it.
// A mod's file for one car by its label, and the sound brought to the loudness of the car's own banks.
TEST(live_engine_by_label) {
    using Files = std::vector<std::string>;
    CHECK(audio::live_engine_files("skyline_gtr_99", 0) == Files{"sound/live/skyline_gtr_99/0"});
    CHECK((audio::live_engine_files("skyline_gtr_99", 2) == Files{"sound/live/skyline_gtr_99/2", "sound/live/skyline_gtr_99/0"}));
    CHECK(audio::live_engine_files("", 1).empty() && audio::live_engine_files("../x", 0).empty() && audio::live_engine_files("a/b", 0).empty());

    // Two layers, a square wave at a quarter of full scale: 0.25 by half the volume at 2,000 rpm, by all of it at 8,000.
    gt3r::sound::EngineBank bank;
    auto data = std::make_shared<gt3r::Bytes>();
    for (int frame = 0; frame < 8; ++frame) {
        data->push_back(0), data->push_back(frame % 4 == 3 ? 0x03 : 0x02); // (no prediction, no shift; the last ends)
        for (int i = 0; i < 14; ++i) data->push_back(0xE2);                // (+2 and -2 by turns, of 8)
    }
    bank.adpcm = data;
    gt3r::sound::EngineLayer low, high;
    low.base_rpm = 2000, low.volume = 0x1FFF, low.offset = 0, low.size = 64;
    high.base_rpm = 8000, high.volume = 0x3FFF, high.offset = 64, high.size = 64;
    bank.layers = {high, low}; // (in any order)
    CHECK(near(audio::bank_loudness(bank, 2000), 0.125, 1e-4) && near(audio::bank_loudness(bank, 8000), 0.25, 1e-4));
    CHECK(near(audio::bank_loudness(bank, 4000), 0.25 / std::sqrt(2.0), 1e-4)); // (halfway, by the logarithms)
    CHECK(near(audio::bank_loudness(bank, 500), 0.125, 1e-4) && near(audio::bank_loudness(bank, 20000), 0.25, 1e-4));
    CHECK(audio::bank_loudness(gt3r::sound::EngineBank{}, 4000) == 0);

    const auto four = audio::parse_live_engine(std::string(kFour) + "level = 0.2\nlevel_rpm = 8000\n");
    CHECK(four && four->level == 0.2 && four->level_rpm == 8000 && four->volume == 1);
    if (!four) return;
    CHECK(near(audio::matched(*four, &bank, &bank).volume, 0.25 * std::sqrt(2.0) / 0.2, 1e-3));
    CHECK(near(audio::matched(*four, nullptr, &bank).volume, 0.25 / 0.2, 1e-3) && audio::matched(*four, nullptr, nullptr).volume == 1);
    // Raised: a quiet car's banks (0.125) come nearer to the loud ones' 0.25, halfway in decibels or all the way; louder
    // ones stay.
    const auto raised = [&](const char* raise, const char* rpm) {
        const auto spec = audio::parse_live_engine(std::string(kFour) + "level = 0.2\nlevel_rpm = " + rpm + "\nraise = " + raise + "\n");
        return spec ? audio::matched(*spec, nullptr, &bank).volume * 0.2 : 0.0;
    };
    CHECK(near(raised("0", "2000"), 0.125, 1e-4) && near(raised("0.5", "2000"), 0.25 / std::sqrt(2.0), 1e-4) && near(raised("1", "2000"), 0.25, 1e-4));
    const auto loud = audio::parse_live_engine(std::string(kFour) + "level = 0.2\nlevel_rpm = 8000\nraise = 1\n");
    CHECK(loud && near(audio::matched(*loud, &bank, &bank).volume, 0.25 * std::sqrt(2.0) / 0.2, 1e-3));
    // A file that does not say how loud it is keeps its volume.
    const auto plain = audio::parse_live_engine(std::string(kFour) + "volume = 2\n");
    CHECK(plain && plain->level == 0 && audio::matched(*plain, &bank, &bank).volume == 2);
}

TEST(live_engine_turbine_kit) {
    using namespace audio::engine_synth;
    const auto four = audio::parse_live_engine(kFour);
    const auto turbo = audio::parse_live_engine(std::string(kFour) + "boost = 0.8\nturbo = 1\nturbos = 2\ncompression = 8.5\n");
    CHECK(four.has_value() && turbo.has_value());
    if (!four || !turbo) return;
    CHECK(near(turbo->build.turbo_size, 2 * 1.8 / 8, 1e-12)); // (two liters at 0.8 bar between two turbos)

    // The same kit, or none fitted: the file as it is.
    for (const auto& same : {audio::with_turbine_kit(*turbo, 8, 8), audio::with_turbine_kit(*turbo, 8, 0), audio::with_turbine_kit(*turbo, 0, 0)})
        CHECK(same.build.boost == 0.8 && same.build.turbos == 2 && same.build.turbo_size == turbo->build.turbo_size && same.sound.lift == Lift::Recirculating);
    const auto plain = audio::with_turbine_kit(*four, 0, 0);
    CHECK(!plain.build.turbo && plain.build.boost == 0);

    // A bigger kit on a car sold with a turbo: a cap of 12 for 8 is half as much boost again, and bigger turbos.
    const auto more = audio::with_turbine_kit(*turbo, 8, 12);
    CHECK(more.build.turbo && near(more.build.boost, 1.2, 1e-12) && more.build.turbos == 2 && near(more.build.turbo_size, 2 * 2.2 / 8, 1e-12));
    CHECK(more.build.compression == 8.5 && more.sound.lift == Lift::Recirculating);
    // (never past three bar)
    CHECK(audio::with_turbine_kit(*turbo, 2, 25).build.boost == 3);

    // A kit on an engine sold without a turbo: one turbo at the kit's cap, a valve to let its charge out.
    const auto fitted = audio::with_turbine_kit(*four, 0, 7);
    CHECK(fitted.build.turbo && near(fitted.build.boost, 0.7, 1e-12) && fitted.build.turbos == 1 && near(fitted.build.turbo_size, 2 * 1.7 / 4, 1e-12));
    CHECK(fitted.sound.lift == Lift::Valve && fitted.build.compression == 10);
    audio::LiveEngineSpec flutter = *four;
    flutter.sound.lift = Lift::Flutter;
    CHECK(audio::with_turbine_kit(flutter, 0, 7).sound.lift == Lift::Flutter);
    // (the turbo is heard in the exhaust: quieter, as the sound through a turbine is)
    CHECK(exhaust_level(fitted.sound, fitted.build) < exhaust_level(four->sound, four->build));

    // A supercharged engine with a turbo kit keeps its supercharger.
    const auto blown = audio::parse_live_engine(std::string(kFour) + "boost = 0.5\nblower = roots\n");
    CHECK(blown.has_value());
    if (blown) {
        const auto both = audio::with_turbine_kit(*blown, 0, 9);
        CHECK(both.build.turbo && both.build.blower == Blower::Roots && near(both.build.boost, 0.9, 1e-12));
    }
}

// The reverb: the live sound through a unit of its own, set as the mixer's is.
TEST(live_engine_reverb) {
    const auto spec = audio::parse_live_engine(kFour);
    CHECK(spec.has_value());
    if (!spec) return;
    audio::engine_synth::Running running;
    running.rpm0 = running.rpm1 = 3000, running.load = running.charge = 1, running.idle = 800, running.limit = 7000;
    const audio::LiveEngine::Levels levels{0.5f, 0.25f, 0, 0};
    const auto heard = [&](int mode, s16 depth) {
        audio::LiveEngine live(*spec);
        live.set_reverb(mode, depth);
        std::vector<float> all, out(2 * 800);
        for (int step = 0; step < 60; ++step) {
            live.set(running, levels);
            live.render(out.data(), 800);
            all.insert(all.end(), out.begin(), out.end());
        }
        return all;
    };
    const auto dry = heard(gt3r::SpuReverb::Off, 0), none = heard(gt3r::SpuReverb::StudioC, 0), wet = heard(gt3r::SpuReverb::StudioC, 0x3FFF), deep = heard(gt3r::SpuReverb::StudioC, 0x7FFF);
    // No reverb, or one with nothing coming back: the sound as it is.
    CHECK(none == dry);
    // With it: something added on both sides, the more the higher the return level, and still under the sound itself.
    const auto added = [&](const std::vector<float>& with, int channel) {
        std::vector<float> difference(with.size());
        for (size_t k = 0; k < with.size(); ++k) difference[k] = with[k] - dry[k];
        return rms(difference, channel);
    };
    std::printf("  reverb: the sound %.4f %.4f; added at half the return level %.4f %.4f, at all of it %.4f %.4f\n", rms(dry, 0), rms(dry, 1), added(wet, 0), added(wet, 1),
                added(deep, 0), added(deep, 1));
    CHECK(added(wet, 0) > 0.002 && added(wet, 1) > 0.001 && added(wet, 0) < rms(dry, 0));
    CHECK(near(added(deep, 0) / added(wet, 0), 2, 0.1) && near(added(deep, 1) / added(wet, 1), 2, 0.1));
    for (float v : deep) CHECK(std::abs(v) < 1);

    // A car gives its live sound the mixer's reverb as the last step left it.
    gt3r::Vfs vfs(nullptr);
    gt3r::VoiceMixer mixer;
    mixer.set_reverb(gt3r::SpuReverb::StudioC, 0x2000, 0x2000);
    auto banks = std::make_shared<audio::EngineBanks>();
    (*banks)["sound/engine/00001"] = nullptr, (*banks)["sound/normal0/00001"] = nullptr, (*banks)["sound/roadnoiz.es"] = nullptr;
    audio::CarSound car(vfs, mixer);
    car.share_banks(banks);
    auto shared = std::make_shared<audio::LiveEngine>(*spec);
    car.set_live(shared);
    CHECK(shared->reverb_depth() == 0);
    audio::CarSoundState s;
    s.rpm = 4000, s.throttle = 1;
    car.update(s, audio::SoundListener{}, true);
    CHECK(shared->reverb_depth() == 0x2000);
    mixer.set_reverb_depth(0x0100, 0x0100);
    car.update(s, audio::SoundListener{}, true);
    CHECK(shared->reverb_depth() == 0x0100);
}

// A race whose first car has a live engine sound from a mod's folder: live in the race, on its banks while the game's
// sound is captured for a video, and live again after it. The second car never takes one.
TEST(live_engine_captured_race) {
    namespace fs = std::filesystem;
    const fs::path mods = fs::temp_directory_path() / "gt4r_live_engine_mods";
    fs::remove_all(mods);
    const auto write = [&](const std::string& path, const std::string& bytes) {
        fs::create_directories((mods / "m" / path).parent_path());
        std::ofstream(mods / "m" / path, std::ios::binary) << bytes;
    };
    // A bank of one layer over every rev, on a silent looping sample.
    const std::string bank = [] {
        std::string b = "ENGN";
        const auto u32le = [&](u32 v) { for (int i = 0; i < 4; ++i) b += char(v >> (8 * i)); };
        const auto u16le = [&](u32 v) { b += char(v), b += char(v >> 8); };
        for (u32 v : {0u, 0x40u, 0u, 64u, 0x40u, 1u, 0x30u, 0u, 0u, 127u, 127u}) u32le(v);
        u16le(4000), u16le(0), u16le(32767), u16le(0x3FFF), u32le(0x1000), u32le(0);
        std::string data(64, '\0');
        data[1] = 0x06, data[16 + 1] = 0x02, data[32 + 1] = 0x03;
        return b + data;
    }();
    write("mod.ini", "[mod]\nname = m\n");
    write("files/sound/engine/00001", bank), write("files/sound/normal0/00001", bank);
    write("files/sound/normal0_live/00001", kFour);
    write("files/sound/live/one/0", kFour), write("files/sound/live/one/2", kFour);
    write("files/sound/normal1/00001", bank), write("files/sound/normal2/00001", bank);
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
        fs::remove_all(mods);
        SKIP("SDL's sound does not start here");
    }
    {
        gt3r::Vfs vfs(nullptr);
        vfs.scan_mods(mods.string(), nullptr);
        gt3r::VoiceMixer mixer;
        audio::SoundDriver driver(mixer);
        audio::RaceSound race(vfs, mixer, driver, nullptr, audio::RaceSoundTables::flat());
        bool capturing = false;
        race.enable_live_engine({[] { return u32(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK); }, [] { return 1.0f; }, [&] { return capturing; }});
        CHECK(race.add_car(1, 0) && race.add_car(1, 0));
        CHECK(race.live_engine() != nullptr && race.car(1).live() == nullptr);
        std::vector<audio::CarSoundState> cars(2);
        for (auto& s : cars) s.rpm = 4000, s.throttle = 1, s.torque_full = 3, s.torque_friction = 1, s.position = {0, 0, 5};
        const auto step = [&] {
            for (int i = 0; i < 30; ++i) race.update(cars, audio::SoundListener{}, 0);
            return race.car(0).report();
        };
        const audio::LiveEngine* live = race.live_engine();
        auto r = step();
        CHECK(r.live && r.engine_gain == 0 && r.exhaust_gain == 0 && live->levels().exhaust_left > 0);
        CHECK(!race.car(1).report().live && race.car(1).report().exhaust_gain > 0);
        capturing = true;
        r = step();
        CHECK(!r.live && r.engine_gain > 0 && r.exhaust_gain > 0 && race.live_engine() == nullptr);
        CHECK(live->levels().exhaust_left == 0 && live->levels().engine_left == 0);
        capturing = false;
        r = step();
        CHECK(r.live && r.exhaust_gain == 0 && race.live_engine() == live && live->levels().exhaust_left > 0);

        // By its label a car has its own file, the one for its muffler where there is one; without one, its bank's.
        const auto first = [&](const std::string& label, int muffler, const std::string& own = {}) {
            audio::RaceSound other(vfs, mixer, driver, nullptr, audio::RaceSoundTables::flat());
            other.enable_live_engine({[] { return u32(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK); }, [] { return 1.0f; }, [] { return false; }});
            audio::CarSoundFiles files;
            files.id = 1, files.muffler = muffler, files.engine = "sound/engine/00001";
            files.exhaust = "sound/normal" + std::to_string(muffler) + "/00001", files.mod_exhaust = own;
            other.add_car(label, files);
            return other.live_engine_path();
        };
        CHECK(first("one", 0) == "sound/live/one/0" && first("one", 1) == "sound/live/one/0" && first("one", 2) == "sound/live/one/2");
        CHECK(first("two", 0) == "sound/normal0_live/00001" && first("two", 1).empty());
        // (a mod car with a bank of its own keeps it, unless a live sound has its label)
        const std::string own = (mods / "m/files/sound/normal1/00001").string();
        CHECK(first("two", 0, own).empty() && first("one", 0, own) == "sound/live/one/0");
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
    fs::remove_all(mods);
}

// A recorded run's live engine sound: no device is opened, and the recorder's samples are the engine's own, a frame at a
// time, added to what is there at the effects volume and held to 16 bits.
TEST(live_engine_recorded) {
    const auto spec = audio::parse_live_engine(kFour);
    CHECK(spec.has_value());
    if (!spec) return;
    const auto tap = std::make_shared<audio::LiveEngineTap>();
    const auto taken = std::make_shared<audio::LiveEngine>(*spec), alone = std::make_shared<audio::LiveEngine>(*spec);
    float volume = 1;
    bool device_asked = false;
    audio::engine_synth::Running running;
    running.rpm0 = running.rpm1 = 4000, running.load = 1, running.charge = 1;
    const audio::LiveEngine::Levels levels{0.5f, 0.5f, 0.5f, 0.5f};
    constexpr size_t kFrame = 800;
    constexpr float kGain = gt3r::VoiceMixer::kOutputTrim * 120.0f / 127.0f * 32768.0f;
    std::vector<s16> out(kFrame * 2);
    std::vector<float> want(kFrame * 2);
    {
        audio::LiveEngineOutput output(taken, {[&] { return device_asked = true, u32(0); }, [&] { return volume; }, {}, tap});
        CHECK(output.ok());
        int wrong = 0, loudest = 0;
        for (int f = 0; f < 60; ++f) {
            volume = f < 30 ? 1.0f : 0.5f;
            output.follow();
            taken->set(running, levels), alone->set(running, levels);
            std::fill(out.begin(), out.end(), s16(100));
            tap->add(out.data(), kFrame);
            alone->render(want.data(), int(kFrame));
            for (size_t i = 0; i < out.size(); ++i) {
                const long w = std::clamp(std::lround(100.0f + want[i] * kGain * volume), -32768L, 32767L);
                wrong += std::abs(int(out[i]) - int(w)) > 1;
                loudest = std::max(loudest, std::abs(int(out[i]) - 100));
            }
        }
        CHECK(wrong == 0 && loudest > 500);
        CHECK(!device_asked);
        CHECK(taken->rendered() == 60 * kFrame);
    }
    // (its race over, nothing is added)
    std::fill(out.begin(), out.end(), s16(7));
    tap->add(out.data(), kFrame);
    CHECK(std::all_of(out.begin(), out.end(), [](s16 v) { return v == 7; }));
}

// A car with a mod's off-load banks and a live engine sound: the live sound stands in for the off-load banks too.
TEST(live_engine_with_off_load_banks) {
    const auto bank = [] {
        auto b = std::make_shared<gt3r::sound::EngineBank>();
        gt3r::sound::EngineLayer l;
        l.base_rpm = 4000, l.lo_rpm = 0, l.hi_rpm = 32767, l.volume = 0x3FFF, l.pitch = 0x1000;
        b->layers.push_back(l);
        Bytes data(64, 0);
        data[1] = 0x06, data[16 + 1] = 0x02, data[32 + 1] = 0x03;
        b->adpcm = std::make_shared<const Bytes>(std::move(data));
        return std::shared_ptr<const gt3r::sound::EngineBank>(std::move(b));
    }();
    gt3r::Vfs vfs(nullptr);
    gt3r::VoiceMixer mixer;
    auto mix = std::make_shared<audio::RaceMix>();
    mix->tables.params.engine_level = mix->tables.params.exhaust_level = 1.0f;
    auto banks = std::make_shared<audio::EngineBanks>();
    for (const char* path : {"sound/engine/00001", "sound/normal0/00001", "sound/engine_off/00001", "sound/normal0_off/00001"}) (*banks)[path] = bank;
    (*banks)["sound/roadnoiz.es"] = nullptr;
    audio::CarSound car(vfs, mixer);
    car.share_banks(banks);
    car.set_mix(mix);
    CHECK(car.load(1, 0));
    CHECK(car.engine_off().loaded() && car.exhaust_off().loaded());
    audio::CarSoundState s;
    s.rpm = 4000, s.throttle = 0, s.torque_full = 3, s.torque_friction = 1;
    for (int i = 0; i < 30; ++i) car.update(s, audio::SoundListener{}, true);
    CHECK(car.report().engine_off_gain > 0 && car.report().exhaust_off_gain > 0); // (off the load, the off-load banks play)
    const auto spec = audio::parse_live_engine(kFour);
    CHECK(spec.has_value());
    if (!spec) return;
    auto live = std::make_shared<audio::LiveEngine>(*spec);
    car.set_live(live);
    for (int i = 0; i < 30; ++i) car.update(s, audio::SoundListener{}, true);
    const audio::CarSound::Report r = car.report();
    CHECK(r.live && r.engine_gain == 0 && r.exhaust_gain == 0 && r.engine_off_gain == 0 && r.exhaust_off_gain == 0);
    CHECK(live->levels().exhaust_left != 0 || live->levels().exhaust_right != 0);
    car.set_live(nullptr);
    for (int i = 0; i < 30; ++i) car.update(s, audio::SoundListener{}, true);
    CHECK(!car.report().live && car.report().engine_off_gain > 0 && car.report().exhaust_off_gain > 0);
}

TEST(live_engine_note_edits) {
    using audio::engine_synth::NoteEdits;
    std::string why;
    const std::string edited = std::string(kFour) + "edit_1 = 300 -12 medium fixed\nedit_2 =  2   6 wide  revs\nedit_4 = 1500 -90 narrow fixed\nedit_5 = 1 1 medium fixed\n";
    const auto spec = audio::parse_live_engine(edited, &why);
    CHECK(spec.has_value());
    if (!spec) return;
    CHECK(spec->edits.size() == 3);
    if (spec->edits.size() != 3) return;
    CHECK(spec->edits[0].at == 300 && spec->edits[0].gain == -12 && spec->edits[0].q == 5 && !spec->edits[0].follows);
    CHECK(spec->edits[1].at == 2 && spec->edits[1].gain == 6 && spec->edits[1].q == 1.6 && spec->edits[1].follows);
    CHECK(spec->edits[2].gain == NoteEdits::kOut && spec->edits[2].q == 16);
    for (const char* line : {"edit_1 = 300 -12 medium", "edit_1 = 300 -12 medium fixed 4", "edit_1 = 0 -12 medium fixed", "edit_2 = 300 loud medium fixed",
                             "edit_3 = 300 -12 thin fixed", "edit_1 =", "edit_1 = 300 -12 medium sometimes"})
        CHECK(!audio::parse_live_engine(std::string(kFour) + line + "\n", &why) && why.starts_with("edit_"));

    // As the game plays it, at steady revs: the firing note (twice a turn) taken out is gone from the sound, and the
    // engine at other revs still has it out, for it follows them.
    const auto level = [](const audio::LiveEngineSpec& s, double rpm) {
        audio::LiveEngine engine(s);
        audio::engine_synth::Running r;
        r.rpm0 = r.rpm1 = rpm, r.idle = 800, r.limit = 7000, r.load = r.charge = 1, r.fuel = true;
        audio::LiveEngine::Levels levels;
        levels.exhaust_left = levels.exhaust_right = levels.engine_left = levels.engine_right = 1;
        std::vector<float> out, step(2 * 800);
        for (int i = 0; i < 90; ++i) {
            engine.set(r, levels);
            engine.render(step.data(), 800);
            if (i >= 30) out.insert(out.end(), step.begin(), step.end());
        }
        const double w = 2 * std::acos(-1.0) * (2 * rpm / 60) / audio::LiveEngine::kRate;
        double c = 0, d = 0;
        for (size_t k = 0; k < out.size() / 2; ++k) c += out[2 * k] * std::cos(w * double(k)), d += out[2 * k] * std::sin(w * double(k));
        return std::hypot(c, d) / double(out.size() / 2);
    };
    const auto plain = audio::parse_live_engine(kFour, &why), out = audio::parse_live_engine(std::string(kFour) + "edit_1 = 2 -40 wide revs\n", &why);
    CHECK(plain && out);
    if (!plain || !out) return;
    for (double rpm : {3000.0, 5400.0}) CHECK(level(*plain, rpm) > 0.01 && level(*out, rpm) < 0.02 * level(*plain, rpm));
}

TEST(live_engine_player_levels) {
    // The player's levels over the file's: as it is, sample for sample, with none; the whole in decibels; each part alone.
    const auto spec = audio::parse_live_engine(std::string(kFour) + "volume = 0.5\nintake = 1\nintake_kind = port_street\nchargers = 1\nboost = 1.2\nturbo = 1\nblower = roots\nspool_volume = 0.6\nblower_volume = 0.6\n");
    CHECK(spec.has_value());
    if (!spec) return;
    audio::engine_synth::Running running;
    running.rpm0 = running.rpm1 = 5000, running.load = running.charge = 1, running.idle = 800, running.limit = 7000;
    const auto heard = [&](const audio::LiveMix* mix, const audio::LiveEngine::Levels& levels, const audio::LiveMix* then = nullptr) {
        audio::LiveEngine live(*spec);
        if (mix) live.set_mix(*mix);
        std::vector<float> step(2 * 800), all;
        for (int i = 0; i < 60; ++i) {
            if (then && i == 20) live.set_mix(*then);
            live.set(running, levels);
            live.render(step.data(), 800);
            if (i >= 40) all.insert(all.end(), step.begin(), step.end());
        }
        return all;
    };
    const audio::LiveEngine::Levels pipe{0.2f, 0.2f, 0, 0}, engine{0, 0, 0.2f, 0.2f};
    const audio::LiveMix same, quiet{.decibels = -6}, no_exhaust{.exhaust = 0}, no_direct{.intake = 0, .turbo = 0, .blower = 0}, no_whine{.blower = 0}, no_whistle{.turbo = 0};
    const auto file_pipe = heard(nullptr, pipe), file_engine = heard(nullptr, engine);
    CHECK(rms(file_pipe, 0) > 1e-3 && rms(file_engine, 0) > 1e-4);
    CHECK(heard(&same, pipe) == file_pipe && heard(&same, engine) == file_engine);
    CHECK(near(rms(heard(&quiet, pipe), 0) / rms(file_pipe, 0), std::pow(10.0, -6 / 20.0), 1e-3));
    CHECK(rms(heard(&no_exhaust, pipe), 0) < 1e-3 * rms(file_pipe, 0) && heard(&no_exhaust, engine) == file_engine);
    CHECK(rms(heard(&no_direct, engine), 0) < 1e-2 * rms(file_engine, 0) && heard(&no_direct, pipe) == file_pipe);
    CHECK(heard(&no_whine, engine) != file_engine && heard(&no_whistle, engine) != file_engine);
    // Changed as it plays.
    CHECK(near(rms(heard(&same, pipe, &quiet), 0) / rms(file_pipe, 0), std::pow(10.0, -6 / 20.0), 2e-2));
}
