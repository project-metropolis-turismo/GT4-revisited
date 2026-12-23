#pragma once

// Ours: a mod course over a city's file. Many courses of one city share its scenery: a mod course whose definition
// (crs/<label>.ini [course]) names a `city` keeps only its own sections in its file (the road, its lines and lists, its
// start), and reads the city's file (crs/<city>, a course file too) for every slot it lacks (the scenery, its reflection,
// the backdrop). Its readers read it with read_course, which puts the two together, so each sees one whole course file.

#include "gt4r/base/types.h"
#include <functional>

#include <optional>
#include <string>

namespace gt4r::course {

// A course file of `route`'s slots and, for each slot it lacks, `city`'s; slot 1 first after the table, each section
// 0x80-aligned as the disc's. The route's file may lack slot 1 (the scenery: its own models, as a start gantry, are in slot 17, drawn
// whole after the cars). Throws FormatError when either has no table of 64 slots, or neither a slot 1.
Bytes compose_course(ByteSpan route, ByteSpan city);

// The `city` of a mod course definition's text ("": none).
std::string course_city(std::string_view ini_text);

// The course file crs/<label> as the game reads it: over its city's if its definition (crs/<label>.ini) names one, else as
// it is; nullopt when there is none (or its city is not there: a warning logged).
using FileReader = std::function<std::optional<Bytes>(const std::string& path)>;
std::optional<Bytes> read_course(const FileReader& read, const std::string& label);

} // namespace gt4r::course
