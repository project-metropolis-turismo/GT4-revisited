#include "gt4r/app/car_preview.h"

#include "base/log.h"
#include "gt4r/app/app.h"
#include "gt4r/app/car_rest.h"
#include "gt4r/app/menu_face3d.h"
#include "gt4r/menu/stage_motion.h"
#include "gt4r/formats/db/specdb.h"
#include "gt4r/formats/model/car_model.h"
#include "gt4r/race/light_model.h"
#include "gt4r/race/mod_car_body.h"
#include "render/gpu_context.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace gt4r {

namespace render = gt3r::render;

namespace {
constexpr float kDeg = 3.14159265f / 180.0f;
constexpr size_t kKept = 4; // cars kept built besides the one drawn
} // namespace

CarPreview::CarPreview(App& app) : app_(app) {
    if (app.gpu()) view_ = std::make_unique<render::View3D>(*app.gpu());
}

CarPreview::~CarPreview() {
    if (target_) SDL_DestroyTexture(target_);
    cars_.clear();
    view_.reset();
}

CarPreview::Car* CarPreview::car(const std::string& label, int paint) {
    const std::string key = label + "#" + std::to_string(paint);
    std::unique_ptr<Car>& c = cars_[key];
    if (!c) {
        c = std::make_unique<Car>();
        start(*c, label, paint);
    }
    c->used = ++asked_;
    if (c->failed) return nullptr;
    if (c->loading.valid()) {
        if (c->loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return nullptr;
        try {
            c->building = c->loading.get();
        } catch (const std::exception& e) {
            LOG_WARN("Garage car %s: %s", label.c_str(), e.what());
            c->failed = true;
            return nullptr;
        }
    }
    if (c->building) {
        // Sent to the GPU here, on the thread that draws, a few models a picture (about 3 ms of each).
        const Uint64 t0 = SDL_GetTicksNS();
        bool more = true;
        while (more && SDL_GetTicksNS() - t0 < 3000000) more = c->building->upload_one();
        if (more) return nullptr;
        c->visual = std::move(c->building);
    }
    // The cars asked for longest ago let go, past the few last.
    while (cars_.size() > kKept + 1) {
        auto oldest = std::min_element(cars_.begin(), cars_.end(), [](const auto& a, const auto& b) { return a.second->used < b.second->used; });
        if (oldest->second->loading.valid()) break; // (a worker still building it: kept until it is done)
        cars_.erase(oldest);
    }
    return c->visual ? c.get() : nullptr;
}

void CarPreview::start(Car& c, const std::string& label, int paint) {
    db::SpecDb* db = app_.db();
    if (!db || !app_.gpu() || !app_.vfs()) {
        c.failed = true;
        return;
    }
    if (models_.empty())
        for (const db::CarEntry& e : db->cars()) models_[e.label] = e.model;
    try {
        // The files and the database read here (their readers are this thread's); the model built on a worker.
        const auto model = models_.find(label);
        if (model == models_.end()) throw FormatError("no such car in the database");
        const std::string path = "car/menu/" + model->second;
        std::optional<Bytes> file = app_.vfs()->read(path);
        if (!file || !(car::CarFile::is_car(*file) || race::CarVisual::is_gt3_car(*file))) throw FormatError("no showroom model " + path);
        std::optional<Bytes> pat = app_.vfs()->read(path + ".pat");
        c.spec = race::read_car_spec(*db, label);
        const std::vector<u32> paints = race::car_paints(*db, label);
        race::CarVisual::Options o;
        o.reflection_by_draw = true;
        const u32 pick = u32(std::max(paint, 0));
        o.paint = paints.empty() ? pick : paints[pick % paints.size()];
        if (car::CarFile::is_car(*file))
            if (std::optional<race::ModCarBody> b = race::mod_car_body(*db, label, true, 0, int(pick))) // (a mod car's body)
                o.mod_body = std::make_shared<const race::ModCarBody>(std::move(*b));
        const std::string wheel = race::mod_car_wheel(*db, label);
        std::optional<Bytes> wheel_file = wheel.empty() || !car::CarFile::is_car(*file) ? std::nullopt : app_.vfs()->read("wheel/menu/" + wheel);
        render::GpuContext* gpu = app_.gpu();
        c.loading = std::async(std::launch::async, [gpu, f = std::move(*file), p = pat ? std::move(*pat) : Bytes{}, wh = wheel_file ? std::move(*wheel_file) : Bytes{},
                                                    spec = c.spec, o, label]() mutable {
            o.wheel = wh;
            return race::CarVisual::make_unuploaded(*gpu, f, p, spec, o, label);
        });
    } catch (const std::exception& e) {
        LOG_WARN("Garage car %s: %s", label.c_str(), e.what());
        c.failed = true;
    }
}

bool CarPreview::draw(SDL_Renderer* r, const std::string& label, int paint, const SDL_FRect& rect, const Pose& pose) {
    if (!view_ || rect.w <= 1 || rect.h <= 1) return false;
    Car* c = car(label, paint);
    if (!c) return false;
    // The car on the ground at the origin, its front (-z) turned `yaw` from the camera; the camera on +z looking at the
    // body's middle.
    const float ride = (c->spec.ride_height[0] + c->spec.ride_height[1]) / 2;
    const render::Mat4 placed = render::rotate_y((180 - pose.yaw) * kDeg);
    const race::CarState state = car_rest::rest_state(placed * render::translate({0, ride, 0}), c->spec);
    const render::Vec3 eye{0, pose.eye, pose.distance}, target{0, 0.55f, 0};
    const render::Mat4 view = render::look_at(eye, target, {0, 1, 0});
    const render::Mat4 proj = render::perspective(pose.fov * kDeg, rect.w / rect.h, 0.1f, 60.0f);

    render::DrawOptions o;
    for (float& k : o.clear) k = 0;
    o.composite_alpha = std::clamp(pose.opacity, 0.0f, 1.0f);
    o.sort_blended = true;
    o.gt3_lighting = true;
    if (!app_.db()->prologue()) race::use_gt4_light_model(o);
    if (pose.light_time >= 0 && !light_motion_read_) {
        light_motion_read_ = true;
        if (app_.vfs())
            if (const std::optional<Bytes> f = app_.vfs()->read("menu/select/light.mot")) try {
                    light_motion_ = std::make_unique<menu::StageMotion>(menu::StageMotion::parse(*f));
                } catch (const std::exception& e) {
                    LOG_WARN("Car preview: menu/select/light.mot: %s", e.what());
                }
    }
    if (pose.light_time >= 0 && light_motion_ && !light_motion_->lights.empty()) {
        // The Arcade car select's stage lights at that time (as app/menu_cars.cpp lights its stage): each one's place as the
        // direction toward it, with its ambient, diffuse and specular; the world's ambient 0. The motion loops from its
        // loop start once at its end.
        float t = pose.light_time;
        const float len = light_motion_->length(), from = light_motion_->loop_start();
        if (len > 0 && t > len) t = len > from ? from + std::fmod(t - from, len - from) : std::fmod(t, len);
        menu::FaceView lit;
        for (int i = 0; i < 3; ++i) {
            const auto it = light_motion_->lights.find(i);
            menu::FaceLight& L = lit.lights[i];
            L.on = it != light_motion_->lights.end();
            if (!L.on) continue;
            const menu::StageMotion::Light& ml = it->second;
            for (int k = 0; k < 3; ++k) {
                L.pos[k] = light_motion_->at(ml.position[size_t(k)], t);
                L.amb[k] = light_motion_->at(ml.ambient[size_t(k)], t);
                L.dif[k] = light_motion_->at(ml.diffuse[size_t(k)], t);
                L.spe[k] = light_motion_->at(ml.specular[size_t(k)], t);
            }
            L.pos[3] = 0;
        }
        for (float& a : lit.world_ambient) a = 0;
        menu_face3d::light(lit, o);
    } else {
        // A key light from above the camera's right, a softer fill from its left.
        o.light_dir = render::normalize({0.5f, 0.9f, 0.6f});
        for (int i = 0; i < 3; ++i) o.light_ambient[i] = 0.32f, o.light_diffuse[i] = 0.62f, o.light_specular[i] = 0.55f;
        o.fill_count = 1;
        const render::Vec3 fill = render::normalize({-0.7f, 0.3f, 0.4f});
        o.fill_dir[0][0] = fill.x, o.fill_dir[0][1] = fill.y, o.fill_dir[0][2] = fill.z;
        for (int i = 0; i < 3; ++i) o.fill_diffuse[0][i] = 0.25f, o.fill_specular[0][i] = 0.1f;
    }
    if (!c->shadow_set) {
        race::CarVisual::Shadow sh;
        sh.on = true, sh.alpha = 0.6f, sh.light_factor = 0, sh.lift = 0; // (its own shadow under it, none thrown)
        c->visual->set_shadow(sh);
        c->shadow_set = true;
    }
    items_.clear();
    c->visual->add_shadow_items(items_, state);
    c->visual->add_items(items_, state, eye);
    // Drawn into a picture of its own at the screen's pixels (the page's units are the logical presentation's, stretched
    // to the window), then that picture onto the page over `rect`, as the menus' cars are.
    float sx = 1, sy = 1;
    {
        int lw = 0, lh = 0;
        SDL_RendererLogicalPresentation mode;
        SDL_FRect lr;
        if (SDL_GetRenderLogicalPresentation(r, &lw, &lh, &mode) && lw > 0 && lh > 0 && SDL_GetRenderLogicalPresentationRect(r, &lr))
            sx = std::max(lr.w / float(lw), 0.25f), sy = std::max(lr.h / float(lh), 0.25f);
    }
    const int tw = std::max(1, int(rect.w * sx + 0.5f)), th = std::max(1, int(rect.h * sy + 0.5f));
    if (target_ && (target_->w != tw || target_->h != th)) SDL_DestroyTexture(target_), target_ = nullptr;
    if (!target_) target_ = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, tw, th);
    if (!target_) return false;
    SDL_Texture* before = SDL_GetRenderTarget(r);
    if (!SDL_SetRenderTarget(r, target_)) return false;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_RenderClear(r);
    o.composite_alpha = 1;
    view_->draw(r, SDL_FRect{0, 0, float(tw), float(th)}, view, proj, eye, items_, o);
    SDL_SetRenderTarget(r, before);
    SDL_SetTextureBlendMode(target_, SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaModFloat(target_, std::clamp(pose.opacity, 0.0f, 1.0f));
    SDL_RenderTexture(r, target_, nullptr, &rect);
    return true;
}

} // namespace gt4r
