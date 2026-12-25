// gt4tool db <disc> engines [file]: every car's engine and driveline as the simulation reads them, one line a car, as
// comma-separated text (docs/formats/database.md, "The parts tables' columns"): the engine's texts, speeds and torque
// curve, the driveline's inertias, the gears, the weight, the body's length and wheelbase, and the flywheels,
// clutches and shafts sold for it with what each does to the inertias. The gears, the final drive, each gear's whole reduction, the drag coefficient and the frontal
// area are the car's as sold from the spec the simulation builds (a made gearbox's ratios among them); where the spec
// cannot be built, the gears are the table's. To the file, else to the standard output.

#include "gt4r/disc/disc.h"
#include "gt4r/formats/db/car_parts.h"
#include "gt4r/formats/db/specdb.h"
#include "gt4r/sim/car_spec.h"
#include "gt4r/sim/equipment.h"
#include "gt4r/sim/program.h"

#include <cstdio>
#include <string>
#include <vector>

namespace gt4r::tool {

namespace {

// A field of comma-separated text: quoted when it holds a comma, a quote or a line end.
std::string field(const std::string& s) {
    if (s.find_first_of(",\"\n\r") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += '"';
        out += c == '\n' || c == '\r' ? ' ' : c;
    }
    return out + "\"";
}

std::string number(double v, int decimals) {
    char b[32];
    std::snprintf(b, sizeof b, "%.*f", decimals, v);
    return b;
}

// The parts of one table sold for a car, as "category:a:b ..." with the percentages a row of that table holds at the
// offsets given (255: none); the car's own part first, as category 0.
std::string sold(db::SpecDb& sdb, const std::vector<std::pair<u64, int>>& fits, db::PartId own, db::PartTable table, size_t a, size_t b) {
    std::string out;
    const auto add = [&](int category, ByteSpan row) {
        if (row.size() <= a || (b != 255 && row.size() <= b)) return;
        if (!out.empty()) out += ' ';
        out += std::to_string(category) + ":" + std::to_string(row[a]);
        if (b != 255) out += ":" + std::to_string(row[b]);
    };
    if (own != db::kNoPart) add(0, db::part_row(sdb, own));
    for (const auto& [code, category] : fits)
        if (u32(code >> 32) == u32(table) && db::PartId(code) != own) add(category, db::part_row(sdb, u32(table), u32(code)));
    return out;
}

} // namespace

int cmd_db_engines(Disc& disc, db::SpecDb& sdb, const std::vector<std::string>& args) {
    std::FILE* out = stdout;
    if (!args.empty()) {
        out = std::fopen(args[0].c_str(), "w");
        if (!out) {
            std::fprintf(stderr, "error: cannot write %s\n", args[0].c_str());
            return 1;
        }
    }
    std::fputs("label,name,displacement,layout,valve_gear,aspiration,power_at,torque_at,catalog_ps,catalog_kgfm,peak_ps,peak_ps_rpm,"
               "peak_nm,peak_nm_rpm,idle_rpm,rev_limit_rpm,shift_rpm,output_percent,torque_curve_rpm_nm,engine_inertia,engine_friction_nm,"
               "wheel_inertia_front,wheel_inertia_rear,shaft_inertia_front,shaft_inertia_rear,drive,front_torque_percent,gears,gear_ratios,"
               "final_drive,weight_kg,front_weight_percent,tire_diameter_front_m,tire_diameter_rear_m,flywheels_inertia_friction,"
               "clutches_inertia_friction,shafts_friction,overall_ratios,clutch_rpm,drag_coefficient,frontal_area_m2,length_mm,wheelbase_mm\n",
               out);
    const db::Strings* texts = sdb.strings("UnistrDB");
    const sim::Program program = sim::Program::load(disc);
    size_t written = 0, skipped = 0;
    for (const db::CarEntry& car : sdb.cars()) {
        const std::optional<db::CarParts> parts = db::car_parts(sdb, car.label);
        const std::optional<db::Engine> engine = parts ? db::Engine::read(db::part_row(sdb, parts->part(db::PartTable::Engine))) : std::nullopt;
        if (!engine) {
            ++skipped;
            continue;
        }
        const ByteSpan engine_row = db::part_row(sdb, parts->part(db::PartTable::Engine));
        const db::Drivetrain train = db::Drivetrain::read(db::part_row(sdb, parts->part(db::PartTable::Drivetrain))).value_or(db::Drivetrain{});
        const db::Gear gear = db::Gear::read(db::part_row(sdb, parts->part(db::PartTable::Gear))).value_or(db::Gear{});
        const db::Chassis chassis = db::Chassis::read(db::part_row(sdb, parts->part(db::PartTable::Chassis))).value_or(db::Chassis{});
        db::SpecDb::WheelLayout wheels;
        sdb.car_wheels(car.label, wheels);
        // The parts that fit the car: specdb/<set>/CARS/<its code>: u64 count, then {u64 part code, u8 category, 7 bytes}.
        std::vector<std::pair<u64, int>> fits;
        char name[40];
        std::snprintf(name, sizeof name, "CARS/%016llX", static_cast<unsigned long long>(parts->car_id));
        if (const gt3r::Volume::Entry* e = disc.volume().find(sdb.folder() + name)) {
            const Bytes file = disc.volume().read(*e);
            const u64 n = file.size() >= 8 ? gt3r::rd64(file, 0) : 0;
            for (u64 i = 0; i < n && 8 + (i + 1) * 16 <= file.size(); ++i) fits.emplace_back(gt3r::rd64(file, 8 + size_t(i) * 16), int(file[8 + size_t(i) * 16 + 8]));
        }

        const double factor = double(engine->output_pct ? engine->output_pct : 100) * 0.01;
        std::string curve, ratios;
        for (int i = 0; i < engine->points; ++i) {
            if (i) curve += ' ';
            curve += std::to_string(int(engine->rpm[size_t(i)]) * 100) + ":" + number(double(engine->torque[size_t(i)]) * 0.0980665 * factor, 1);
        }
        // The gears as sold: the spec's (reverse first, then the gears), each gear's whole reduction with the second
        // reduction by its kind (1 every gear, 2 the gears from the fifth on in place of the final drive, 3 the third and fourth).
        int gears = gear.gears < 11 ? gear.gears : 11;
        std::vector<double> ratio;
        for (int i = 0; i < gears; ++i) ratio.push_back(double(gear.ratio[size_t(i)]) * 0.001);
        double final_drive = double(gear.final_drive) * 0.001, cd = 0, area = 0;
        int second = 0, second_kind = 0;
        sim::Equipment eq;
        if (program.known() && sim::stock_car(sdb, program, car.label, eq)) {
            sim::Spec spec;
            sim::build_spec(sdb, program, eq, 0, spec);
            gears = spec.gears() < 11 ? spec.gears() : 11;
            ratio.clear();
            for (int g = 1; g <= gears; ++g) ratio.push_back(double(spec.sh(0x138 + 2 * u32(g))) * 0.001);
            final_drive = double(spec.sh(0x150)) * 0.001;
            second = spec.sh(0x152), second_kind = spec.b(0x154);
            cd = double(spec.b(0x42)) * 0.01, area = double(spec.sh(0x40)) * 0.0001;
        }
        std::string overall;
        for (int g = 1; g <= gears; ++g) {
            double r = ratio[size_t(g - 1)], whole = r * final_drive;
            if (second >= 500 && second_kind == 1) whole *= double(second) * 0.001;
            else if (second >= 500 && ((second_kind == 2 && g >= 5) || (second_kind == 3 && (g == 3 || g == 4)))) whole = r * double(second) * 0.001;
            if (g > 1) ratios += ' ', overall += ' ';
            ratios += number(r, 3), overall += number(whole, 3);
        }
        const db::Engine::Peak peak = engine->peak();
        std::vector<std::string> row = {car.label, car.name};
        for (size_t k = 0; k < 6; ++k) row.push_back(texts && engine_row.size() >= 0x18 ? texts->at(rd32(engine_row, 4 * k)) : std::string());
        row.insert(row.end(), {std::to_string(engine->catalog_ps),
                               number(double(engine->catalog_torque) * 0.01, 2),
                               number(double(peak.ps), 1),
                               std::to_string(peak.power_rpm),
                               number(double(peak.kgfm) * 9.80665, 1),
                               std::to_string(peak.torque_rpm),
                               std::to_string(int(engine->idle_rpm10) * 10),
                               std::to_string(int(engine->rev_limit) * 100),
                               std::to_string(int(engine->shift_limit) * 100),
                               std::to_string(int(engine->output_pct)),
                               curve,
                               number(double(train.engine_inertia) * 0.001, 3),
                               number(double(train.engine_friction) * 0.98, 2),
                               number(double(train.wheel_inertia[0]) * 0.01, 2),
                               number(double(train.wheel_inertia[1]) * 0.01, 2),
                               number(double(train.shaft_inertia[0]) * 0.01, 2),
                               number(double(train.shaft_inertia[1]) * 0.01, 2),
                               train.layout(),
                               std::to_string(int(train.front_torque_pct)),
                               std::to_string(gears),
                               ratios,
                               number(final_drive, 3),
                               std::to_string(int(chassis.weight_kg)),
                               std::to_string(int(chassis.front_weight_pct)),
                               number(double(wheels.tire_diameter[0]), 3),
                               number(double(wheels.tire_diameter[1]), 3),
                               sold(sdb, fits, parts->part(db::PartTable::Flywheel), db::PartTable::Flywheel, 3, 4),
                               sold(sdb, fits, parts->part(db::PartTable::Clutch), db::PartTable::Clutch, 3, 4),
                               sold(sdb, fits, parts->part(db::PartTable::PropellerShaft), db::PartTable::PropellerShaft, 3, 255),
                               overall,
                               std::to_string(int(engine->clutch_rpm10) * 10),
                               number(cd, 2),
                               number(area, 3),
                               std::to_string(int(chassis.length_mm)),
                               std::to_string(int(chassis.wheelbase_mm))});
        std::string line;
        for (size_t i = 0; i < row.size(); ++i) line += (i ? "," : "") + field(row[i]);
        std::fprintf(out, "%s\n", line.c_str());
        ++written;
    }
    if (out != stdout) {
        std::fclose(out);
        std::printf("%zu cars written to %s (%zu without an engine row left out)\n", written, args[0].c_str(), skipped);
    }
    return 0;
}

} // namespace gt4r::tool
