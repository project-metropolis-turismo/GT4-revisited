// Ours: a mod events list's front page (title_menu = yes, formats/db/mod_quick_events.h), opened from its entry on the title menu
// (app/title_entry.h): the list's picture (front_picture) brightened in from black over half a second, its music
// (front_music) looping; Cross or Start opens its home page (make_mod_home_screen) or else the list (make_mod_list_screen),
// with its own music (menu_music) if any; Triangle darkens out and goes back to the
// title. Without a picture the list's title shows on black; without music it is silent.

#include "gt4r/app/app.h"
#include "gt4r/app/picture_font.h"

#include "audio/audio_engine.h"
#include "base/log.h"
#include "formats/png_reader.h"
#include "gt4r/audio/sound_driver.h"
#include "gt4r/formats/db/mod_quick_events.h"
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
                text_ = l.front_text, text_y_ = float(l.front_text_y), font_path = l.front_font, home_ = l.home.has_value();
                blink_on_ = l.front_text_on, blink_off_ = l.front_text_off, blink_lead_ = l.front_text_lead;
                after_ = l.front_text_after < 0 ? kFadeIn : l.front_text_after;
                grey_ = l.front_text_grey, shadow_x_ = l.front_text_shadow_x, shadow_y_ = l.front_text_shadow_y, shadow_a_ = l.front_text_shadow_a;
            }
        if (!picture_path_.empty()) picture_ = load_mod_png(app.renderer(), *vfs, picture_path_, SDL_SCALEMODE_LINEAR);
        if (!font_path.empty()) font_.load(app.renderer(), *vfs, font_path);
        start_music();
        LOG_INFO("Front page of %s: picture %s, music %s", list_.c_str(), picture_ ? picture_path_.c_str() : "none", music_.empty() ? "none" : music_.c_str());
    }
    ~ModFrontScreen() override {
        if (picture_) SDL_DestroyTexture(picture_);
    }

    bool follows_aspect() const override { return true; }
    gt3r::TouchLayout touch_layout() const override { return gt3r::TouchLayout::Menu; } // (read by the pad, as the game's menus)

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
            app.push(home_ ? make_mod_home_screen(app, list_, menu_music_) : make_mod_list_screen(app, list_, menu_music_));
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
        // The line, from `after_` on.
        if (!text_.empty() && clock_ >= after_) {
            // A blink (its cycle running from the page's opening, `lead` into it) or a soft pulse.
            const float pulse = blink_on_ > 0 ? (std::fmod(clock_ + blink_lead_, blink_on_ + blink_off_) < blink_on_ ? 1.0f : 0.0f)
                                               : 0.6f + 0.4f * std::cos(clock_ * 2 * 3.14159265f / 1.5f);
            const float a = std::clamp(pulse * level, 0.0f, 1.0f);
            if (font_.ok()) {
                const float tx = x + (640 * scale - font_.width(text_, scale)) / 2, ty = text_y_ * scale;
                if (shadow_a_ > 0) font_.draw(app_.renderer(), text_, tx + shadow_x_ * scale, ty + shadow_y_ * scale, scale, {0, 0, 0, shadow_a_ * a});
                font_.draw(app_.renderer(), text_, tx, ty, scale, {grey_, grey_, grey_, a});
            } else {
                const u8 g = u8(grey_ * 255);
                ui.text(x + (640 * scale - ui.text_width(text_)) / 2, text_y_ * scale, text_, Color{g, g, g, u8(a * 255)});
            }
        }
    }

private:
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
    float grey_ = 1, shadow_x_ = 0, shadow_y_ = 0, shadow_a_ = 0; // the line's brightness and its shadow
    PictureFont font_;
    float in_ = 0, out_ = 0, clock_ = 0, after_ = kFadeIn, blink_on_ = 0, blink_off_ = 0, blink_lead_ = 0;
    bool leaving_ = false, listed_ = false, home_ = false;
};

} // namespace

std::unique_ptr<Screen> make_mod_front_screen(App& app, const std::string& list, std::function<void()> on_leave) {
    return std::make_unique<ModFrontScreen>(app, list, std::move(on_leave));
}

} // namespace gt4r
