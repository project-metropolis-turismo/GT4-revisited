#pragma once
// Ours: a picture font from a mod's files, for its front and home pages (app/screen_mod_front.cpp,
// app/screen_mod_home.cpp). An .ini: [font] picture = <a PNG in the mod's files, its letters white on clear>, height =
// <pixels>, scale = <the size it is drawn at, default 1>, gap = <the pixels between letters, default 1>; [glyphs]
// <character code> = x, y, width (its place in the picture, its height the font's). The space a gap of its glyph's width.

#include "base/log.h"
#include "formats/png_reader.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_render.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace gt4r {

// A PNG of the mod's files as a texture (nullptr, logged, when it cannot be read).
inline SDL_Texture* load_mod_png(SDL_Renderer* renderer, gt3r::Vfs& vfs, const std::string& path, SDL_ScaleMode mode) {
    try {
        const std::optional<Bytes> f = vfs.read(path);
        if (!f) throw FormatError("not in the mod's files");
        const gt3r::PngImage png = gt3r::decode_png(*f, 4096);
        SDL_Texture* t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, int(png.width), int(png.height));
        if (t) {
            SDL_UpdateTexture(t, nullptr, png.rgba.data(), int(png.width * 4));
            SDL_SetTextureScaleMode(t, mode);
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        }
        return t;
    } catch (const std::exception& e) {
        LOG_WARN("Mod picture %s: %s", path.c_str(), e.what());
        return nullptr;
    }
}

class PictureFont {
public:
    PictureFont() = default;
    PictureFont(const PictureFont&) = delete;
    PictureFont& operator=(const PictureFont&) = delete;
    ~PictureFont() {
        if (picture_) SDL_DestroyTexture(picture_);
    }

    bool ok() const { return picture_ != nullptr; }
    float height() const { return height_ * scale_; }
    float scale() const { return scale_; }
    void set_scale(float s) { scale_ = s; }

    bool load(SDL_Renderer* renderer, gt3r::Vfs& vfs, const std::string& path) {
        const std::optional<Bytes> f = vfs.read(path);
        if (!f) {
            LOG_WARN("Picture font %s: not in the mod's files", path.c_str());
            return false;
        }
        std::string section, picture;
        const std::string text(f->begin(), f->end());
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(at, end - at);
            at = end + 1;
            if (const size_t c = line.find(';'); c != std::string::npos) line.resize(c);
            trim(line);
            if (line.empty()) continue;
            if (line.front() == '[') {
                section = line;
                continue;
            }
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = line.substr(0, eq), value = line.substr(eq + 1);
            trim(key), trim(value);
            if (section == "[font]" && key == "picture") picture = value;
            else if (section == "[font]" && key == "height") height_ = float(std::atof(value.c_str()));
            else if (section == "[font]" && key == "scale") scale_ = std::clamp(float(std::atof(value.c_str())), 0.1f, 8.0f);
            // (edge: texels drawn round each glyph's cell, 0 .. 1: for a picture whose cells have clear pixels between them,
            // so a stroke in a cell's last column or row is drawn whole)
            else if (section == "[font]" && key == "edge") edge_ = std::clamp(float(std::atof(value.c_str())), 0.0f, 1.0f);
            else if (section == "[font]" && key == "gap") gap_ = std::clamp(float(std::atof(value.c_str())), -8.0f, 8.0f);
            else if (section == "[glyphs]") {
                int gx = 0, gy = 0, gw = 0;
                if (std::sscanf(value.c_str(), "%d , %d , %d", &gx, &gy, &gw) == 3) glyphs_[std::atoi(key.c_str())] = SDL_FRect{float(gx), float(gy), float(gw), 0};
            }
        }
        if (picture.empty() || height_ <= 0 || glyphs_.empty()) {
            LOG_WARN("Picture font %s: no picture, height or glyphs", path.c_str());
            return false;
        }
        for (auto& [code, r] : glyphs_) r.h = height_;
        picture_ = load_mod_png(renderer, vfs, picture, SDL_SCALEMODE_LINEAR);
        return picture_ != nullptr;
    }

    // A line's width at `px` (the page's pixels to the screen's) and the font's scale.
    float width(const std::string& s, float px) const {
        float w = 0;
        for (const unsigned char ch : s)
            if (const auto it = glyphs_.find(ch); it != glyphs_.end()) w += it->second.w + gap_;
        return w * px * scale_;
    }

    // A line from (x, y) on the screen; `px` the page's pixels to the screen's, `mul` a size on top of the font's
    // (`mul_y` its height's instead, if above 0).
    void draw(SDL_Renderer* r, const std::string& s, float x, float y, float px, SDL_FColor color, float mul = 1, float mul_y = 0) const {
        if (!picture_) return;
        const float k = px * scale_ * mul, ky = mul_y > 0 ? px * scale_ * mul_y : k;
        SDL_SetTextureColorModFloat(picture_, color.r, color.g, color.b);
        SDL_SetTextureAlphaModFloat(picture_, color.a);
        for (const unsigned char ch : s) {
            const auto it = glyphs_.find(ch);
            if (it == glyphs_.end()) continue;
            const SDL_FRect& cell = it->second;
            // (half a texel more on each side: a stroke in a glyph's last column or row is drawn whole, not half of it)
            const SDL_FRect src{cell.x - edge_, cell.y - edge_, cell.w + 2 * edge_, cell.h + 2 * edge_};
            const SDL_FRect dst{x - edge_ * k, y - edge_ * ky, src.w * k, src.h * ky};
            if (ch != ' ') SDL_RenderTexture(r, picture_, &src, &dst);
            x += (cell.w + gap_) * k;
        }
    }

    // A line turned `degrees` (clockwise) about its centre (cx, cy) on the screen, `mul` a size on top of the font's.
    void draw_turned(SDL_Renderer* r, const std::string& s, float cx, float cy, float px, SDL_FColor color, float degrees, float mul = 1) const {
        if (!picture_) return;
        const float k = px * scale_ * mul, w = width(s, px) * mul, h = height_ * k;
        const float a = degrees * 3.14159265f / 180, c = std::cos(a), sn = std::sin(a);
        SDL_SetTextureColorModFloat(picture_, color.r, color.g, color.b);
        SDL_SetTextureAlphaModFloat(picture_, color.a);
        float x = -w / 2;
        for (const unsigned char ch : s) {
            const auto it = glyphs_.find(ch);
            if (it == glyphs_.end()) continue;
            const SDL_FRect& cell = it->second;
            const SDL_FRect src{cell.x - edge_, cell.y - edge_, cell.w + 2 * edge_, cell.h + 2 * edge_};
            const float gw = cell.w * k, gx = x + gw / 2; // (the glyph's centre from the line's, before the turn)
            const SDL_FRect dst{cx + gx * c - src.w * k / 2, cy + gx * sn - src.h * k / 2, src.w * k, src.h * k};
            if (ch != ' ') SDL_RenderTextureRotated(r, picture_, &src, &dst, degrees, nullptr, SDL_FLIP_NONE);
            x += (cell.w + gap_) * k;
        }
    }

    // Words in lines no wider than `width` (screen pixels).
    std::vector<std::string> wrap(const std::string& s, float width_px, float px) const {
        std::vector<std::string> lines;
        std::string line, word;
        const auto flush_word = [&] {
            if (word.empty()) return;
            const std::string tried = line.empty() ? word : line + " " + word;
            if (!line.empty() && width(tried, px) > width_px) lines.push_back(line), line = word;
            else line = tried;
            word.clear();
        };
        for (const char c : s) {
            if (c == ' ') flush_word();
            else word += c;
        }
        flush_word();
        if (!line.empty()) lines.push_back(line);
        return lines;
    }

private:
    static void trim(std::string& s) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        size_t i = 0;
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        s.erase(0, i);
    }

    SDL_Texture* picture_ = nullptr;
    float gap_ = 1;
    float edge_ = 0; // [font] edge // ([font] gap)
    float height_ = 0, scale_ = 1;
    std::map<int, SDL_FRect> glyphs_;
};

} // namespace gt4r
