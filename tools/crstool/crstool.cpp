// crstool: reads a course file (crs/<name>) and its drivers' file from disk with GT4 Revisited's
// own readers, for checking courses made outside the game. No disc needed.
#include "formats/course/visibility.h"
#include "formats/model/gtm1.h"
#include "gt4r/formats/course/ai_line.h"
#include "gt4r/formats/course/course_file.h"
#include "gt4r/formats/course/runway.h"
#include "gt4r/formats/model/mdls.h"
#include "gt4r/race/picture_scale.h"
#include "gt4r/race/race_display.h"
#include "gt4r/sim/ai/course_lines.h"
#include "gt4r/sim/ground.h"
#include "gt4r/sim/collide.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

using namespace gt4r;
namespace scene = gt3r::scene;

static Bytes load(const char* p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) { std::fprintf(stderr, "cannot read %s\n", p); std::exit(1); }
    return Bytes(std::istreambuf_iterator<char>(f), {});
}
static float rdf(ByteSpan d, size_t o) { float v; std::memcpy(&v, d.data() + o, 4); return v; }

static void put32(std::FILE* f, u32 v) { std::fwrite(&v, 4, 1, f); }
static void putf(std::FILE* f, float v) { std::fwrite(&v, 4, 1, f); }

// Dump: "MDMP", u32 textures {u32 w, h, rgba[w*h]}, u32 triangles {i32 texture, u32 flags, 3 x {f32 pos[3], f32 uv[2], u32 rgba}}
static void dump_model(const scene::Model& m, const char* out) {
    std::FILE* f = std::fopen(out, "wb");
    std::fwrite("MDMP", 4, 1, f);
    put32(f, u32(m.textures.size()));
    for (const scene::Texture& t : m.textures) {
        put32(f, t.width); put32(f, t.height);
        std::fwrite(t.rgba.data(), 4, t.rgba.size(), f);
    }
    size_t tris = 0;
    for (const scene::Mesh& me : m.meshes) for (const scene::Primitive& p : me.primitives) tris += p.index_count / 3;
    put32(f, u32(tris));
    for (const scene::Mesh& me : m.meshes) {
        const auto& T = me.transform; // column-major
        for (const scene::Primitive& p : me.primitives)
            for (u32 i = 0; i < p.index_count; i += 3) {
                put32(f, u32(p.texture)); put32(f, p.flags);
                for (int k = 0; k < 3; ++k) {
                    const scene::Vertex& v = me.vertices[me.indices[p.first_index + i + k]];
                    float x = v.pos[0], y = v.pos[1], z = v.pos[2];
                    putf(f, T[0] * x + T[4] * y + T[8] * z + T[12]);
                    putf(f, T[1] * x + T[5] * y + T[9] * z + T[13]);
                    putf(f, T[2] * x + T[6] * y + T[10] * z + T[14]);
                    putf(f, v.uv[0]); putf(f, v.uv[1]); put32(f, v.color);
                }
            }
    }
    std::fclose(f);
}

static scene::Model build(ByteSpan s, float picture_scale) {
    mdls::Scene sc;
    sc.color_scale = race::stored_color_scale(picture_scale);
    mdls::ConvertStats st;
    const Bytes block = mdls::to_gtm1(s, &st, sc);
    const gt3r::gtm1::Gtm1 g = gt3r::gtm1::Gtm1::parse(block);
    gt3r::gtm1::Options o;
    o.reflection = o.road_sheen = o.frame_alpha = true;
    o.course_env_maps = true;
    o.alpha_test = true;
    o.gs_state = true;
    race::use_node_fog(o);
    scene::Model m = gt3r::gtm1::build_model(g, o, "x");
    std::printf("  converted: %zu shapes, %zu packets (%zu packed), %zu unknown unpacks, %zu commands\n", st.shapes, st.packets,
                st.packed_packets, st.unknown_unpacks, st.commands);
    return m;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: crstool sections <crs> | model <crs> <slot> [dump] | road <crs> [height x z] | ad <file.ad> | vis <crs> <slot>\n");
        return 2;
    }
    const std::string cmd = argv[1];
    try {
        const Bytes data = load(argv[2]);
        if (cmd == "ad") {
            const course::AiData ai = course::AiData::parse(data);
            for (int l = 0; l < course::AiData::kLines; ++l) {
                const auto& L = ai.lines[l];
                if (L.empty()) continue;
                std::printf("line %d: %zu points; first (%.1f, %.1f) h %.3f r %.1f k %d\n", l, L.size(), L[0].x, L[0].y, L[0].heading,
                            L[0].radius, L[0].kind);
            }
            for (int c = 0; c < course::AiData::kClasses; ++c) std::printf("set %d: %s\n", c, ai.sets[c] ? "yes" : "no");
            return 0;
        }
        if (cmd == "sim") {
            // sim <crs> <ad>: the road as the simulation reads it and the drivers' lines prepared on it
            const course::CourseFile file = course::CourseFile::parse(data);
            const course::Runway road = course::Runway::parse(file.section(data, course::kSlotRunway));
            const sim::RoadGround ground(road);
            const Bytes adb = load(argv[3]);
            const course::AiData ai = course::AiData::parse(adb);
            sim::ai::Tables tables;
            const signed char rows[8][6] = {{-1, -1, -1, -1, -1, -1}, {1, 6, 2, -1, -1, -1}, {2, 6, 1, -1, -1, -1}, {3, -1, -1, -1, -1, -1},
                                   {4, -1, -1, -1, -1, -1}, {5, -1, -1, -1, -1, -1}, {6, 1, 2, -1, -1, -1}, {7, 6, -1, -1, -1, -1}};
            for (int r = 0; r < 8; ++r) for (int c = 0; c < 6; ++c) tables.fallback[size_t(r)][size_t(c)] = rows[r][c];
            const sim::ai::CourseLines lines(ai, ground, tables);
            std::printf("lap %.1f\n", lines.lap());
            for (int k = 0; k < 8; ++k) {
                const auto& L = lines.line(k);
                if (L.empty()) { std::printf("line %d: none\n", k); continue; }
                int falls = 0, off = 0; float hmin = 1e9f, hmax = -1e9f;
                for (size_t i = 0; i < L.size(); ++i) {
                    if (i && L[i].dist < L[i - 1].dist) ++falls;
                    hmin = std::min(hmin, L[i].height), hmax = std::max(hmax, L[i].height);
                    gt3r::ee::F p[3] = {gt3r::ee::F(L[i].x), gt3r::ee::F(L[i].height + 1), gt3r::ee::F(-L[i].y)};
                    bool found = false; ground.course_distance(p, -1, &found); off += !found;
                }
                std::printf("line %d: %zu points, dist %.1f .. %.1f, %d falls, %d off the gates, heights %.2f .. %.2f\n", k, L.size(),
                            L.front().dist, L.back().dist, falls, off, hmin, hmax);
            }
            for (int k : {1, 2}) {
                std::printf("file line %d:", k);
                for (const course::AiLinePoint& q : ai.lines[size_t(k)]) {
                    sim::GroundHit h;
                    const float x = -q.x, z = q.y;
                    float y = 0;
                    if (!road.height_at(x, z, 1000, y)) { std::printf(" [no road]"); continue; }
                    gt3r::ee::F p[3] = {gt3r::ee::F(x), gt3r::ee::F(y + 1), gt3r::ee::F(z)};
                    bool found = false;
                    const float d = ground.course_distance(p, -1, &found).host();
                    std::printf(found ? " %.0f" : " [off %.0f,%.0f]", found ? d : x, z);
                }
                std::printf("\n");
            }
            for (size_t i = 0; i < road.grid.size(); ++i) {
                float v = 0; const bool ok = ground.distance_along(road.grid[i].pos, v);
                sim::GroundHit h; const bool on = ground.at_place(road.grid[i].pos, h);
                std::printf("grid %zu: along %s %.1f, road %s %.2f\n", i, ok ? "at" : "NONE", v, on ? "at" : "NONE", h.point.y);
            }
            {
                const sim::collide::Walls walls(road, ground);
                size_t total = 0, none = 0;
                const auto& L = lines.line(6);
                for (const auto& q : L) {
                    std::vector<int> out;
                    const gt3r::ee::F x(q.x), z(-q.y), r(15.0f);
                    walls.each(-1, x - r, z - r, x + r, z + r, out);
                    total += out.size(); none += out.empty();
                }
                std::printf("walls within 15 m of line 6's points: %.1f on average, %zu points with none\n", double(total) / double(L.size()), none);
            }
            sim::ai::CourseLines::StartPlace sp;
            for (float s : {-300.0f, -100.0f, -20.0f, 0.0f, 5.0f, 50.0f, 500.0f}) {
                if (lines.start_place(6, gt3r::ee::F(s), false, sp))
                    std::printf("start place s=%.0f: sim (%.1f, %.1f) = course (%.1f, %.1f) h %.2f heading %.3f hint %d\n", s, sp.x.host(), sp.y.host(), sp.x.host(), -sp.y.host(), sp.h.host(), sp.heading.host(), sp.hint);
                else std::printf("start place s=%.0f: none\n", s);
            }
            return 0;
        }
        const course::CourseFile file = course::CourseFile::parse(data);
        if (cmd == "sections") {
            for (const course::Section& s : file.sections())
                std::printf("%2d %-5s 0x%08X %9u\n", s.slot, s.tag.c_str(), s.offset, s.size);
            return 0;
        }
        const ByteSpan env = file.section(data, course::kSlotEnv);
        const float pscale = env.size() >= 0x3C ? rdf(env, 0x38) : 1.0f;
        if (cmd == "model") {
            const int slot = std::atoi(argv[3]);
            const ByteSpan s = file.section(data, slot);
            const mdls::Header h = mdls::read_header(s);
            std::printf("slot %d: %u models, %u shapes, %u materials, %u sets x %u lists\n", slot, h.models, h.shapes, h.materials,
                        h.texture_sets, h.texture_lists);
            scene::Model m = build(s, pscale);
            size_t tris = 0, prims = 0;
            for (auto& me : m.meshes) { prims += me.primitives.size(); for (auto& p : me.primitives) tris += p.index_count / 3; }
            m.compute_bounds();
            std::printf("  %zu meshes, %zu primitives, %zu triangles, %zu textures; bounds (%.1f %.1f %.1f) .. (%.1f %.1f %.1f)\n",
                        m.meshes.size(), prims, tris, m.textures.size(), m.bounds_min[0], m.bounds_min[1], m.bounds_min[2],
                        m.bounds_max[0], m.bounds_max[1], m.bounds_max[2]);
            if (argc > 4) dump_model(m, argv[4]);
            return 0;
        }
        if (cmd == "map") {
            const race::CourseMap m = race::CourseMap::parse(file.section(data, course::kSlotMiniMap));
            std::printf("map: %ux%u, centre (%.1f, %.1f), scale %.3f px/m, rotation %.1f\n", m.image.width, m.image.height, m.center_x,
                        m.center_z, m.scale, m.rotation);
            if (argc > 3 && !m.image.rgba.empty()) {
                std::FILE* f = std::fopen(argv[3], "wb");
                std::fprintf(f, "P7\nWIDTH %u\nHEIGHT %u\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", m.image.width, m.image.height);
                std::fwrite(m.image.rgba.data(), 4, m.image.rgba.size(), f);
                std::fclose(f);
            }
            return 0;
        }
        if (cmd == "vis") {
            const int slot = std::atoi(argv[3]);
            const auto v = gt3r::course::Visibility::parse(file.section(data, slot));
            std::printf("slot %d: %s\n", slot, v.empty() ? "empty" : "lists");
            return 0;
        }
        if (cmd == "road") {
            const course::Runway r = course::Runway::parse(file.section(data, course::kSlotRunway));
            std::printf("road: %zu vertices, %zu triangles, %zu clusters, depth %u, %zu wall vertices, %zu checkpoints, %zu grid, lap %.1f\n",
                        r.vertices.size(), r.triangles.size(), r.clusters.size(), r.tree_depth, r.wall_vertices.size(),
                        r.checkpoints.size(), r.grid.size(), r.length);
            for (size_t i = 0; i < r.grid.size(); ++i) {
                float y = 0; int t = -1;
                const bool ok = r.height_at(r.grid[i].pos.x, r.grid[i].pos.z, r.grid[i].pos.y + 5, y, &t);
                std::printf("  grid %zu (%.1f %.1f %.1f) h %.3f: road %s %.2f\n", i, r.grid[i].pos.x, r.grid[i].pos.y, r.grid[i].pos.z,
                            r.grid[i].heading, ok ? "at" : "NONE", y);
            }
            if (argc > 3) {
                // points file: lines "x z ymax" -> prints y or nan
                std::FILE* f = std::fopen(argv[3], "r");
                float x, z, ym; size_t n = 0, miss = 0;
                while (std::fscanf(f, "%f %f %f", &x, &z, &ym) == 3) {
                    float y = 0; ++n;
                    if (!r.height_at(x, z, ym, y)) ++miss;
                }
                std::printf("  %zu points asked, %zu off the road\n", n, miss);
            }
            return 0;
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 2;
}
