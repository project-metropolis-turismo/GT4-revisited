#include "gt4r/formats/db/mod_courses.h"

#include "base/config.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>

namespace gt4r::db {

namespace {

using gt3r::IniDocument;
using gt3r::to_lower;
using gt3r::trim;

// A value without a trailing " ; comment" / " # comment".
std::string value_text(std::string_view v) {
    for (size_t i = 1; i < v.size(); ++i)
        if ((v[i] == ';' || v[i] == '#') && (v[i - 1] == ' ' || v[i - 1] == '\t')) {
            v = v.substr(0, i);
            break;
        }
    return std::string(trim(v));
}

// A course file's name: lower-case letters, digits and underscores (the disc's are like "akasaka", "r_tsukuba").
bool valid_label(const std::string& l) {
    if (l.empty() || l.size() > 31) return false;
    for (char c : l)
        if (!(std::islower(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '_')) return false;
    return true;
}

void put32(Bytes& b, size_t o, u32 v) {
    if (o + 4 <= b.size())
        for (size_t i = 0; i < 4; ++i) b[o + i] = u8(v >> (8 * i));
}

constexpr const char* kNamePrefix = "COURSE_NAME_";

} // namespace

std::optional<ModCourseDef> parse_mod_course(std::string_view text, const std::string& label, std::string* error) {
    auto fail = [&](const std::string& m) -> std::optional<ModCourseDef> {
        if (error) *error = m;
        return std::nullopt;
    };
    if (!valid_label(label)) return fail("the course file's name " + label + " is not a label (lower-case letters, digits, _)");
    const IniDocument ini = IniDocument::parse(text);
    ModCourseDef d;
    d.label = label;
    const IniDocument::Section* sec = ini.find("course");
    if (!sec) return fail("[course] is needed");
    for (const auto& [key_raw, val_raw] : sec->entries) {
        const std::string key = to_lower(key_raw), v = value_text(val_raw);
        if (key == "name") d.name = v;
        else if (key == "donor") d.donor = to_lower(v);
        else if (key == "city") d.city = to_lower(v);
        else if (key == "max_cars") {
            const int n = std::atoi(v.c_str());
            if (n < 1 || n > 255) return fail("[course] max_cars: 1 to 255");
            d.max_cars = u8(n);
        } else if (key == "surface") {
            const std::string s = to_lower(v);
            if (s == "dry" || s == "0") d.surface = 0;
            else if (s == "wet" || s == "1") d.surface = 1;
            else if (s == "dirt" || s == "2") d.surface = 2;
            else if (s == "snow" || s == "3") d.surface = 3;
            else return fail("[course] surface: dry, wet, dirt or snow");
        }
    }
    if (d.name.empty()) d.name = label;
    if (d.donor.empty()) return fail("[course] donor is needed (a course of the disc whose row the course starts from)");
    if (d.donor == d.label) return fail("[course] the donor is another course");
    return d;
}

u32 mod_course_id(std::string_view label) {
    // FNV-1a over the label and the table's name.
    u32 h = 2166136261u;
    auto add = [&h](u8 c) { h = (h ^ c) * 16777619u; };
    for (char c : label) add(u8(c));
    add(0);
    for (char c : std::string_view("COURSE")) add(u8(c));
    return 0x40000000u | (h & 0x3FFFFFFFu);
}

ModCourses ModCourses::build(SpecDb& db, const std::vector<ModCourseDef>& defs) {
    ModCourses out;
    const Table* course = db.table("COURSE");
    const Labels* labels = db.labels("COURSE");
    if (!course || !labels) {
        for (const ModCourseDef& d : defs) out.statuses_.push_back({d.label, d.file, "the disc has no course table"});
        return out;
    }
    // The languages' course names and their pools, as the database has them now.
    struct NameTable {
        std::string table, pool;
        const Table* names;
        const Strings* strings;
    };
    std::vector<NameTable> names;
    for (const std::string& t : db.table_names())
        if (t.rfind(kNamePrefix, 0) == 0) {
            const std::string pool = t.substr(std::string(kNamePrefix).size()) + "_StrDB";
            const Table* nt = db.table(t);
            const Strings* st = db.strings(pool);
            if (nt && st) names.push_back({t, pool, nt, st});
        }
    std::set<u32> ids;
    std::set<std::string> taken;
    for (const auto& [l, id] : labels->entries) taken.insert(l), ids.insert(id);
    for (const ModCourseDef& d : defs) {
        Status st{d.label, d.file, {}};
        const std::optional<u32> donor = labels->id(d.donor);
        const u32 id = mod_course_id(d.label);
        if (taken.count(d.label)) st.error = "the disc or another mod has a course " + d.label;
        else if (!donor) st.error = "the donor " + d.donor + " is not a course of this disc";
        else if (ids.count(id)) st.error = "its row id is taken (rename the course)";
        else if (const ByteSpan row = course->row(*donor); row.empty()) st.error = "the donor " + d.donor + " has no row";
        else {
            Bytes b(row.begin(), row.end());
            if (d.surface && b.size() > 0x10) b[0x10] = *d.surface;
            if (d.max_cars && b.size() > 0x11) b[0x11] = *d.max_cars;
            out.rows_["COURSE"].emplace_back(id, std::move(b));
            out.labels_["COURSE"].emplace_back(d.label, id);
            for (const NameTable& n : names) {
                const ByteSpan nr = n.names->row(*donor);
                Bytes nb = nr.empty() ? Bytes(4, 0) : Bytes(nr.begin(), nr.end());
                auto& added = out.strings_[n.pool];
                if (!out.pool_sizes_.count(n.pool)) out.pool_sizes_[n.pool] = n.strings->strings.size();
                put32(nb, 0, u32(out.pool_sizes_[n.pool] + added.size()));
                added.push_back(d.name);
                out.rows_[n.table].emplace_back(id, std::move(nb));
            }
            taken.insert(d.label), ids.insert(id);
            out.courses_.push_back(d);
        }
        out.statuses_.push_back(std::move(st));
    }
    return out;
}

void ModCourses::extend(const std::string& table, Table& t) const {
    if (const auto it = rows_.find(table); it != rows_.end()) t.add_rows(it->second);
}

void ModCourses::extend(const std::string& table, Labels& l) const {
    if (const auto it = labels_.find(table); it != labels_.end()) l.entries.insert(l.entries.end(), it->second.begin(), it->second.end());
}

void ModCourses::extend(const std::string& pool, Strings& s) const {
    const auto it = strings_.find(pool);
    const auto size = pool_sizes_.find(pool);
    if (it == strings_.end() || size == pool_sizes_.end() || s.strings.size() != size->second) return;
    s.strings.insert(s.strings.end(), it->second.begin(), it->second.end());
}

const ModCourseDef* ModCourses::def(std::string_view label) const {
    for (const ModCourseDef& d : courses_)
        if (d.label == label) return &d;
    return nullptr;
}

} // namespace gt4r::db
