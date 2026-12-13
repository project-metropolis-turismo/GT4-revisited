#pragma once

// Ours: a car's showroom model (car/menu/<model>) in one of its paints, drawn standing in a rectangle of the screen with
// a camera the caller places: built on a worker the first time it is asked for (draw shows nothing until it is ready),
// sent to the GPU a few models a picture, the last few kept. Lit by a key light from the camera's side and a fill, or by
// the Arcade car select's stage lights turning round it (Pose::light_time), its own shadow under it. For pages of our own (the mod garage, app/screen_mod_garage.cpp); the menus' car faces are
// app/menu_cars.h.

#include "gt4r/race/car_spec.h"
#include "gt4r/race/car_visual.h"
#include "render/view3d.h"

#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_render.h>

#include <future>
#include <map>
#include <memory>
#include <string>

namespace gt4r {

class App;
namespace menu {
struct StageMotion;
}

class CarPreview {
public:
    explicit CarPreview(App& app);
    ~CarPreview();

    struct Pose {
        float yaw = 0;          // degrees: 0 the car's front toward the camera, more its right side turned toward it
        float distance = 5.5f;  // the camera's from the car's centre (metres)
        float eye = 1.2f;       // the camera's height over the ground (metres)
        float fov = 30;         // degrees, top to bottom
        float opacity = 1;
        // Seconds into the Arcade car select's light motion (menu/select/light.mot, looping as there): its lights turn round
        // the car. Below 0, or on a disc without that file: a still key light and a fill.
        float light_time = -1;
    };
    // Draws the car `label` in paint `paint` (the menus' count) over `rect` (screen pixels); false while it is not ready
    // or cannot be drawn (no such car, no showroom model).
    bool draw(SDL_Renderer* r, const std::string& label, int paint, const SDL_FRect& rect, const Pose& pose);
    // Starts building the car without drawing it (the next one the cursor may reach).
    void prepare(const std::string& label, int paint) { (void)car(label, paint); }

private:
    struct Car {
        std::unique_ptr<race::CarVisual> visual;
        race::CarSpec spec;
        bool failed = false;
        std::future<std::unique_ptr<race::CarVisual>> loading;
        std::unique_ptr<race::CarVisual> building; // built, being sent to the GPU
        u64 used = 0;
        bool shadow_set = false;
    };
    Car* car(const std::string& label, int paint);
    void start(Car& c, const std::string& label, int paint);

    App& app_;
    std::unique_ptr<menu::StageMotion> light_motion_; // (read at the first draw that asks for it)
    bool light_motion_read_ = false;
    std::unique_ptr<gt3r::render::View3D> view_;
    SDL_Texture* target_ = nullptr; // the car's picture at the screen's pixels
    std::map<std::string, std::unique_ptr<Car>> cars_; // by label#paint
    std::map<std::string, std::string> models_;          // car label -> its model's file name
    std::vector<gt3r::render::DrawItem> items_;
    u64 asked_ = 0; // a count of the asks: the cars asked for last are kept
};

} // namespace gt4r
