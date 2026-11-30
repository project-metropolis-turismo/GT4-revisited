// Mod courses (formats/db/mod_courses.*): the definition file, then a course added beside a disc course on the discs of
// GT4R_DISC.

#include "test_framework.h"

#include "gt4r/formats/db/mod_courses.h"
#include "gt4r/sim/program.h"

#include <set>

using namespace gt4r;

namespace {

Disc* gt4_disc() {
    for (Disc* d : test::reference_discs())
        if (d->info().game == Game::GT4 && sim::Program::load(*d).known()) return d;
    return nullptr;
}

// The disc's files, with `extra` (path -> text) added as a mod adds them, crs/ listing them too.
db::SpecDb open_db(Disc& disc, std::map<std::string, std::string> extra) {
    gt3r::Volume* vol = &disc.volume();
    auto files = std::make_shared<const std::map<std::string, std::string>>(std::move(extra));
    return db::SpecDb(
        [vol, files](const std::string& path) -> std::optional<Bytes> {
            if (const auto it = files->find(path); it != files->end()) return Bytes(it->second.begin(), it->second.end());
            const gt3r::Volume::Entry* e = vol->find(path);
            return e ? std::optional<Bytes>(vol->read(*e)) : std::nullopt;
        },
        [vol, files](const std::string& dir) {
            std::vector<std::string> out = vol->list_dir(dir);
            if (dir == "crs/" || dir == "crs")
                for (const auto& [path, text] : *files)
                    if (path.rfind("crs/", 0) == 0) out.push_back(path.substr(4));
            return out;
        },
        "american");
}

} // namespace

TEST(mod_course_file) {
    std::string error;
    const std::optional<db::ModCourseDef> d =
        db::parse_mod_course("[course]\nname = Shibuya 06   ; MSR\ndonor = Akasaka\nmax_cars = 4\nsurface = wet\n", "msr_shibuya_06", &error);
    CHECK(d);
    if (!d) return;
    CHECK(d->label == "msr_shibuya_06" && d->name == "Shibuya 06" && d->donor == "akasaka");
    CHECK(d->max_cars && *d->max_cars == 4 && d->surface && *d->surface == 1);
    // A name defaults to the label; what a course cannot be.
    CHECK(db::parse_mod_course("[course]\ndonor = akasaka\n", "msr_x")->name == "msr_x");
    CHECK(!db::parse_mod_course("[course]\nname = x\n", "msr_x", &error) && error.find("donor") != std::string::npos);
    CHECK(!db::parse_mod_course("[course]\ndonor = akasaka\n", "Bad Label", &error));
    CHECK(!db::parse_mod_course("[course]\ndonor = msr_x\n", "msr_x", &error));
    CHECK(!db::parse_mod_course("[course]\ndonor = akasaka\nsurface = lava\n", "msr_x", &error));
    CHECK(!db::parse_mod_course("[track]\ndonor = akasaka\n", "msr_x", &error));
    // A course's row id is its label's.
    CHECK(db::mod_course_id("msr_shibuya_06") == db::mod_course_id("msr_shibuya_06"));
    CHECK(db::mod_course_id("msr_shibuya_06") != db::mod_course_id("msr_shibuya_01"));
    CHECK(db::mod_course_id("a") >= 0x40000000u && db::mod_course_id("a") <= 0x7FFFFFFFu);
}

TEST(mod_course_rows) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    db::SpecDb plain = open_db(*disc, {});
    CHECK(plain.mod_courses().courses().empty());
    const size_t disc_courses = plain.courses().size();
    db::SpecDb sdb = open_db(*disc, {
                                        {"crs/msr_test", "(a course file)"},
                                        {"crs/msr_test.ini", "[course]\nname = Test Street\ndonor = akasaka\nmax_cars = 4\n"},
                                        {"crs/msr_lonely.ini", "[course]\ndonor = akasaka\n"},          // no course file beside it
                                        {"crs/msr_bad", "(a course file)"},
                                        {"crs/msr_bad.ini", "[course]\ndonor = no_such_course\n"}, // no such donor
                                        {"crs/akasaka.ini", "[course]\ndonor = capri\n"},          // a disc course's label
                                    });
    const db::ModCourses& mods = sdb.mod_courses();
    CHECK(mods.courses().size() == 1 && mods.courses()[0].label == "msr_test");
    for (const db::ModCourses::Status& s : mods.statuses()) {
        if (s.label == "msr_bad") CHECK(s.error.find("no_such_course") != std::string::npos);
        if (s.label == "akasaka") CHECK(!s.loaded());
    }
    // In the tables as a disc course: its label, its row (the donor's, with the file's field), its name.
    const std::vector<db::CourseEntry> courses = sdb.courses();
    CHECK(courses.size() == disc_courses + 1);
    const db::Labels* labels = sdb.labels("COURSE");
    const db::Table* course = sdb.table("COURSE");
    CHECK(labels && course);
    if (!labels || !course) return;
    const std::optional<u32> id = labels->id("msr_test"), donor = labels->id("akasaka");
    CHECK(id && *id == db::mod_course_id("msr_test") && donor);
    if (!id || !donor) return;
    const ByteSpan row = course->row(*id), donor_row = course->row(*donor);
    CHECK(row.size() == donor_row.size() && row.size() > 0x11);
    if (row.size() > 0x11) {
        CHECK(row[0x11] == 4);
        CHECK(row[0x10] == donor_row[0x10]);
    }
    bool named = false;
    for (const db::CourseEntry& c : courses)
        if (c.label == "msr_test") named = c.name == "Test Street";
    CHECK(named);
    // The disc's courses keep their names (the pool grew at its end).
    std::set<std::string> before, after;
    for (const db::CourseEntry& c : plain.courses()) before.insert(c.label + "=" + c.name);
    for (const db::CourseEntry& c : courses)
        if (c.label != "msr_test") after.insert(c.label + "=" + c.name);
    CHECK(before == after);
}
