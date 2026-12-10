// Ours: a mod events list's chapters as pages of their own ([chapters_page], [chapter_page], formats/db/mod_events.h),
// opened from its home page (app/screen_mod_home.cpp) by an item that opens the events. The home page's picture and look
// (its fonts, its cursor's layers, its help text's timing: app/mod_menu_draw.h).
//
// The chapters page: each chapter's label (its `label`, else its name) with its `rank` in gold over it and the `mark`
// picture beside it; the one under the cursor at (x, y), the next ones `step` higher each, gliding into place as the
// cursor moves (Up: the next chapter, Down: the one before). A chapter opens once the one before it is won (each of its
// events won); one not open yet is dimmed and does not open. Cross opens the chapter's page.
//
// A chapter's page: its events as a strip of icons in boxes ([kind] icon by the event's `kind`, `done_mark` over a won
// one's), Left and Right move along it; the box over the strip shows the event under the cursor: its kind's logo, where
// it is raced (`where`, else its name) and its state. The chapter's label under the box, and a note on the right (the
// chapter open, or won). Cross opens the event's page (make_mod_list_screen, that event alone), Triangle goes back.

#include "gt4r/app/app.h"
#include "gt4r/app/mod_menu_draw.h"
#include "gt4r/app/picture_font.h"

#include "audio/audio_engine.h"
#include "base/log.h"
#include "base/config.h"
#include "gt4r/audio/app_sound.h"
#include "gt4r/audio/sound_driver.h"
#include "gt4r/formats/db/mod_events.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_render.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace gt4r {

namespace {

constexpr float kFadeIn = 0.35f;
constexpr float kMusicLevel = 115.0f / 128.0f;
constexpr const char* kEventsSection = "quickrace_mod_events"; // (app/screen_quick_race.cpp's: "won" by event)
const SDL_FColor kGold{0.75f, 0.56f, 0.0f, 1};

// What both pages share: the list, its home page's look, its pictures, its music, the fade in.
class ModChapterBase : public Screen {
public:
    ModChapterBase(App& app, std::string list, std::string music) : app_(app), list_(std::move(list)), music_(std::move(music)) {
        gt3r::Vfs* vfs = app.vfs();
        if (!vfs) return;
        const std::vector<db::ModEventList> lists = db::read_mod_events(
            [vfs](const std::string& dir) { return vfs->list_dir(dir); },
            [vfs](const std::string& path) -> std::optional<std::string> {
                const std::optional<Bytes> b = vfs->read(path);
                if (!b) return std::nullopt;
                return std::string(b->begin(), b->end());
            });
        for (const db::ModEventList& l : lists)
            if (l.file == list_) data_ = l;
        if (data_.home) home_ = *data_.home;
        picture_ = picture(home_.picture);
        if (!home_.item_font.empty() && items_font_.load(app.renderer(), *vfs, home_.item_font) && home_.item_scale > 0)
            items_font_.set_scale(home_.item_scale);
        if (!home_.help_font.empty()) help_font_.load(app.renderer(), *vfs, home_.help_font);
    }
    ~ModChapterBase() override {
        for (auto& [path, t] : pictures_)
            if (t) SDL_DestroyTexture(t);
    }
    bool follows_aspect() const override { return true; }

protected:
    // A picture of the mod's files, loaded once ("": none).
    SDL_Texture* picture(const std::string& path) {
        if (path.empty() || !app_.vfs()) return nullptr;
        auto [it, fresh] = pictures_.try_emplace(path, nullptr);
        if (fresh) it->second = load_mod_png(app_.renderer(), *app_.vfs(), path, SDL_SCALEMODE_LINEAR);
        return it->second;
    }
    const db::ModEventList::Kind* kind_of(const db::ModEvent& e) const {
        for (const db::ModEventList::Kind& k : data_.kinds)
            if (!e.kind.empty() && k.id == e.kind) return &k;
        return nullptr;
    }
    bool won(const db::ModEvent& e) const { return app_.config().get(kEventsSection, list_ + "#" + e.id).value_or("") == "won"; }
    bool chapter_won(size_t c) const {
        const db::ModEventChapter& ch = data_.chapters[c];
        return !ch.events.empty() && std::all_of(ch.events.begin(), ch.events.end(), [&](const db::ModEvent& e) { return won(e); });
    }
    bool chapter_open(size_t c) const { return c == 0 || chapter_won(c - 1); }
    static std::string label_of(const db::ModEventChapter& c) { return c.label.empty() ? c.name : c.label; }

    void step(App& app, double dt) {
        if (!music_.empty() && !app.audio().music_playing() && !app.audio().play_music_file(music_, true, audio::stream_request(kMusicLevel)))
            LOG_WARN("Chapters: the music %s did not play", music_.c_str()), music_.clear();
        in_ = std::min(kFadeIn, in_ + float(dt));
        clock_ += float(dt), help_since_ += float(dt);
    }
    void beep(const char* s) {
        if (audio::AppSound* sound = app_.sound()) sound->menu().play(s);
    }
    // The page: black, the home page's picture dimmed; returns its pixels to the screen's, its left and its fade.
    void backdrop(Ui& ui, float& px, float& x0, float& level) {
        px = float(Ui::kHeight) / 480.0f, x0 = (ui.width() - 640 * px) / 2, level = std::clamp(in_ / kFadeIn, 0.0f, 1.0f);
        ui.fill(0, 0, ui.width(), Ui::kHeight, {0, 0, 0});
        if (picture_) {
            const float c = level * (1 - home_.dim);
            SDL_SetTextureColorModFloat(picture_, c, c, c), SDL_SetTextureAlphaModFloat(picture_, 1);
            const SDL_FRect dst{x0, 0, 640 * px, 480 * px};
            SDL_RenderTexture(app_.renderer(), picture_, nullptr, &dst);
        }
    }
    // A picture at its own size (page pixels) from (x, y), tinted.
    void draw_picture(SDL_Texture* t, float x, float y, float px, SDL_FColor c, float k = 1) {
        if (!t) return;
        float w = 0, h = 0;
        SDL_GetTextureSize(t, &w, &h);
        SDL_SetTextureColorModFloat(t, c.r, c.g, c.b), SDL_SetTextureAlphaModFloat(t, c.a);
        const SDL_FRect d{x, y, w * px * k, h * px * k};
        SDL_RenderTexture(app_.renderer(), t, nullptr, &d);
    }

    App& app_;
    std::string list_, music_;
    db::ModEventList data_;
    db::ModEventList::Home home_;
    SDL_Texture* picture_ = nullptr;
    PictureFont items_font_, help_font_;
    std::map<std::string, SDL_Texture*> pictures_;
    float in_ = 0, clock_ = 0, help_since_ = 0;
};

class ModChapterScreen : public ModChapterBase {
public:
    ModChapterScreen(App& app, std::string list, std::string music, size_t chapter) : ModChapterBase(app, std::move(list), std::move(music)), chapter_(chapter) {
        if (data_.chapter_page) page_ = *data_.chapter_page;
    }

    void update(App& app, double dt) override {
        step(app, dt);
        if (chapter_ >= data_.chapters.size() || app.menu().pressed(PadButton::Triangle)) return app.pop();
        const std::vector<db::ModEvent>& events = data_.chapters[chapter_].events;
        const int n = int(events.size());
        if (n == 0) return;
        if (app.menu().pressed(PadButton::Left)) cursor_ = (cursor_ + n - 1) % n, beep("cursor");
        if (app.menu().pressed(PadButton::Right)) cursor_ = (cursor_ + 1) % n, beep("cursor");
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
            beep("ok");
            app.push(make_mod_list_screen(app, list_, music_, false, events[size_t(cursor_)].id));
        }
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level);
        SDL_Renderer* r = app_.renderer();
        if (chapter_ >= data_.chapters.size()) return;
        const db::ModEventChapter& ch = data_.chapters[chapter_];
        const ModEventListPageCtx g{page_, x0, px};
        mod_menu::draw_tab(ui, r, help_font_, page_.title, x0, px, level);
        // The box: a light frame, a darker line in it, the dark inside.
        const float bx = g.x(page_.box_x), by = g.y(page_.box_y), bw = page_.box_width * px, bh = page_.box_height * px;
        ui.fill(bx, by, bw, bh, Color{115, 117, 117, u8(255 * level)});
        ui.fill(bx + 1 * px, by + 1 * px, bw - 2 * px, bh - 2 * px, Color{84, 84, 85, u8(255 * level)});
        ui.fill(bx + 2 * px, by + 2 * px, bw - 4 * px, bh - 4 * px, Color{2, 4, 6, u8(235 * level)});
        if (!ch.events.empty()) {
            const db::ModEvent& e = ch.events[size_t(std::clamp(cursor_, 0, int(ch.events.size()) - 1))];
            const db::ModEventList::Kind* k = kind_of(e);
            if (SDL_Texture* logo = k ? picture(k->logo) : nullptr) draw_picture(logo, bx + 16 * px, by + 9 * px, px, {1, 1, 1, level});
            else if (help_font_.ok()) help_font_.draw(r, e.kind.empty() ? e.name : e.kind, bx + 16 * px, by + 12 * px, px, {kGold.r, kGold.g, kGold.b, level});
            if (help_font_.ok()) {
                help_font_.draw(r, e.where.empty() ? e.name : e.where, bx + 16 * px, by + 39 * px, px, {0.5f, 0.63f, 0.75f, level});
                help_font_.draw(r, won(e) ? page_.won : page_.not_raced, bx + 16 * px, by + 89 * px, px, {0.63f, 0.63f, 0.63f, level});
            }
        }
        // The chapter's label, the note on the right.
        if (help_font_.ok()) {
            help_font_.draw(r, label_of(ch), g.x(page_.label_x), g.y(page_.label_y), px, {0.56f, 0.63f, 0.56f, level});
            const std::string note = chapter_won(chapter_) ? page_.note_won : page_.note_open;
            float y = g.y(page_.note_y);
            for (std::string_view l : gt3r::split(note, '|')) {
                const std::string line(gt3r::trim(l));
                help_font_.draw(r, line, g.x(page_.note_x) - help_font_.width(line, px), y, px, {0.78f, 0.78f, 0.78f, level});
                y += (help_font_.height() + 2) * px;
            }
        }
        // The strip: each event's icon in its box, a won one's mark over it, the one under the cursor framed in red.
        for (size_t i = 0; i < ch.events.size(); ++i) {
            const db::ModEvent& e = ch.events[i];
            const float s = page_.icon_size * px, x = g.x(page_.icons_x + int(i) * page_.icon_step), y = g.y(page_.icons_y);
            const bool under = int(i) == cursor_;
            const Color frame = under ? Color{200, 30, 20, u8(255 * level)} : Color{150, 150, 150, u8(200 * level)};
            ui.fill(x, y, s, 1 * px, frame), ui.fill(x, y + s - 1 * px, s, 1 * px, frame);
            ui.fill(x, y, 1 * px, s, frame), ui.fill(x + s - 1 * px, y, 1 * px, s, frame);
            const db::ModEventList::Kind* k = kind_of(e);
            if (SDL_Texture* icon = k ? picture(k->icon) : nullptr)
                mod_menu::draw_picture_item(r, icon, home_, x, y, s, s, px, {1, 1, 1, level}, under, clock_);
            else if (help_font_.ok())
                help_font_.draw(r, std::to_string(i + 1), x + 6 * px, y + 10 * px, px, {1, 1, 1, level});
            if (won(e))
                if (SDL_Texture* m = picture(page_.done_mark)) {
                    SDL_SetTextureColorModFloat(m, kGold.r, kGold.g, kGold.b), SDL_SetTextureAlphaModFloat(m, level);
                    const SDL_FRect d{x + s * 0.35f, y - s * 0.3f, s * 0.8f, s * 0.8f};
                    SDL_RenderTexture(r, m, nullptr, &d);
                }
        }
    }

private:
    struct ModEventListPageCtx {
        const db::ModEventList::ChapterPage& p;
        float x0, px;
        float x(int v) const { return x0 + float(v) * px; }
        float y(int v) const { return float(v) * px; }
    };
    db::ModEventList::ChapterPage page_;
    size_t chapter_ = 0;
    int cursor_ = 0;
};

class ModChaptersScreen : public ModChapterBase {
public:
    ModChaptersScreen(App& app, std::string list, std::string music) : ModChapterBase(app, std::move(list), std::move(music)) {
        if (data_.chapters_page) page_ = *data_.chapters_page;
        mark_ = picture(page_.mark);
        // The cursor on the last chapter open.
        for (size_t c = 0; c < data_.chapters.size(); ++c)
            if (chapter_open(c)) cursor_ = int(c);
        glide_ = float(cursor_) - 1.5f; // (the chapters come in from below)
        LOG_INFO("Chapters page of %s: %zu chapters", list_.c_str(), data_.chapters.size());
    }

    void update(App& app, double dt) override {
        step(app, dt);
        glide_ += (float(cursor_) - glide_) * std::min(1.0f, float(dt) * 9);
        const int n = int(data_.chapters.size());
        if (n == 0 || app.menu().pressed(PadButton::Triangle)) return app.pop();
        const int was = cursor_;
        if (app.menu().pressed(PadButton::Up) && cursor_ + 1 < n) cursor_++, beep("cursor");
        if (app.menu().pressed(PadButton::Down) && cursor_ > 0) cursor_--, beep("cursor");
        if (cursor_ != was && chapter_open(size_t(was)) != chapter_open(size_t(cursor_))) help_since_ = 0;
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
            if (!chapter_open(size_t(cursor_))) return;
            beep("ok");
            app.push(make_mod_chapter_screen(app, list_, music_, size_t(cursor_)));
        }
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level);
        SDL_Renderer* r = app_.renderer();
        mod_menu::draw_tab(ui, r, help_font_, page_.title, x0, px, level);
        // Each chapter at its place from the one under the cursor, as the list glides there.
        for (size_t c = 0; c < data_.chapters.size(); ++c) {
            const float y = float(page_.y) - (float(c) - glide_) * float(page_.step);
            if (y < -60 || y > 520) continue;
            const db::ModEventChapter& ch = data_.chapters[c];
            const bool under = int(c) == cursor_, open = chapter_open(c);
            const float dim = under ? 1.0f : 0.5f;
            const float lx = x0 + float(page_.x) * px, ly = y * px;
            if (mark_) {
                SDL_SetTextureColorModFloat(mark_, kGold.r * dim, kGold.g * dim, kGold.b * dim), SDL_SetTextureAlphaModFloat(mark_, level);
                float w = 0, h = 0;
                SDL_GetTextureSize(mark_, &w, &h);
                const SDL_FRect d{lx + float(page_.mark_x) * px, ly + float(page_.mark_y) * px, w * px, h * px};
                SDL_RenderTexture(r, mark_, nullptr, &d);
            }
            if (help_font_.ok() && !ch.rank.empty())
                help_font_.draw(r, ch.rank, lx + float(page_.rank_dx) * px, ly + float(page_.rank_dy) * px, px,
                                {kGold.r * dim, kGold.g * dim, kGold.b * dim, level});
            mod_menu::draw_item(r, items_font_, home_, label_of(ch), lx, ly, px, level, under && open, clock_, !under || !open);
        }
        if (cursor_ >= 0 && size_t(cursor_) < data_.chapters.size()) {
            const bool open = chapter_open(size_t(cursor_));
            mod_menu::draw_help(r, help_font_, home_, open ? page_.help_title : std::string(), open ? page_.help : page_.help_locked, x0, px, level, help_since_);
        }
    }

private:
    db::ModEventList::ChaptersPage page_;
    SDL_Texture* mark_ = nullptr;
    int cursor_ = 0;
    float glide_ = 0;
};

} // namespace

std::unique_ptr<Screen> make_mod_chapters_screen(App& app, const std::string& list, const std::string& music) {
    return std::make_unique<ModChaptersScreen>(app, list, music);
}
std::unique_ptr<Screen> make_mod_chapter_screen(App& app, const std::string& list, const std::string& music, size_t chapter) {
    return std::make_unique<ModChapterScreen>(app, list, music, chapter);
}

} // namespace gt4r
