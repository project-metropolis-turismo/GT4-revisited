#pragma once

// The scenery's visibility lists (Vls0, docs/formats/course.md "Visibility lists") on or off: F7 in a race turns them
// off (every scenery model drawn, as on a course without lists) and back on, to compare what they leave out and what
// they save. On by default; the frame rate counter says "all scenery" while they are off. A replay (watched or filmed)
// draws all the scenery whatever the switch: its cameras stand where the lists' viewpoints may see less.

#include <atomic>

namespace gt4r::race {

inline std::atomic<bool> scenery_lists_on{true};
inline std::atomic<bool> scenery_replaying{false}; // a replay plays (the race screen sets it each frame)
inline bool scenery_lists_used() { return scenery_lists_on.load(std::memory_order_relaxed) && !scenery_replaying.load(std::memory_order_relaxed); }

} // namespace gt4r::race
