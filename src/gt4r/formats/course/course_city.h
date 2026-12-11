#pragma once

// Ours: a mod course over a city's file. Many courses of one city share its scenery: a mod course whose definition
// (crs/<label>.ini [course]) names a `city` keeps only its own sections in its file (the road, its lines and lists, its
// start), and reads the city's file (crs/<city>, a course file too) for every slot it lacks (the scenery, its reflection,
// the backdrop). The file system puts the two together as the course is read (gt3r::Vfs::set_composer), so every reader
// of crs/<label> sees one whole course file.

#include "gt4r/base/types.h"
#include "vfs/vfs.h"

#include <optional>
#include <string>

namespace gt4r::course {

// A course file of `route`'s slots and, for each slot it lacks, `city`'s; slot 1 first after the table, each section
// 0x80-aligned as the disc's. The route's file may lack slot 1 (the scenery: its own models, as a start gantry, are in slot 17, drawn
// whole after the cars). Throws FormatError when either has no table of 64 slots, or neither a slot 1.
Bytes compose_course(ByteSpan route, ByteSpan city);

// The `city` of a mod course definition's text ("": none).
std::string course_city(std::string_view ini_text);

// The file system's composer for courses over a city: crs/<label> whose crs/<label>.ini names a city.
gt3r::Vfs::Composer course_city_composer();

} // namespace gt4r::course
