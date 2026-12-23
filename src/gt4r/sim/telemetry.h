#pragma once

// A race's telemetry, for finding where a course misbehaves (a wall a car goes through, a kerb that throws it back, a
// hole in the road): with GT4R_TELEMETRY=<file.csv> set, every step of the cars (GT4R_TELEMETRY_CARS: "0", the default,
// the first car, the player's in a single race; "all"; or a list such as "0,3") goes to that file as a row: the time,
// the car's place on the course (the course's frame: x, z on the ground, y up, as the course file has it), its heading,
// speeds, controls, what its four wheels stand on and the collision step's hits. F8 during a race marks the next row
// (a place to look at), as many times as wanted. With GT4R_TELEMETRY_FPS=1 too, two more columns give the drawing's
// pace: the longest frame since the previous row and the frame rate (as the frame rate counter).
// tools/telemetry/plot_telemetry.py draws a file over the course.
// Off (no file, nothing done) without the variable.

#include <cstddef>

namespace gt4r::sim {

class Session;

namespace telemetry {

// Whether GT4R_TELEMETRY is set (read once).
bool enabled();
// After each step of a session: its cars' rows.
void step(const Session& session);
// A mark on the next row (F8).
void mark();
// After each drawn frame: its length (milliseconds, the wait for the display included) and the frame rate the counter
// shows (frames a second over its last half second); with GT4R_TELEMETRY_FPS the rows carry the longest frame since
// the previous row and the rate (columns frame_ms, fps).
void frame(double ms, double fps);

} // namespace telemetry
} // namespace gt4r::sim
