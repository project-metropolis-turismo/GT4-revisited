#include "gt4r/sim/telemetry.h"

#include "gt4r/sim/session.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace gt4r::sim::telemetry {

namespace {

struct Log {
    std::FILE* file = nullptr;
    bool all = false;
    std::vector<int> cars{0};
    const Session* session = nullptr; // the session of the last rows (a new one: a new run)
    int run = 0;
    long rows = 0;
    ~Log() { if (file) std::fclose(file); }
};

std::atomic<int> marks{0};
std::atomic<double> frame_longest{0.0}; // the longest frame since the last row (ms)
std::atomic<double> frame_fps{0.0};     // the frame rate counter's

// Whether the rows carry the drawing's pace (GT4R_TELEMETRY_FPS set, besides GT4R_TELEMETRY).
bool frames_on() {
    static const bool on = [] { const char* v = std::getenv("GT4R_TELEMETRY_FPS"); return v && *v && *v != '0'; }();
    return on;
}

Log& log() {
    static Log l = [] {
        Log l;
        const char* path = std::getenv("GT4R_TELEMETRY");
        if (!path || !*path) return l;
        l.file = std::fopen(path, "w");
        if (!l.file) {
            std::fprintf(stderr, "telemetry: cannot write %s\n", path);
            return l;
        }
        if (const char* c = std::getenv("GT4R_TELEMETRY_CARS"); c && *c) {
            if (std::string(c) == "all") l.all = true;
            else {
                l.cars.clear();
                for (const char* p = c; *p;) {
                    char* end = nullptr;
                    const long v = std::strtol(p, &end, 10);
                    if (end == p) { ++p; continue; }
                    l.cars.push_back(int(v));
                    p = end;
                }
            }
        }
        std::fprintf(l.file,
                     "run,step,t,car,driver,lap,course_v,x,y,z,heading_deg,speed_kmh,vx,vy,vz,fwd_ms,side_ms,yaw_rate,"
                     "steer,throttle,brake,gear,contact_kind,contact,wall_j,car_hit,hits,hit_parts,"
                     "g0,g1,g2,g3,miss,mark%s\n", frames_on() ? ",frame_ms,fps" : "");
        std::fprintf(stderr, "telemetry: writing %s (F8 marks a place)\n", path);
        return l;
    }();
    return l;
}

} // namespace

bool enabled() { return log().file != nullptr; }

void mark() {
    if (!enabled()) return;
    const int n = ++marks;
    std::fprintf(stderr, "telemetry: mark %d\n", n);
}

void frame(double ms, double fps) {
    if (!frames_on() || !log().file) return;
    double was = frame_longest.load();
    while (ms > was && !frame_longest.compare_exchange_weak(was, ms)) {}
    frame_fps.store(fps);
}

void step(const Session& s) {
    Log& l = log();
    if (!l.file) return;
    if (&s != l.session) {
        l.session = &s;
        ++l.run;
    }
    const auto cars = s.cars();
    const auto& hits = s.hits();
    const int mark_now = marks.exchange(0);
    const double frame_ms = frame_longest.exchange(0.0);
    const long step = std::lround(s.time() * 60.0);
    auto log_car = [&](size_t i) {
        if (i >= cars.size()) return;
        const race::CarState& c = cars[i];
        const auto& r = s.record(i);
        const float heading = std::atan2(c.forward.x, c.forward.z) * 57.29578f;
        const float side = c.velocity.x * c.right.x + c.velocity.y * c.right.y + c.velocity.z * c.right.z;
        // the step's hits of this car: how many, and their parts (a wall at a body's point: its index; a wall's corner on a
        // body's side: the side + 8)
        int n = 0;
        std::string parts;
        for (const collide::Hit& h : hits) {
            if (size_t(h.car) != i) continue;
            ++n;
            if (!parts.empty()) parts += ' ';
            parts += (h.kind == 0 ? "w" : h.kind == 1 ? "c" : "p") + std::to_string(h.part) + ":" +
                     std::to_string(int(std::lround(h.strength.host())));
        }
        int miss = 0;
        for (int w = 0; w < 4; ++w) miss |= r.g[w].miss ? 1 << w : 0;
        std::fprintf(l.file,
                     "%d,%ld,%.4f,%zu,%d,%d,%.2f,%.3f,%.3f,%.3f,%.2f,%.2f,%.3f,%.3f,%.3f,%.3f,%.3f,%.4f,"
                     "%.3f,%.3f,%.3f,%d,%d,%.4f,%.1f,%.4f,%d,%s,%.3f,%.3f,%.3f,%.3f,%d,%d",
                     l.run, step, s.time(), i, int(r.control), c.lap, c.course_v, c.position.x, c.position.y, c.position.z,
                     heading, c.speed * 3.6f, c.velocity.x, c.velocity.y, c.velocity.z, c.speed, side,
                     r.yaw_rate.host(), c.steer, c.throttle, c.brake, c.gear, int(c.contact_kind), c.contact, c.wall_hit,
                     c.car_hit, n, parts.c_str(), r.g[0].height.host(), r.g[1].height.host(), r.g[2].height.host(),
                     r.g[3].height.host(), miss, mark_now);
        if (frames_on()) std::fprintf(l.file, ",%.2f,%.1f", frame_ms, frame_fps.load());
        std::fputc('\n', l.file);
    };
    if (l.all)
        for (size_t i = 0; i < cars.size(); ++i) log_car(i);
    else
        for (int i : l.cars) log_car(size_t(i));
    if (++l.rows % 600 == 0 || mark_now) std::fflush(l.file);
}

} // namespace gt4r::sim::telemetry
