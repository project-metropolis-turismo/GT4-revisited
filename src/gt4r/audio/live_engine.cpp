#include "gt4r/audio/live_engine.h"

#include "gt4r/audio/car_sound.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <map>
#include <utility>

namespace gt4r::audio {

namespace {

using namespace engine_synth;

// (2: a rotary's, which a build that does not know them passes over)
constexpr std::string_view kMagic = "live engine sound 1", kMagic2 = "live engine sound 2";
// The audio thread: the samples in a step of the game, and how long after the game's last step the sound fades out.
constexpr int kStep = LiveEngine::kRate / 60, kStale = LiveEngine::kRate / 4;
// The throttle follows the pedal in about this long, seconds.
constexpr s16 kOpenRoadReverb = 4095; // the reverb's depth outside the tunnels (course_sound.h: 0.125)
constexpr double kEase = 0.015;

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool number(std::string_view s, double& v) {
    s = trim(s);
    if (s.empty()) return false;
    const std::string copy(s);
    char* end = nullptr;
    v = std::strtod(copy.c_str(), &end);
    return end == copy.c_str() + copy.size() && std::isfinite(v);
}

bool numbers(std::string_view s, std::vector<double>& v) {
    v.clear();
    s = trim(s);
    while (!s.empty()) {
        const size_t space = s.find_first_of(" \t");
        double x;
        if (!number(s.substr(0, space), x)) return false;
        v.push_back(x);
        s = space == std::string_view::npos ? std::string_view() : trim(s.substr(space));
    }
    return true;
}

// A word's place in a list of words, -1 when it is not one of them.
int word(std::string_view s, std::initializer_list<std::string_view> words) {
    s = trim(s);
    int i = 0;
    for (std::string_view w : words) {
        if (s == w) return i;
        ++i;
    }
    return -1;
}

// The full engine's parts from its lines, "gas_" before each name. None, with `why` set, for a line that does not read.
std::optional<EngineParts> read_gas_parts(const std::map<std::string, std::string, std::less<>>& lines, std::string& why) {
    EngineParts p;
    std::vector<double> v;
    // A line of some figures, each to be over 0 and no more than `most`.
    const auto line = [&](const char* name, std::initializer_list<double*> into, double most) {
        const auto it = lines.find(name);
        if (it == lines.end() || !why.empty()) return;
        if (!numbers(it->second, v) || v.size() != into.size() || std::any_of(v.begin(), v.end(), [&](double x) { return !(x > 0) || x > most; })) {
            why = std::string(name) + ": not read";
            return;
        }
        size_t i = 0;
        for (double* to : into) *to = v[i++];
    };
    // A curve: pairs, the first of each going one way.
    const auto curve = [&](const char* name, std::vector<CurvePoint>& into, bool down, size_t most) {
        const auto it = lines.find(name);
        if (it == lines.end() || !why.empty()) return;
        std::vector<CurvePoint> points;
        bool good = numbers(it->second, v) && v.size() >= 4 && v.size() % 2 == 0 && v.size() <= 2 * most;
        for (size_t i = 0; good && i < v.size(); i += 2) {
            good = i == 0 || (down ? v[i] < v[i - 2] : v[i] > v[i - 2]);
            points.push_back({v[i], v[i + 1]});
        }
        // (a cam's goes from its opening, over 0 degrees, to its full lift, at 0)
        if (good && down) good = points.back().x == 0 && points.back().y > 0;
        if (good) into = points;
        else why = std::string(name) + ": not read";
    };
    line("gas_cylinder", {&p.bore, &p.stroke, &p.rod, &p.compression}, 30);
    line("gas_exhaust_valves", {&p.exhaust_opens, &p.exhaust_closes, &p.exhaust_lift, &p.exhaust_valve, &p.exhaust_flow}, 120);
    line("gas_intake_valves", {&p.intake_opens, &p.intake_closes, &p.intake_lift, &p.intake_valve, &p.intake_flow}, 120);
    curve("gas_exhaust_cam", p.exhaust_cam, true, 16), curve("gas_intake_cam", p.intake_cam, true, 16);
    curve("gas_valve_flow", p.valve_flow, false, 32), curve("gas_spark", p.spark, false, 32);
    line("gas_port", {&p.port_length, &p.port_from, &p.port_to}, 1);
    line("gas_tubes", {&p.tube_width, &p.tube[0], &p.tube[1], &p.tube[2], &p.tube[3]}, 2);
    line("gas_intake", {&p.runner, &p.runner_width, &p.plenum, &p.throttle_width, &p.air_box}, 2);
    line("gas_uneven", {&p.uneven_burn, &p.uneven_fill}, 5);
    line("gas_idle_uneven", {&p.idle_burn, &p.idle_charge}, 10);
    line("gas_rush", {&p.rush}, 10);
    line("gas_slices", {&p.slice, &p.intake_slice}, 0.1);
    if (const auto it = lines.find("gas_fires"); it != lines.end() && why.empty()) {
        if (numbers(it->second, v) && v.size() == 4 && std::all_of(v.begin(), v.end(), [](double x) { return x >= 0 && x < 720; })) std::copy(v.begin(), v.end(), p.fires.begin());
        else why = "gas_fires: not read";
    }
    if (const auto it = lines.find("gas_idle"); it != lines.end() && why.empty()) {
        if (numbers(it->second, v) && v.size() == 2 && v[0] > 0 && v[0] < 0.5 && std::abs(v[1]) <= 60) p.idle_throttle = v[0], p.idle_spark = v[1];
        else why = "gas_idle: not read";
    }
    if (!why.empty()) return std::nullopt;
    p.slice = std::max(p.slice, 0.005), p.intake_slice = std::max(p.intake_slice, 0.005);
    if (p.rod < p.stroke || p.compression < 4 || p.stroke > 0.3 || p.bore > 0.3) return why = "gas_cylinder: not an engine's", std::nullopt;

    // The exhaust from the collector on: gas_exhaust_1, 2 and so on.
    std::vector<EngineParts::Piece> pieces;
    double length = *std::max_element(p.tube.begin(), p.tube.end()) * 4;
    for (int i = 1; i <= 16; ++i) {
        const std::string name = "gas_exhaust_" + std::to_string(i);
        const auto it = lines.find(name);
        if (it == lines.end()) break;
        const std::string_view rest = trim(it->second);
        const size_t space = rest.find_first_of(" \t");
        const int kind = word(rest.substr(0, space), {"pipe", "cone", "catalyst", "perforated", "box"});
        constexpr size_t kFigures[] = {2, 3, 2, 3, 1}; // (length, width, and a cone's or a shell's other width; a box's volume)
        if (kind < 0 || space == std::string_view::npos || !numbers(rest.substr(space), v) || v.size() != kFigures[kind] ||
            std::any_of(v.begin(), v.end(), [](double x) { return !(x > 0) || x > 8; })) return why = name + ": not read", std::nullopt;
        const bool box = kind == EngineParts::Piece::Box;
        if ((!box && (v[1] < 0.01 || v[1] > 0.3 || (v.size() > 2 && v[2] > 0.5))) || (kind == EngineParts::Piece::Perforated && v[2] <= v[1]) || (box && (v[0] > 0.2 || pieces.empty() || pieces.back().kind == EngineParts::Piece::Box)))
            return why = name + ": not a pipe's", std::nullopt;
        pieces.push_back({EngineParts::Piece::Kind(kind), v[0], v.size() > 1 ? v[1] : 0, v.size() > 2 ? v[2] : 0});
        if (!box) length += v[0];
    }
    if (!pieces.empty()) p.exhaust = std::move(pieces);
    if (p.exhaust.back().kind == EngineParts::Piece::Box) return why = "gas_exhaust: ends in a box", std::nullopt;
    if (length / p.slice > 1200) return why = "gas_exhaust: too long for its slices", std::nullopt;
    return p;
}

} // namespace

std::optional<LiveEngineSpec> parse_live_engine(std::string_view text, std::string* why) {
    const auto fail = [&](std::string reason) -> std::optional<LiveEngineSpec> {
        if (why) *why = std::move(reason);
        return std::nullopt;
    };
    std::map<std::string, std::string, std::less<>> lines;
    bool first = true;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        if (const size_t hash = line.find('#'); hash != std::string_view::npos) line = line.substr(0, hash);
        line = trim(line);
        if (line.empty()) continue;
        if (first) {
            if (line != kMagic && line != kMagic2) return fail("not a live engine sound's file");
            first = false;
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) return fail("a line without '=': " + std::string(line));
        lines[std::string(trim(line.substr(0, eq)))] = std::string(trim(line.substr(eq + 1)));
    }
    if (first) return fail("not a live engine sound's file");

    LiveEngineSpec spec;
    std::string bad;
    // Each reads a line when it is there; a line that does not read is remembered.
    const auto real = [&](std::string_view name, double& v) {
        if (const auto it = lines.find(name); it != lines.end() && !number(it->second, v)) bad = std::string(name);
    };
    const auto whole = [&](std::string_view name, int& v) {
        double x = v;
        real(name, x);
        v = int(std::lround(std::clamp(x, -1e6, 1e6)));
    };
    const auto flag = [&](std::string_view name, bool& v) {
        double x = v ? 1 : 0;
        real(name, x);
        v = x != 0;
    };
    const auto list = [&](std::string_view name, std::vector<double>& v) {
        if (const auto it = lines.find(name); it != lines.end() && !numbers(it->second, v)) bad = std::string(name);
    };
    const auto choice = [&](std::string_view name, std::initializer_list<std::string_view> words, int& v) {
        if (const auto it = lines.find(name); it != lines.end()) {
            const int i = word(it->second, words);
            if (i < 0) bad = std::string(name);
            else v = i;
        }
    };

    // The cylinders.
    Layout& l = spec.layout;
    std::vector<double> sides;
    list("angles", l.angles), list("sides", sides), list("strength", l.strength), list("header", l.header);
    real("pipe", l.pipe), real("burble", l.burble), real("lopsided", l.lopsided);
    const size_t count = l.angles.size();
    if (count == 0 || count > 16) return fail("angles: 1 to 16 cylinders");
    if (sides.empty()) sides.assign(count, 1);
    if (l.strength.empty()) l.strength.assign(count, 1);
    if (l.header.empty()) l.header.assign(count, 0.5);
    if (sides.size() != count || l.strength.size() != count || l.header.size() != count) return fail("sides, strength and header: one for each cylinder");
    for (double s : sides) l.sides.push_back(int(std::lround(std::clamp(s, 0.0, 64.0))));
    for (double& h : l.header) h = std::clamp(h, 0.05, 3.0);
    for (double& s : l.strength) s = std::clamp(s, 0.0, 4.0);
    whole("rotors", l.rotors);
    if (l.rotors < 0 || (l.rotors > 0 && count != 3 * size_t(l.rotors))) return fail("rotors: three chambers to each");
    l.pipe = std::clamp(l.pipe, 0.0, 10.0), l.burble = std::clamp(l.burble, 0.0, 1.0), l.lopsided = std::clamp(l.lopsided, 0.0, 1.0);

    // The engine as built.
    Build& b = spec.build;
    int blower = 0, ports = int(b.ports);
    real("displacement", b.displacement), real("ratio", b.ratio), whole("valves", b.valves), real("cam", b.cam);
    real("compression", b.compression), real("boost", b.boost), flag("turbo", b.turbo), whole("turbos", b.turbos);
    real("turbo_size", b.turbo_size), whole("turbo_blades", b.turbo_blades), real("turbo_second", b.second), real("turbo_dip", b.dip), choice("blower", {"none", "roots", "roots2", "screw", "roots2up", "roots2road"}, blower);
    choice("ports", {"side", "periphery", "bridge", "race"}, ports);
    b.blower = Blower(blower), b.ports = Ports(ports);
    b = complete(b);

    // How it is heard.
    Sound& s = spec.sound;
    int crossed = 0, lift = 0, intake = int(s.intake), bursts = int(s.bursts);
    real("jitter", s.jitter), real("uneven", s.uneven), real("chop", s.chop), real("idles", s.idles), real("top", s.top), real("edge", s.edge), real("low", s.low);
    real("far_side", s.sides), real("apart", s.apart), real("air", s.air), real("off", s.off), real("loudness", s.loudness);
    real("steepen", s.steepen), flag("exhaust", s.exhaust_on), real("exhaust_volume", s.exhaust_volume), real("turbine", s.turbine);
    choice("crossed", {"none", "balance", "x"}, crossed), choice("lift", {"recirculating", "valve", "flutter"}, lift);
    flag("intake", s.intake_on), real("intake_volume", s.intake_volume);
    choice("intake_kind", {"carburetor", "carburetors", "port_street", "port_race", "direct_street", "direct_race", "throttles_street", "throttles_box", "throttles_long", "throttles_race"}, intake);
    real("runner", s.runner), flag("unequal", s.unequal), flag("plastic", s.plastic), real("suction", s.suction);
    flag("chargers", s.turbo_on), real("spool_volume", s.spool_volume);
    s.blower_volume = s.spool_volume; // (a file without its own has one volume for both)
    real("blower_volume", s.blower_volume), real("handover", s.handover), real("blowoff_volume", s.blowoff_volume), real("lift_tone", s.lift_tone);
    choice("chop_kind", {"short", "messy", "long", "angry"}, bursts);
    s.bursts = engine_synth::Chop(bursts), s.crossed = Crossed(crossed), s.lift = Lift(lift), s.intake = Intake(intake);
    s.jitter = std::clamp(s.jitter, 0.0, 1.0), s.uneven = std::clamp(s.uneven, 0.0, 2.0), s.chop = std::clamp(s.chop, 0.0, 1.0), s.idles = std::clamp(s.idles, 0.0, 4000.0), s.top = std::clamp(s.top, 100.0, 20000.0);
    s.edge = std::clamp(s.edge, 0.0, 1.0), s.low = std::clamp(s.low, 0.0, 1.0), s.sides = std::clamp(s.sides, -1.0, 1.0);
    s.apart = std::clamp(s.apart, 0.0, 5.0), s.air = std::clamp(s.air, 0.0, 1.0), s.off = std::clamp(s.off, 0.0, 1.0);
    s.loudness = std::clamp(s.loudness, 0.0, 0.5), s.steepen = std::clamp(s.steepen, 0.0, 3.0);
    s.exhaust_volume = std::clamp(s.exhaust_volume, 0.0, 2.0), s.turbine = std::clamp(s.turbine, 0.0, 1.0);
    s.intake_volume = std::clamp(s.intake_volume, 0.0, 2.0), s.runner = std::clamp(s.runner, 0.05, 1.0), s.suction = std::clamp(s.suction, 0.0, 2.0);
    s.spool_volume = std::clamp(s.spool_volume, 0.0, 2.0), s.blower_volume = std::clamp(s.blower_volume, 0.0, 2.0), s.handover = std::clamp(s.handover, 1000.0, 12000.0), s.blowoff_volume = std::clamp(s.blowoff_volume, 0.0, 2.0);
    s.lift_tone = std::clamp(s.lift_tone, 0.1, 4.0);

    // The exhaust.
    PipeSpec& p = spec.pipe;
    int shape = 0, metal = 0;
    real("exhaust_length", p.length), real("exhaust_diameter", p.diameter), whole("converters", p.cats), real("bends", p.bends);
    choice("shape", {"plain", "step", "megaphone", "narrow"}, shape), choice("metal", {"steel", "worn", "titanium"}, metal);
    p.shape = Shape(shape), p.metal = Metal(metal);
    if (const auto it = lines.find("silencers"); it != lines.end()) {
        std::string_view rest = trim(it->second);
        for (int i = 0; i < 3 && !rest.empty(); ++i) {
            const size_t space = rest.find_first_of(" \t");
            const int kind = word(rest.substr(0, space), {"none", "through", "chamber", "resonator"});
            if (kind < 0) bad = "silencers";
            else p.silencers[size_t(i)] = Silencer(kind);
            rest = space == std::string_view::npos ? std::string_view() : trim(rest.substr(space));
        }
    }
    p.length = std::clamp(p.length, 0.3, 8.0), p.diameter = std::clamp(p.diameter, 0.02, 0.15), p.cats = std::clamp(p.cats, 0, 2);
    p.bends = std::clamp(p.bends, 0.0, 12.0);

    // The full engine's parts.
    const bool gas = std::any_of(lines.begin(), lines.end(), [](const auto& line) { return line.first.starts_with("gas_"); });
    if (gas) {
        if (count != 4 || l.rotors > 0) return fail("gas_: a four-cylinder engine's");
        std::string reason;
        spec.gas = read_gas_parts(lines, reason);
        if (!spec.gas) return fail(reason);
        real("gas_volume", spec.gas_volume), real("gas_level", spec.gas_level), real("gas_intake_volume", spec.gas_intake);
        spec.gas_volume = std::clamp(spec.gas_volume, 0.0, 16.0), spec.gas_level = std::clamp(spec.gas_level, 0.0, 16.0);
        spec.gas_intake = std::clamp(spec.gas_intake, 0.0, 16.0);
    }

    // The edits by note: "<note> <dB> <narrow | medium | wide> <fixed | revs>".
    for (int i = 1; i <= NoteEdits::kMost; ++i) {
        const std::string name = "edit_" + std::to_string(i);
        const auto it = lines.find(name);
        if (it == lines.end()) continue;
        std::array<std::string_view, 4> parts;
        std::string_view rest = trim(it->second);
        for (std::string_view& part : parts) {
            const size_t space = rest.find_first_of(" \t");
            part = rest.substr(0, space);
            rest = space == std::string_view::npos ? std::string_view() : trim(rest.substr(space));
        }
        NoteEdit e;
        const int width = word(parts[2], {"narrow", "medium", "wide"}), follows = word(parts[3], {"fixed", "revs"});
        if (!number(parts[0], e.at) || !number(parts[1], e.gain) || !(e.at > 0) || width < 0 || follows < 0 || !rest.empty()) {
            bad = name;
            continue;
        }
        e.gain = std::clamp(e.gain, NoteEdits::kOut, NoteEdits::kRaised);
        e.q = width == 0 ? 16 : width == 1 ? 5 : 1.6;
        e.follows = follows == 1;
        spec.edits.push_back(e);
    }

    real("volume", spec.volume), real("level", spec.level), real("level_rpm", spec.level_rpm);
    real("wind", spec.wind), real("gear_whine", spec.gear_whine), real("tires", spec.tires), real("course", spec.course), real("raise", spec.raise);
    spec.wind = std::clamp(spec.wind, 0.0, 1.0), spec.gear_whine = std::clamp(spec.gear_whine, 0.0, 1.0), spec.tires = std::clamp(spec.tires, 0.0, 1.0);
    spec.course = std::clamp(spec.course, 0.0, 1.0), spec.raise = std::clamp(spec.raise, 0.0, 1.0);
    spec.volume = std::clamp(spec.volume, 0.0, 16.0);
    spec.level = std::clamp(spec.level, 0.0, 16.0), spec.level_rpm = std::clamp(spec.level_rpm, 0.0, 30000.0);
    if (!bad.empty()) return fail(bad + ": not read");
    return spec;
}

LiveEngineSpec with_turbine_kit(LiveEngineSpec spec, int sold, int fitted) {
    Build& b = spec.build;
    if (fitted <= 0 || fitted == sold) return spec;
    spec.gas.reset();
    if (sold > 0 && b.turbo && b.boost > 0) {
        const double boost = std::min(3.0, b.boost * double(fitted) / sold);
        // (a turbo's size is the air it moves: the engine's, times the pressure it is fed at)
        b.turbo_size *= (1 + boost) / (1 + b.boost);
        b.boost = boost;
    } else if (!b.turbo) {
        b.turbo = true;
        b.turbos = 1;
        b.boost = std::max(b.boost, std::min(3.0, fitted * 0.1));
        b.turbo_size = 0; // (from the displacement and the boost)
        if (spec.sound.lift == Lift::Recirculating) spec.sound.lift = Lift::Valve;
    } else return spec;
    b = complete(b);
    return spec;
}

std::string live_engine_file(const std::string& exhaust_bank) {
    const size_t slash = exhaust_bank.rfind('/');
    return slash == std::string::npos ? std::string() : exhaust_bank.substr(0, slash) + "_live" + exhaust_bank.substr(slash);
}

std::vector<std::string> live_engine_files(const std::string& label, int muffler) {
    const auto fits = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; };
    if (label.empty() || !std::all_of(label.begin(), label.end(), fits)) return {};
    std::vector<std::string> files;
    if (muffler > 0 && muffler <= 3) files.push_back("sound/live/" + label + "/" + std::to_string(muffler));
    files.push_back("sound/live/" + label + "/0");
    return files;
}

double bank_loudness(const gt3r::sound::EngineBank& bank, double rpm) {
    std::vector<std::pair<double, double>> at; // (revs and loudness, by their logarithms)
    for (size_t i = 0; i < bank.layers.size(); ++i) {
        const auto& layer = bank.layers[i];
        const std::vector<s16> pcm = bank.decode_layer(i).pcm;
        double sum = 0;
        for (const s16 v : pcm) sum += double(v) * v;
        const double rms = pcm.empty() ? 0 : std::sqrt(sum / double(pcm.size())) / 32768;
        at.push_back({std::log(std::max(1.0, double(layer.base_rpm))), std::log(std::max(1e-4, rms * std::abs(double(layer.volume)) / 0x3FFF))});
    }
    if (at.empty()) return 0;
    std::sort(at.begin(), at.end());
    const double x = std::log(std::max(1.0, rpm));
    if (x <= at.front().first) return std::exp(at.front().second);
    for (size_t i = 1; i < at.size(); ++i)
        if (x <= at[i].first) {
            const double span = at[i].first - at[i - 1].first, w = span > 0 ? (x - at[i - 1].first) / span : 1;
            return std::exp(at[i - 1].second + w * (at[i].second - at[i - 1].second));
        }
    return std::exp(at.back().second);
}

LiveEngineSpec matched(LiveEngineSpec spec, const gt3r::sound::EngineBank* engine, const gt3r::sound::EngineBank* exhaust) {
    if (spec.level <= 0 || spec.level_rpm <= 0) return spec;
    const double own = std::hypot(engine ? bank_loudness(*engine, spec.level_rpm) : 0, exhaust ? bank_loudness(*exhaust, spec.level_rpm) : 0);
    if (own <= 0) return spec;
    const double raised = own < kLoudBank ? own * std::pow(kLoudBank / own, spec.raise) : own;
    spec.volume = std::clamp(spec.volume * raised / spec.level, 0.0, 16.0);
    if (spec.gas_level > 0) spec.gas_volume = std::clamp(spec.gas_volume * raised / spec.gas_level, 0.0, 16.0);
    return spec;
}

engine_synth::Running live_running(const CarSoundState& car) {
    Running r;
    r.idle = car.idle_rpm > 0 ? car.idle_rpm : 900;
    r.limit = car.rev_limit > r.idle ? car.rev_limit : 8000;
    const double rpm = std::max<double>(car.rpm, 0.5 * r.idle);
    const double pedal = std::clamp<double>(car.engine_throttle >= 0 ? car.engine_throttle : car.throttle, 0, 1);
    const bool shifting = car.clutch == 3, locked = car.clutch == 1;
    // What holds the idle with the clutch open: the throttle that balances the friction there, more below it.
    const double sum = double(car.torque_full) + car.torque_friction;
    const double hold = locked || sum <= 0 ? 0 : std::clamp(car.torque_friction / sum + (4 * (r.idle - rpm)) / r.idle, 0.0, 1.0);
    const double asked = shifting ? 0 : pedal; // (the throttle is lifted through a gear change)
    const double opening = car.fuel_cut ? 0 : std::max(asked, rpm < 1.5 * r.idle ? hold : 0);
    r.rpm0 = r.rpm1 = rpm;
    r.load = car.fuel_cut ? 0 : asked;
    r.fuel = !car.fuel_cut && !shifting && (opening > 0.02 || rpm < 1.5 * r.idle);
    r.charge = r.fuel ? opening : 0;
    return r;
}

engine_synth::GasPlayer::Drive live_drive(const CarSoundState& car) {
    const Running r = live_running(car);
    const bool shifting = car.clutch == 3;
    GasPlayer::Drive d;
    d.rpm = r.rpm1, d.idle = r.idle, d.fuel = !car.fuel_cut && !shifting;
    d.plate = shifting ? 0 : std::clamp<double>(car.engine_throttle >= 0 ? car.engine_throttle : car.throttle, 0, 1);
    return d;
}

engine_synth::Sound mixed(engine_synth::Sound sound, const LiveMix& mix) {
    sound.exhaust_volume *= mix.exhaust, sound.intake_volume *= mix.intake, sound.suction *= mix.suction;
    sound.spool_volume *= mix.turbo, sound.blowoff_volume *= mix.turbo, sound.blower_volume *= mix.blower;
    return sound;
}

LiveEngine::LiveEngine(const LiveEngineSpec& spec, bool in_step)
    : own_(spec.sound), sound_(kRate, spec.layout, spec.build, spec.sound, spec.pipe, 7, spec.edits),
      gas_(spec.gas ? std::make_unique<GasPlayer>(*spec.gas, in_step) : nullptr), volume_(spec.volume), gas_volume_(spec.gas_volume), gas_intake_(float(spec.gas_intake)),
      own_chargers_(spec.sound.turbo_on && sound_.voice().gas().build().boost > 0), wind_(float(spec.wind)), gear_whine_(float(spec.gear_whine)), tires_(float(spec.tires)), course_(float(spec.course)), gain_(float(spec.volume)) {}

void LiveEngine::set(const engine_synth::Running& running, const Levels& levels, float doppler) {
    std::lock_guard lock(mutex_);
    target_ = running, target_levels_ = levels;
    target_pitch_ = std::isfinite(doppler) ? std::clamp(doppler, 0.5f, 2.0f) : 1.0f;
    ++serial_;
}

void LiveEngine::drive(const engine_synth::GasPlayer::Drive& drive) {
    if (gas_) gas_->set(drive, std::max(kStep, asked_.load(std::memory_order_relaxed)));
}

std::optional<engine_synth::GasPlayer::State> LiveEngine::gas_state() const {
    if (!gas_) return std::nullopt;
    return gas_->state();
}

LiveEngine::Load LiveEngine::load() const {
    const auto gas = gas_state();
    if (gas && gas->asked != engine_synth::GasDetail::Off && !gas->gave_up) return {gas->detail, gas->asked, gas->cost, gas->gaps};
    Load simple;
    simple.cost = cost_;
    if (gas && gas->gave_up) simple.asked = gas->asked, simple.breaks = gas->gaps;
    return simple;
}

std::string sound_load_text(const std::optional<LiveEngine::Load>& load) {
    if (!load) return "Sound: the game's own";
    using engine_synth::GasDetail;
    const auto name = [](GasDetail d) { return std::string(d == GasDetail::Full ? "Full" : d == GasDetail::Light ? "Light" : "Simple"); };
    std::string text = "Sound CPU " + std::to_string(std::lround(load->cost * 100)) + "% | " + name(load->engine);
    if (load->engine != load->asked) text += " (" + name(load->asked) + " too slow)";
    if (load->asked != GasDetail::Off) text += " | " + std::to_string(load->breaks) + (load->breaks == 1 ? " break" : " breaks");
    return text;
}

void LiveEngine::set_mix(const LiveMix& mix) {
    if (gas_) gas_->set_detail(mix.gas);
    std::lock_guard lock(mutex_);
    target_mix_ = mix;
}

void LiveEngine::silence() {
    std::lock_guard lock(mutex_);
    target_levels_ = Levels{};
    ++serial_;
}

LiveEngine::Levels LiveEngine::levels() const {
    std::lock_guard lock(mutex_);
    return target_levels_;
}

float LiveEngine::doppler() const {
    std::lock_guard lock(mutex_);
    return target_pitch_;
}

void LiveEngine::set_reverb(int mode, s16 depth) {
    std::lock_guard lock(mutex_);
    target_reverb_mode_ = mode, target_reverb_depth_ = depth;
}

s16 LiveEngine::reverb_depth() const {
    std::lock_guard lock(mutex_);
    return target_reverb_depth_;
}

// The next block of the engine's own samples. The revs reach the game's over one of its steps; the throttle
// follows the pedal.
void LiveEngine::more(const engine_synth::Running& target) {
    source_at_ = 0, source_count_ = kBlock;
    if (gas_heard_) {
        gas_->read(exhaust_, direct_, kBlock);
        for (int k = 0; k < kBlock; ++k) exhaust_[k] *= mix_.exhaust, direct_[k] *= mix_.intake * gas_intake_;
        rpm_ = target.rpm1, load_ = target.load, charge_ = target.charge; // (where the other goes on from)
        return;
    }
    const double share = rev_glide_ > 0 ? std::min(1.0, double(kBlock) / rev_glide_) : 1.0;
    rev_glide_ = std::max(0, rev_glide_ - kBlock);
    Running r = target;
    r.rpm0 = rpm_, r.rpm1 = rpm_ + (target.rpm1 - rpm_) * share;
    rpm_ = r.rpm1;
    const double ease = std::min(1.0, (double(kBlock) / kRate) / kEase);
    load_ += (target.load - load_) * ease, charge_ += (target.charge - charge_) * ease;
    r.load = load_, r.charge = charge_;
    const auto start = std::chrono::steady_clock::now();
    sound_.render(exhaust_, direct_, kBlock, r);
    spent_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), made_ += kBlock;
    if (made_ >= kRate / 2) cost_ = float(spent_ * kRate / made_), spent_ = 0, made_ = 0;
}

void LiveEngine::render(float* out, int frames) {
    Running target;
    Levels want;
    double pitch;
    unsigned serial;
    int reverb_mode;
    s16 reverb_depth;
    LiveMix mix;
    {
        std::lock_guard lock(mutex_);
        mix = target_mix_;
        target = target_, want = target_levels_, pitch = target_pitch_, serial = serial_;
        reverb_mode = target_reverb_mode_, reverb_depth = target_reverb_depth_;
    }
    if (mix != mix_) mix_ = mix, sound_.voice().set_sound(mixed(own_, mix_));
    const bool gas = gas_ && gas_->heard();
    if (gas_) asked_.store(frames, std::memory_order_relaxed), gas_->expect(frames);
    const double volume = gas ? gas_volume_ : volume_;
    const float gain = mix_.decibels == 0 ? float(volume) : float(volume * std::pow(10.0, mix_.decibels / 20.0));
    if (!started_ || gas != gas_heard_) gain_ = gain;
    gas_heard_ = gas;
    // The reverb as the game's voices have it: a full-scale sample of a voice at the center of the panner is
    // kToMixer in the mixer's own figures, where the reverb unit works.
    // (The gas simulation takes only what a tunnel adds to the open road's: that one's echoes, 40 to 180 ms after each firing, stand
    // apart at idle, as loud as the exhaust between two firings.)
    if (gas) reverb_depth = std::max<s16>(0, s16(reverb_depth - kOpenRoadReverb));
    if (reverb_mode != reverb_.mode() || (reverb_depth && !reverb_.depth_l())) reverb_.set_mode(reverb_mode); // (back from none: with nothing left in it)
    reverb_.set_depth(reverb_depth, reverb_depth);
    const bool wet = reverb_.active();
    constexpr float kToMixer = 32768.0f * 120.0f / 127.0f;
    if (serial != seen_) {
        // (a device that asks for more than a step at a time gets the glide over all it asked for, so the revs
        // rise as a line and not as stairs)
        seen_ = serial, glide_ = rev_glide_ = std::max(kStep, frames), stale_ = 0;
        if (!started_) started_ = true, rpm_ = target.rpm1, load_ = target.load, charge_ = target.charge, pitch_ = pitch;
    }
    rendered_.fetch_add(std::uint64_t(std::max(frames, 0)), std::memory_order_relaxed);
    const auto silent = [](const Levels& l) { return l.exhaust_left == 0 && l.exhaust_right == 0 && l.engine_left == 0 && l.engine_right == 0; };
    // A curve through four samples, read between the second and the third.
    const auto between = [](const float* p, float t) {
        return p[1] + 0.5f * t * (p[2] - p[0] + t * (2 * p[0] - 5 * p[1] + 4 * p[2] - p[3] + t * (3 * (p[1] - p[2]) + p[3] - p[0])));
    };
    for (int done = 0; done < frames;) {
        const int n = std::min(kBlock, frames - done);
        float* o = out + 2 * done;
        done += n;
        // (the game has stopped stepping: a pause, another screen)
        stale_ = std::min(stale_ + n, kStale);
        if (stale_ >= kStale) want = Levels{};
        if (!started_ || (silent(want) && silent(held_))) {
            std::fill(o, o + 2 * n, 0.0f);
            continue;
        }
        // The levels and the Doppler factor reach the game's over one of its steps.
        const double share = glide_ > 0 ? std::min(1.0, double(n) / glide_) : 1.0;
        glide_ = std::max(0, glide_ - n);
        const float f = float(share), next_gain = gain_ + (gain - gain_) * f;
        const Levels next{held_.exhaust_left + (want.exhaust_left - held_.exhaust_left) * f, held_.exhaust_right + (want.exhaust_right - held_.exhaust_right) * f,
                          held_.engine_left + (want.engine_left - held_.engine_left) * f, held_.engine_right + (want.engine_right - held_.engine_right) * f};
        const double next_pitch = pitch_ + (pitch - pitch_) * share;
        for (int k = 0; k < n; ++k) {
            const float a = float(k + 1) / float(n);
            // The engine's own samples are read at the Doppler factor's pace: at 1, each as it is.
            phase_ += pitch_ + (next_pitch - pitch_) * a;
            while (phase_ >= 1) {
                phase_ -= 1;
                if (source_at_ == source_count_) more(target);
                for (int i = 0; i < 3; ++i) last_exhaust_[i] = last_exhaust_[i + 1], last_direct_[i] = last_direct_[i + 1];
                last_exhaust_[3] = exhaust_[source_at_], last_direct_[3] = direct_[source_at_];
                ++source_at_;
            }
            const float v = gain_ + (next_gain - gain_) * a;
            const float t = float(phase_), x = between(last_exhaust_, t) * v, d = between(last_direct_, t) * v;
            const float xl = held_.exhaust_left + (next.exhaust_left - held_.exhaust_left) * a, xr = held_.exhaust_right + (next.exhaust_right - held_.exhaust_right) * a;
            const float el = held_.engine_left + (next.engine_left - held_.engine_left) * a, er = held_.engine_right + (next.engine_right - held_.engine_right) * a;
            float left = x * xl + d * el, right = x * xr + d * er;
            if (wet) {
                s32 back_left, back_right;
                reverb_.process(s32(left * kToMixer), s32(right * kToMixer), back_left, back_right);
                left += float(back_left) / kToMixer, right += float(back_right) / kToMixer;
            }
            o[2 * k] = float(soft_clip(left)), o[2 * k + 1] = float(soft_clip(right));
        }
        held_ = next, pitch_ = next_pitch, gain_ = next_gain;
        // (levels too small to hear are let go, so a silent engine costs nothing)
        const auto small = [](float x) { return std::fabs(x) < 1e-5f; };
        if (silent(want) && small(held_.exhaust_left) && small(held_.exhaust_right) && small(held_.engine_left) && small(held_.engine_right)) held_ = Levels{};
    }
}

} // namespace gt4r::audio
