#include "gt4r/formats/course/course_city.h"

#include "base/config.h"
#include "base/log.h"
#include "gt4r/formats/course/course_file.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace gt4r::course {

namespace {

constexpr size_t kTable = size_t(kSlotCount) * 4;

// Each slot's bytes of a course file: from its offset up to the next greater one (slots sharing an offset share bytes).
// (A route's file may lack slot 1, the scenery: only its table is checked.)
std::map<int, ByteSpan> slots_of(ByteSpan data, const char* what) {
    if (data.size() < kTable || rd32(data, 0) != 0)
        throw FormatError(std::string("course over a city: the ") + what + " is not a course file");
    std::vector<u32> offs;
    for (int i = 0; i < kSlotCount; ++i)
        if (const u32 o = rd32(data, size_t(i) * 4)) offs.push_back(o);
    std::sort(offs.begin(), offs.end());
    std::map<int, ByteSpan> out;
    for (int i = 0; i < kSlotCount; ++i) {
        const u32 o = rd32(data, size_t(i) * 4);
        if (!o) continue;
        const auto next = std::upper_bound(offs.begin(), offs.end(), o);
        const size_t end = next == offs.end() ? data.size() : size_t(*next);
        if (o > data.size() || end < o) throw FormatError(std::string("course over a city: a bad section offset in the ") + what);
        out[i] = data.subspan(o, end - o);
    }
    return out;
}

} // namespace

Bytes compose_course(ByteSpan route, ByteSpan city) {
    const std::map<int, ByteSpan> r = slots_of(route, "route"), c = slots_of(city, "city");
    std::map<int, ByteSpan> pick = c;
    for (const auto& [slot, bytes] : r) pick[slot] = bytes;
    if (!pick.count(kSlotWorld)) throw FormatError("course over a city: no scenery (slot 1) in either file");
    Bytes out(kTable, 0);
    std::map<const u8*, u32> written; // (slots sharing bytes share them again)
    for (const auto& [slot, bytes] : pick) {
        if (auto it = written.find(bytes.data()); it != written.end()) {
            std::memcpy(out.data() + size_t(slot) * 4, &it->second, 4);
            continue;
        }
        if (slot != kSlotWorld) out.resize((out.size() + 0x7F) & ~size_t(0x7F), 0); // (slot 1 right after the table)
        const u32 at = u32(out.size());
        std::memcpy(out.data() + size_t(slot) * 4, &at, 4);
        out.insert(out.end(), bytes.begin(), bytes.end());
        written[bytes.data()] = at;
    }
    return out;
}

std::string course_city(std::string_view ini_text) {
    const gt3r::IniDocument ini = gt3r::IniDocument::parse(std::string(ini_text));
    const gt3r::IniDocument::Section* sec = ini.find("course");
    if (!sec) return {};
    for (const auto& [key, value] : sec->entries)
        if (gt3r::to_lower(gt3r::trim(key)) == "city") {
            std::string v(gt3r::trim(value));
            if (const size_t semi = v.find(';'); semi != std::string::npos) v = std::string(gt3r::trim(v.substr(0, semi)));
            return gt3r::to_lower(v);
        }
    return {};
}

gt3r::Vfs::Composer course_city_composer() {
    return [](const std::string& path, const gt3r::Vfs::PlainReader& plain) -> std::optional<Bytes> {
        // crs/<label>: a course file's path (no extension, no folder below crs/).
        if (!path.starts_with("crs/") || path.find_first_of("./", 4) != std::string::npos) return std::nullopt;
        const std::optional<Bytes> ini = plain(path + ".ini");
        if (!ini) return std::nullopt;
        const std::string city = course_city(std::string_view(reinterpret_cast<const char*>(ini->data()), ini->size()));
        if (city.empty() || "crs/" + city == path) return std::nullopt;
        const std::optional<Bytes> route = plain(path), whole = plain("crs/" + city);
        if (!route) return std::nullopt;
        if (!whole) {
            LOG_WARN("Course %s: its city crs/%s is not there", path.c_str(), city.c_str());
            return std::nullopt;
        }
        try {
            return compose_course(*route, *whole);
        } catch (const std::exception& e) {
            LOG_WARN("Course %s over crs/%s: %s", path.c_str(), city.c_str(), e.what());
            return std::nullopt;
        }
    };
}

} // namespace gt4r::course
