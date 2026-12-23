// A mod course over its city's file (formats/course/course_city.h): the route's slots, the city's for the rest.

#include "test_framework.h"

#include "gt4r/formats/course/course_city.h"
#include "gt4r/formats/course/course_file.h"
#include "base/file.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>

using namespace gt4r;

namespace {

// A course file of these slots' bytes, in slot order (slot 1 right after the table).
Bytes course_of(const std::map<int, std::string>& slots) {
    Bytes out(64 * 4, 0);
    for (const auto& [slot, text] : slots) {
        const u32 at = u32(out.size());
        std::memcpy(out.data() + size_t(slot) * 4, &at, 4);
        out.insert(out.end(), text.begin(), text.end());
    }
    return out;
}

std::string slot_text(const Bytes& file, int slot) {
    const course::CourseFile f = course::CourseFile::parse(file);
    const ByteSpan s = f.section(file, slot);
    std::string t(reinterpret_cast<const char*>(s.data()), s.size());
    while (!t.empty() && t.back() == '\0') t.pop_back(); // (the padding to the next section)
    return t;
}

} // namespace

TEST(course_city_compose) {
    const Bytes city = course_of({{1, "MDLS city scenery"}, {5, "MDLS city reflection"}, {22, "MDLS backdrop"}, {55, "RNW4 not this one"}});
    // A route of its own sections alone, its start in slot 17.
    const Bytes route = course_of({{2, "Vls0 lists"}, {17, "MDLS the start gantry"}, {32, "Env0 light"}, {55, "RNW4 the road"}});
    CHECK(!course::CourseFile::looks_like_course(route)); // (not a course on its own)
    const Bytes whole = course::compose_course(route, city);
    CHECK(course::CourseFile::looks_like_course(whole));
    CHECK(slot_text(whole, 1) == "MDLS city scenery");
    CHECK(slot_text(whole, 17) == "MDLS the start gantry");
    CHECK(slot_text(whole, 5) == "MDLS city reflection");
    CHECK(slot_text(whole, 22) == "MDLS backdrop");
    CHECK(slot_text(whole, 55) == "RNW4 the road"); // (the route's own wins)
    CHECK(slot_text(whole, 32) == "Env0 light");
    CHECK(slot_text(whole, 2) == "Vls0 lists");
    // A city's file that is not one.
    bool threw = false;
    try {
        course::compose_course(route, Bytes(8, 1));
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(course_city_route_wins) {
    const Bytes city = course_of({{1, "MDLS city scenery"}, {5, "MDLS city reflection"}});
    const Bytes route2 = course_of({{1, "MDLS route's start"}, {2, "Vls0 lists"}, {32, "Env0 light"}, {55, "RNW4 the road"}});
    const Bytes whole = course::compose_course(route2, city);
    CHECK(course::CourseFile::looks_like_course(whole));
    CHECK(slot_text(whole, 1) == "MDLS route's start"); // (the route's own wins)
    CHECK(slot_text(whole, 5) == "MDLS city reflection");
    CHECK(slot_text(whole, 55) == "RNW4 the road");
    CHECK(slot_text(whole, 32) == "Env0 light");
    CHECK(slot_text(whole, 2) == "Vls0 lists");
}

TEST(course_city_key) {
    CHECK(course::course_city("[course]\nname = A\ndonor = akasaka\ncity = MSR_Asakusa_Day ; its city\n") == "msr_asakusa_day");
    CHECK(course::course_city("[course]\nname = A\n").empty());
    CHECK(course::course_city("").empty());
}

// Real files (GT4R_TEST_CITY_DIR: a mod's crs folder with a route over its city, as mkmod.py --shared writes): the
// course read whole, its scenery the city's, its road and lists its own.
TEST(course_city_files) {
    const char* dir = std::getenv("GT4R_TEST_CITY_DIR");
    if (!dir) SKIP("GT4R_TEST_CITY_DIR not set");
    namespace fs = std::filesystem;
    int checked = 0;
    for (const fs::directory_entry& e : fs::directory_iterator(dir)) {
        if (e.path().extension() != ".ini") continue;
        const std::optional<Bytes> ini = gt3r::read_host_file(e.path().string());
        const std::string city = ini ? course::course_city(std::string_view(reinterpret_cast<const char*>(ini->data()), ini->size())) : "";
        if (city.empty()) continue;
        const std::string route_path = (e.path().parent_path() / e.path().stem()).string();
        const std::optional<Bytes> route = gt3r::read_host_file(route_path), whole = gt3r::read_host_file((fs::path(dir) / city).string());
        CHECK(route && whole);
        if (!route || !whole) continue;
        const std::optional<Bytes> read = course::read_course([](const std::string& f) { return gt3r::read_host_file(std::string(std::getenv("GT4R_TEST_CITY_DIR")) + "/" + f.substr(4)); },
                                                              e.path().stem().string());
        CHECK(read.has_value());
        const Bytes c = read ? *read : Bytes{};
        CHECK(course::CourseFile::looks_like_course(c));
        const course::CourseFile f = course::CourseFile::parse(c), fr = course::CourseFile::parse(*route), fc = course::CourseFile::parse(*whole);
        const auto same = [](ByteSpan a, ByteSpan b) {
            // (a section runs to the next: compare the shorter's bytes, the rest padding)
            const size_t n = std::min(a.size(), b.size());
            return n > 0 && std::memcmp(a.data(), b.data(), n) == 0;
        };
        CHECK(same(f.section(c, course::kSlotWorld), fc.section(*whole, course::kSlotWorld)));
        CHECK(same(f.section(c, course::kSlotRunway), fr.section(*route, course::kSlotRunway)));
        CHECK(same(f.section(c, course::kSlotWorldVis), fr.section(*route, course::kSlotWorldVis)));
        CHECK(same(f.section(c, course::kSlotAfter), fr.section(*route, course::kSlotAfter)));
        ++checked;
    }
    CHECK(checked > 0);
}
