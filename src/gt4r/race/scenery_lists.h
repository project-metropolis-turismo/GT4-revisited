#pragma once

// The scenery's visibility lists (Vls0, docs/formats/course.md "Visibility lists") on or off: F7 in a race turns them
// off (every scenery model drawn, as on a course without lists) and back on, to compare what they leave out and what
// they save. On by default; the frame rate counter says "all scenery" while they are off.

#include <atomic>

namespace gt4r::race {

inline std::atomic<bool> scenery_lists_on{true};

} // namespace gt4r::race
