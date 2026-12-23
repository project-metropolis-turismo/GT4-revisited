#pragma once
// Ours: a mod's entry on the title menu (the project arcade's TopRoot): a mod events list with `title_menu = yes`
// (formats/db/mod_quick_events.h) adds a line of its title under Gran Turismo Mode, which opens the list's front page
// (app/screen_mod_front.cpp). The line is a copy of Gran Turismo Mode's (its label's font, its place in the list, how it
// dims and lights with the focus: its actors copied too), its text the list's title; Accept on it is taken before the page's script hears it.
// Used by the menus (app/screen_menu_viewer.cpp) before the keys reach the page and before it is drawn.

#include "gt4r/menu/runtime.h"

#include <string>
#include <utility>

namespace gt4r {

class TitleEntry {
public:
    // The entry's text ("": none) and which list it opens (a mod events list's file).
    void set(std::string label, std::string list) { label_ = std::move(label), list_ = std::move(list); }
    bool on() const { return !label_.empty(); }
    const std::string& list() const { return list_; }

    // Each picture: the entry in the title's list, once per page shown.
    void tidy(menu::Runtime& rt) {
        menu::LiveWidget* box = select_box(rt);
        if (!box || box->child(kName)) return;
        const std::shared_ptr<menu::LiveWidget> model = box->child("GTmode");
        if (!model) return;
        // (the row after Gran Turismo Mode: the next one's, or none)
        std::shared_ptr<menu::LiveWidget> next;
        for (size_t i = 0; i + 1 < box->children.size(); ++i)
            if (box->children[i] == model) next = box->children[i + 1];
        std::shared_ptr<menu::LiveWidget> line = model->copy();
        line->rename(kName);
        if (const std::shared_ptr<menu::LiveWidget> label = line->child("label")) label->set_property("text", script::Value::string(label_));
        box->append(line, next.get());
        menu::copy_actors(*model, *line); // (the rows' fades: the page's script moves them on the focus)
        // The rows the keys pass over keep their own rows (the entry's is not one of them).
        int row = 0;
        for (size_t i = 0; i < box->children.size(); ++i)
            if (box->children[i] == line) row = int(i);
        if (int(box->disabled_rows.size()) > row) box->disabled_rows.insert(box->disabled_rows.begin() + row, false);
        box->arrange();
    }

    // After the keys and the pointer reach the page, before its update: Accept on the entry, taken back (true: open the front page).
    bool take_accept(menu::Runtime& rt) {
        if (!on() || !select_box(rt)) return false;
        const menu::LiveWidget* f = rt.focused();
        bool ours = false;
        for (const menu::LiveWidget* w = f; w && !ours; w = w->parent_widget()) ours = w->name == kName;
        return ours && rt.take_key(menu::Key::Accept);
    }

private:
    static constexpr const char* kName = "ModTitleEntry";
    menu::LiveWidget* select_box(menu::Runtime& rt) const {
        if (!on() || rt.finished() || !rt.project() || rt.project()->name() != "arcade") return nullptr;
        menu::LiveWidget* page = rt.current_page();
        if (!page || page->name != "TopRoot") return nullptr;
        const std::shared_ptr<menu::LiveWidget> scroll = page->child("StartScroll");
        const std::shared_ptr<menu::LiveWidget> box = scroll ? scroll->child("SelectBox") : nullptr;
        return box.get();
    }

    std::string label_, list_;
};

} // namespace gt4r
