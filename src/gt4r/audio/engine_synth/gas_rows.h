// The gas in the pipes, cut into slices. Every pipe of one gas (the hot exhaust, the cold intake) lies in one long row, with two
// empty slices between pipes, so that a processor can work on several slices at a time.
#pragma once

namespace gt4r::audio::engine_synth {

struct Row {
    static constexpr int kMost = 2048, kSpare = 16; // slices; and room past the end, which whole groups of slices run over
    int count = 0;                                  // slices in use, the empty ones between pipes included
    float gamma = 1.4f;                             // the gas's ratio of specific heats
#define GAS_ROW(name) alignas(32) float name[kMost + kSpare]
    GAS_ROW(density);
    GAS_ROW(flow); // momentum for each cubic meter
    GAS_ROW(energy);
    GAS_ROW(inverse);  // one over the density: whoever changes that keeps this
    GAS_ROW(speed);    // from here to `sound`: worked out by look()
    GAS_ROW(pressure);
    GAS_ROW(sound);    // the speed of sound
    GAS_ROW(half_d); GAS_ROW(half_u); GAS_ROW(half_p);    // half of each slice's slope
    GAS_ROW(next_d); GAS_ROW(next_u); GAS_ROW(next_p);    // each slice half a step on
    GAS_ROW(face_m); GAS_ROW(face_i); GAS_ROW(face_e);    // what crosses the face before each slice: mass, momentum, energy
    GAS_ROW(area);     // of the face before each slice
    GAS_ROW(per_volume); GAS_ROW(per_length);
    GAS_ROW(rub);      // friction at the wall
    GAS_ROW(narrow);   // drag of narrow channels (a catalyst)
    GAS_ROW(heat);     // how readily the wall takes heat
    GAS_ROW(wall);     // the wall's temperature, K
#undef GAS_ROW
    void clear();
};

// The three passes over a row, for one kind of processor.
struct RowWork {
    const char* name;
    float (*look)(Row&);             // speeds and pressures; gives the fastest wave, in slices a second
    void (*faces)(Row&, float dt);   // what crosses every face
    void (*move)(Row&, float dt);    // the slices a step on
};
const RowWork& row_work_base();    // what every processor of this kind has: SSE2, NEON, or one by one
const RowWork* row_work_avx2();    // null where the program was built without it
const RowWork& best_row_work();    // the widest that this processor has

} // namespace gt4r::audio::engine_synth
