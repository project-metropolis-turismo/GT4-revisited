// Ours: a mod events list's front page (title_menu = yes, formats/db/mod_events.h), opened from its entry on the title menu
// (app/title_entry.h): the list's picture (front_picture) brightened in from black over half a second, its music
// (front_music) looping; Cross or Start opens the list (make_mod_list_screen) with its own music (menu_music) if any, Triangle darkens out and goes back to the
// title. Without a picture the list's title shows on black; without music it is silent.

#include "gt4r/app/app.h"

#include "audio/audio_engine.h"
#include "base/log.h"
#include "formats/png_reader.h"
#include "gt4r/audio/sound_driver.h"
#include "gt4r/formats/db/mod_events.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_render.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <utility>

namespace gt4r {

namespace {

constexpr float kFadeIn = 0.5f, kFadeOut = 0.4f;
constexpr float kMusicLevel = 115.0f / 128.0f; // (a new game's music option, as the menus' streams play)

class ModFrontScreen : public Screen {
public:
    ModFrontScreen(App& app, std::string list, std::function<void()> on_leave) : app_(app), list_(std::move(list)), on_leave_(std::move(on_leave)) {
        gt3r::Vfs* vfs = app.vfs();
        if (!vfs) return;
        const std::vector<db::ModEventList> lists = db::read_mod_events(
            [vfs](const std::string& dir) { return vfs->list_dir(dir); },
            [vfs](const std::string& path) -> std::optional<std::string> {
                const std::optional<Bytes> b = vfs->read(path);
                if (!b) return std::nullopt;
                return std::string(b->begin(), b->end());
            });
        std::string font_path;
        for (const db::ModEventList& l : lists)
            if (l.file == list_) {
                title_ = l.title, picture_path_ = l.front_picture, music_ = host_path(*vfs, l.front_music), menu_music_ = host_path(*vfs, l.menu_music);
                text_ = l.front_text, text_y_ = float(l.front_text_y), font_path = l.front_font;
            }
        if (!picture_path_.empty()) picture_ = load_png(*vfs, picture_path_, SDL_SCALEMODE_LINEAR);
        if (!font_path.empty()) load_font(*vfs, font_path);
        start_music();
        LOG_INFO("Front page of %s: picture %s, music %s", list_.c_str(), picture_ ? picture_path_.c_str() : "none", music_.empty() ? "none" : music_.c_str());
    }
    ~ModFrontScreen() override {
        if (picture_) SDL_DestroyTexture(picture_);
        if (font_.picture) SDL_DestroyTexture(font_.picture);
    }

    bool follows_aspect() const override { return true; }

    void update(App& app, double dt) override {
        // Back from the list: the front page's music again (the list's own was playing, or a race took it).
        if (std::exchange(listed_, false) && !menu_music_.empty()) app.audio().stop_music();
        if (!leaving_ && !music_.empty() && !app.audio().music_playing()) start_music();
        if (leaving_) {
            out_ += float(dt);
            if (!music_.empty()) app.audio().set_stream_level(audio::stream_request(kMusicLevel * std::max(0.0f, 1 - out_ / kFadeOut)));
            if (out_ >= kFadeOut) {
                if (!music_.empty()) app.audio().stop_music();
                if (on_leave_) on_leave_();
                return app.pop();
            }
            return;
        }
        in_ = std::min(kFadeIn, in_ + float(dt));
        clock_ += float(dt);
        if (in_ < kFadeIn * 0.5f) return; // (no keys while it is still dark)
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
            if (!menu_music_.empty()) app.audio().stop_music(); // (the list starts its own)
            listed_ = true;
            app.push(make_mod_list_screen(app, list_, menu_music_));
        } else if (app.menu().pressed(PadButton::Triangle)) {
            leaving_ = true;
        }
    }

    void render(App&, Ui& ui) override {
        const float scale = float(Ui::kHeight) / 480.0f, x = (ui.width() - 640 * scale) / 2;
        ui.fill(0, 0, ui.width(), Ui::kHeight, {0, 0, 0});
        const float level = std::clamp(leaving_ ? 1 - out_ / kFadeOut : in_ / kFadeIn, 0.0f, 1.0f);
        if (picture_) {
            const u8 c = u8(level * 255);
            SDL_SetTextureColorMod(picture_, c, c, c);
            const SDL_FRect dst{x, 0, 640 * scale, 480 * scale};
            SDL_RenderTexture(app_.renderer(), picture_, nullptr, &dst);
        } else {
            const u8 c = u8(level * 255);
            ui.text(x + 40, 200 * scale, title_.empty() ? list_ : title_, Color{c, c, c});
        }
        // The line, pulsing once the page is in (a second and a half a beat).
        if (!text_.empty() && in_ >= kFadeIn) {
            const float pulse = 0.6f + 0.4f * std::cos(clock_ * 2 * 3.14159265f / 1.5f);
            const float a = std::clamp(pulse * level, 0.0f, 1.0f);
            if (font_.picture) draw_line(x, scale, a);
            else ui.text(x + (640 * scale - ui.text_width(text_)) / 2, text_y_ * scale, text_, Color{255, 255, 255, u8(a * 255)});
        }
    }

private:
    // A picture font (front_font): its picture and each character's place, all its height.
    struct Font {
        SDL_Texture* picture = nullptr;
        float height = 0, scale = 1; // (scale: drawn at that size)
        std::map<int, SDL_FRect> glyphs;
    };

    SDL_Texture* load_png(gt3r::Vfs& vfs, const std::string& path, SDL_ScaleMode mode) {
        try {
            const std::optional<Bytes> f = vfs.read(path);
            if (!f) throw FormatError("not in the mod's files");
            const gt3r::PngImage png = gt3r::decode_png(*f, 4096);
            SDL_Texture* t = SDL_CreateTexture(app_.renderer(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, int(png.width), int(png.height));
            if (t) {
                SDL_UpdateTexture(t, nullptr, png.rgba.data(), int(png.width * 4));
                SDL_SetTextureScaleMode(t, mode);
                SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
            }
            return t;
        } catch (const std::exception& e) {
            LOG_WARN("Front page of %s: %s: %s", list_.c_str(), path.c_str(), e.what());
            return nullptr;
        }
    }

    // [font] picture = <path in the mod's files>, height = <pixels>, scale = <size drawn, default 1>; [glyphs] <character
    // code> = x, y, width. The space is a gap of its glyph's width, not drawn.
    void load_font(gt3r::Vfs& vfs, const std::string& path) {
        const std::optional<Bytes> f = vfs.read(path);
        if (!f) return LOG_WARN("Front page of %s: the font %s is not in the mod's files", list_.c_str(), path.c_str());
        std::string section, picture;
        const std::string text(f->begin(), f->end());
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(at, end - at);
            at = end + 1;
            if (const size_t c = line.find(';'); c != std::string::npos) line.resize(c);
            while (!line.empty() && std::isspace(u8(line.back()))) line.pop_back();
            while (!line.empty() && std::isspace(u8(line.front()))) line.erase(0, 1);
            if (line.empty()) continue;
            if (line.front() == '[') {
                section = line;
                continue;
            }
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = line.substr(0, eq), value = line.substr(eq + 1);
            while (!key.empty() && std::isspace(u8(key.back()))) key.pop_back();
            while (!value.empty() && std::isspace(u8(value.front()))) value.erase(0, 1);
            if (section == "[font]" && key == "picture") picture = value;
            else if (section == "[font]" && key == "height") font_.height = float(std::atof(value.c_str()));
            else if (section == "[font]" && key == "scale") font_.scale = std::clamp(float(std::atof(value.c_str())), 0.1f, 8.0f);
            else if (section == "[glyphs]") {
                int gx = 0, gy = 0, gw = 0;
                if (std::sscanf(value.c_str(), "%d , %d , %d", &gx, &gy, &gw) == 3) font_.glyphs[std::atoi(key.c_str())] = SDL_FRect{float(gx), float(gy), float(gw), 0};
            }
        }
        if (picture.empty() || font_.height <= 0 || font_.glyphs.empty())
            return LOG_WARN("Front page of %s: the font %s has no picture, height or glyphs", list_.c_str(), path.c_str());
        for (auto& [code, r] : font_.glyphs) r.h = font_.height;
        font_.picture = load_png(vfs, picture, SDL_SCALEMODE_LINEAR);
    }

    // The line in the picture font, centred on the 640 x 480 page, its letters a pixel apart (at the font's size).
    void draw_line(float x, float scale, float alpha) {
        const float s = scale * font_.scale;
        float width = 0;
        for (const unsigned char ch : text_)
            if (const auto it = font_.glyphs.find(ch); it != font_.glyphs.end()) width += it->second.w + 1;
        float at = x + (640 * scale - width * s) / 2;
        SDL_SetTextureAlphaModFloat(font_.picture, alpha);
        for (const unsigned char ch : text_) {
            const auto it = font_.glyphs.find(ch);
            if (it == font_.glyphs.end()) continue;
            const SDL_FRect& src = it->second;
            const SDL_FRect dst{at, text_y_ * scale, src.w * s, src.h * s};
            if (ch != ' ') SDL_RenderTexture(app_.renderer(), font_.picture, &src, &dst);
            at += (src.w + 1) * s;
        }
    }

    // A file of the mod's files as a path on the host (the engine's file player reads the host's), "" when no active mod has it.
    static std::string host_path(gt3r::Vfs& vfs, const std::string& path) {
        if (path.empty()) return {};
        const std::string from = vfs.source_of(path);
        for (const gt3r::ModInfo& m : vfs.mods())
            if (m.id == from && m.active()) return m.root + "/files/" + path;
        LOG_WARN("Front page: the music %s is not in an active mod's files", path.c_str());
        return {};
    }
    void start_music() {
        if (music_.empty()) return;
        if (!app_.audio().play_music_file(music_, true, audio::stream_request(kMusicLevel))) LOG_WARN("Front page: the music %s did not play", music_.c_str()), music_.clear();
    }

    App& app_;
    std::string list_, title_, picture_path_, music_, menu_music_;
    std::function<void()> on_leave_;
    SDL_Texture* picture_ = nullptr;
    std::string text_;
    float text_y_ = 380;
    Font font_;
    float in_ = 0, out_ = 0, clock_ = 0;
    bool leaving_ = false, listed_ = false;
};

} // namespace

std::unique_ptr<Screen> make_mod_front_screen(App& app, const std::string& list, std::function<void()> on_leave) {
    return std::make_unique<ModFrontScreen>(app, list, std::move(on_leave));
}

} // namespace gt4r
