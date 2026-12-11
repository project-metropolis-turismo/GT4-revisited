#pragma once

// Mod courses: new courses a mod adds beside the disc's (docs/MODDING.md "Adding courses").
//
// A mod's files/crs/ folder holds the course file crs/<label>, its drivers' lines crs/<label>.ad, and a small text file
// crs/<label>.ini that names the course and a donor, a course of the player's disc:
//
//   [course]
//   name = Shibuya 06
//   donor = akasaka      ; the disc course whose database row the new course starts from
//   max_cars = 6         ; optional: the most cars on the course (COURSE +0x11)
//   surface = dry        ; optional: dry, wet, dirt, snow (COURSE +0x10)
//
// The donor's COURSE row is cloned under the new label (its id derived from the label, so a save keeps it), the file's
// values written over the clone, and the name added to every language's course names. The course then works wherever a
// disc course does: the menus list and name it, the race reads its row by label, a save keeps it by its code.

#include "gt4r/formats/db/specdb.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gt4r::db {

struct ModCourseDef {
    std::string label, name, donor;
    std::string file;                // the definition's path (crs/<label>.ini)
    std::optional<u8> max_cars;      // COURSE +0x11
    std::optional<u8> surface;       // COURSE +0x10: 0 dry, 1 wet, 2 dirt, 3 snow
    std::string city;                // the course file whose slots it lacks it takes (formats/course/course_city.h; "": none)
};

// A definition file's text, for the course `label`; nullopt (and `error`) when it cannot be used.
std::optional<ModCourseDef> parse_mod_course(std::string_view text, const std::string& label, std::string* error = nullptr);

// The COURSE row id of a mod course: from its label (FNV-1a), above the disc's ids.
u32 mod_course_id(std::string_view label);

class ModCourses {
public:
    struct Status {
        std::string label, file, error; // error empty: the course is in
        bool loaded() const { return error.empty(); }
    };

    // The courses of `defs`, built on the database as it is (the disc's tables, the mods' cars in): a definition whose label
    // the disc (or an earlier definition) has, or whose donor it lacks, is left out with its error.
    static ModCourses build(SpecDb& db, const std::vector<ModCourseDef>& defs);

    // Adds the courses' rows, labels and names to a table, label list or pool as the database reads it.
    void extend(const std::string& table, Table& t) const;
    void extend(const std::string& table, Labels& l) const;
    void extend(const std::string& pool, Strings& s) const;

    const std::vector<ModCourseDef>& courses() const { return courses_; } // the ones in
    const std::vector<Status>& statuses() const { return statuses_; }
    const ModCourseDef* def(std::string_view label) const;

private:
    std::vector<ModCourseDef> courses_;
    std::vector<Status> statuses_;
    std::map<std::string, std::vector<std::pair<u32, Bytes>>> rows_;               // table -> rows
    std::map<std::string, std::vector<std::pair<std::string, u32>>> labels_;       // table -> labels
    std::map<std::string, std::vector<std::string>> strings_;                      // pool -> strings added
    std::map<std::string, size_t> pool_sizes_;                                     // pool -> its size before them
};

} // namespace gt4r::db
