/* SPDX-License-Identifier: GPL-3.0-or-later
 * Cover Flow cart library, after Pocket Boy's ROM shelf
 * (github.com/SlayTheEarth/q2-boy):
 *   Clickwheel / Previous / Next / swipe   browse
 *   Centre or tap the centre cover    play
 *   tap a side cover                  select it
 *   Play/Pause or tap the dots        menu (Get Games, sort, refresh, exit)
 *   Return                            leave the app
 */
#include "library.h"

#include <math.h>
#include <stdlib.h>
#include <unistd.h>
#include <algorithm>
#include <vector>

#include "app.h"
#include "coverflow.h"
#include "covers.h"
#include "getgames.h"
#include "logger.h"
#include "q2_input.h"
#include "slot.h"
#include "ui.h"
#include "q2_lang.h"
#include "wheel_scroll.h"

namespace {
enum { FRAME_MS = 33, HEADER = 44, TITLE_Y = 238, SUB_Y = 266, FOOT_TOP = 288,
       MENU_W = 260, MENU_ROW = 44 };
enum Sort { SORT_TITLE, SORT_RECENT };
const char *const sort_names[] = {"Title (A-Z)", "Recently played"};

struct Cart { std::string file, title; };

std::vector<Cart> carts;
std::vector<std::string> recent;
int selected;
float flow;
Sort sort_mode = SORT_TITLE;
bool loaded_config;
std::string toast;
unsigned toast_until, title_since;

std::string config_path() { return app::library_dir() + "/library.cfg"; }
std::string recent_path() { return app::library_dir() + "/recent.txt"; }

void load_config() {
    if (loaded_config) return;
    loaded_config = true;
    for (const auto &line : app::read_lines(config_path(), 16)) {
        if (line == "sort=recent") sort_mode = SORT_RECENT;
        if (line == "controls=hidden") q2_overlay_set_visible(0);
        if (line == "centre=o") q2_input_set_centre(Q2_O);
        if (line == "wheel=on") q2_input_set_game_wheel(1);
    }
    recent = app::read_lines(recent_path(), 50);
}
void save_config() {
    app::write_lines(config_path(), {sort_mode == SORT_RECENT ? "sort=recent" : "sort=title",
                                     q2_overlay_visible() ? "controls=shown" : "controls=hidden",
                                     q2_input_centre() == Q2_O ? "centre=o" : "centre=x",
                                     q2_input_game_wheel() ? "wheel=on" : "wheel=off"});
}

std::string lower(std::string s) {
    for (char &c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

void scan(const std::string &keep) {
    carts.clear();
    for (const auto &file : app::list_carts()) carts.push_back({file, ui::ascii(app::title_of(file))});
    auto by_title = [](const Cart &a, const Cart &b) {
        std::string la = lower(a.title), lb = lower(b.title);
        return la != lb ? la < lb : a.file < b.file;
    };
    std::sort(carts.begin(), carts.end(), by_title);
    if (sort_mode == SORT_RECENT) {
        auto rank = [](const Cart &c) {
            auto it = std::find(recent.begin(), recent.end(), c.file);
            return it == recent.end() ? recent.size() : (size_t)(it - recent.begin());
        };
        std::stable_sort(carts.begin(), carts.end(),
                         [&](const Cart &a, const Cart &b) { return rank(a) < rank(b); });
    }
    selected = 0;
    for (size_t i = 0; i < carts.size(); ++i)
        if (carts[i].file == keep) selected = (int)i;
    flow = (float)selected;
    covers::clear();
}

void notify(const std::string &message) {
    toast = message;
    toast_until = q2_millis() + 2600;
}

void select(int index) {
    if (carts.empty()) return;
    index = std::max(0, std::min((int)carts.size() - 1, index));
    if (index != selected) {
        title_since = q2_millis();
        Logger_Write("library: selected %d %s\n", index, carts[index].file.c_str());
    }
    selected = index;
}

/* --- the frame: Pocket Boy's (after Carbon-66's Q2-PSXEmu), in PICO-8's colours ---------- */
constexpr uint32_t BAR = 0x8f9096, BAR_INK = 0x1c1d22, BAR_LINE = 0x5c5d63, FOOT = 0x141518,
                   HINT_INK = 0xe6e6ea;
/* PICO-8's logo colours, as the N64 app's bar carries the N64's. */
const uint32_t stripes[5] = {0xff004d, 0xffa300, 0xffec27, 0x00e436, 0x29adff};
enum { STRIPE_X = 300, STRIPE_W = 11 };

void stripes_at(int y, int h) {
    for (int i = 0; i < 5; ++i) ui::fill(STRIPE_X + i * STRIPE_W, y, STRIPE_W, h, stripes[i]);
}

void body() {   /* dark, a touch lighter at the top */
    uint32_t *px = ui::canvas();
    for (int y = 0; y < ui::H; ++y) {
        uint32_t c = ui::blend(0x2d2e34, 0x17181b, (unsigned)(y * 256 / ui::H));
        for (int x = 0; x < ui::W; ++x) px[y * ui::W + x] = c;
    }
}

void bar(const std::string &count) {
    ui::fill(0, 0, ui::W, HEADER, BAR);
    ui::fill(0, HEADER, ui::W, 2, BAR_LINE);
    stripes_at(0, HEADER);
    ui::text(18, 9, "PICO-8", BAR_INK, ui::LARGE);
    if (!count.empty()) ui::text(258 - ui::text_width(count, ui::SMALL), 14, count, BAR_INK, ui::SMALL);
    for (int i = 0; i < 3; ++i) ui::fill(266 + i * 7, 21, 4, 4, BAR_INK);   /* "...": the menu */
}

enum Mark { CENTRE, PLAY, BACK };
/* A control's mark and what it does, from x; returns where the next one goes. */
int hint_at(int x, Mark mark, const char *what) {
    const int y = FOOT_TOP + (ui::H - FOOT_TOP) / 2;
    if (mark == CENTRE)
        for (int dy = -6; dy <= 6; ++dy) {
            int half = (int)sqrtf(36.0f - dy * dy);
            ui::fill(x + 6 - half, y + dy, 2 * half + 1, 1, HINT_INK);
        }
    else if (mark == PLAY)
        for (int dx = 0; dx <= 10; ++dx) ui::fill(x + 1 + dx, y - 6 + dx / 2, 1, 13 - dx / 2 * 2, HINT_INK);
    else {   /* Return: an arrow pointing back */
        for (int dx = 0; dx <= 6; ++dx) ui::fill(x + dx, y - dx, 1, 2 * dx + 1, HINT_INK);
        ui::fill(x + 7, y - 2, 6, 5, HINT_INK);
    }
    int tx = x + 18;
    if (q2l_on()) return ui::label(tx, y - 9, q2l_text(what), HINT_INK, ui::SMALL, 62) + 12;
    ui::text(tx, y - 9, what, HINT_INK, ui::SMALL);
    return tx + ui::text_width(what, ui::SMALL) + 16;
}

void foot() {
    ui::fill(0, FOOT_TOP, ui::W, ui::H - FOOT_TOP, FOOT);
    int x = 20;
    x = hint_at(x, CENTRE, "Play");
    x = hint_at(x, PLAY, "Menu");
    hint_at(x, BACK, "Exit");
    stripes_at(FOOT_TOP, ui::H - FOOT_TOP);
}

void draw_shelf(unsigned now) {
    uint32_t *canvas = ui::canvas();
    body();
    covers::begin_frame();
    std::string count;
    if (carts.empty()) {
        ui::message(96, q2l_text("No carts yet"), ui::WHITE, ui::LARGE);
        ui::message(140, q2l_text("Copy .p8 or .p8.png carts to"), ui::GRAY, ui::SMALL);
        ui::message(160, ".emuhub/ROMs/pico8", ui::GRAY, ui::SMALL);
        ui::message(180, q2l_text("or open the menu and choose Get Games."), ui::GRAY, ui::SMALL);
    } else {
        int mid = (int)floorf(flow + 0.5f);
        int left = std::max(0, mid - 4), right = std::min((int)carts.size() - 1, mid + 4);
        /* Paint farther cards first so the active cover overlaps its neighbours. */
        while (left <= right) {
            int i = flow - left > right - flow ? left++ : right--;
            float d = (float)i - flow;
            coverflow::draw(canvas, covers::get(carts[i].file, d), d);
        }
        const std::string &title = carts[std::max(0, std::min((int)carts.size() - 1, mid))].title;
        int overflow = ui::text_width(title, ui::LARGE) - (ui::W - 36);
        ui::caption(TITLE_Y, title, ui::WHITE, ui::LARGE, ui::marquee(overflow, now - title_since));
        count = std::to_string(mid + 1) + " / " + std::to_string(carts.size());
        if (sort_mode == SORT_RECENT) ui::message(SUB_Y, q2l_text("Recently played"), ui::GRAY, ui::SMALL);
    }
    bar(count);
    foot();
    if (toast_until && (int)(now - toast_until) < 0) {
        int w = std::min(ui::W - 24, ui::text_width(toast, ui::SMALL) + 28);
        ui::fill((ui::W - w) / 2, FOOT_TOP - 34, w, 28, 0x2a2b31);
        ui::caption(FOOT_TOP - 29, ui::fit(toast, ui::SMALL, w - 16), ui::WHITE, ui::SMALL);
    }
}

/* --- menu ------------------------------------------------------------ */
enum MenuItem { M_GET, M_SORT, M_CONTROLS, M_REFRESH, M_EXIT, M_COUNT };

std::string menu_label(int i) {
    switch (i) {
    case M_GET: return q2l_text("Get Games from itch.io");
    case M_SORT: return std::string(q2l_text("Sort: ")) + q2l_text(sort_names[sort_mode]);
    case M_CONTROLS: return q2l_text(q2_overlay_visible() ? "Touch controls: Shown" : "Touch controls: Hidden");
    case M_REFRESH: return q2l_text("Refresh carts and covers");
    default: return q2l_text("Exit to Q2 Pod");
    }
}
int menu_top() { return (ui::H - M_COUNT * MENU_ROW) / 2 + 10; }

void draw_menu(int focus) {
    ui::shade(0, 0, ui::W, ui::H, ui::BLACK, 190);
    int x = (ui::W - MENU_W) / 2, top = menu_top();
    ui::text(x, top - 34, q2l_text("Menu"), ui::WHITE, ui::MEDIUM);
    for (int i = 0; i < M_COUNT; ++i)
        ui::button(x, top + i * MENU_ROW, MENU_W, MENU_ROW - 6, menu_label(i), true, i == focus);
}

int menu_at(int x, int y) {
    int left = (ui::W - MENU_W) / 2, top = menu_top();
    if (x < left || x >= left + MENU_W || y < top) return -1;
    int row = (y - top) / MENU_ROW;
    return row < M_COUNT && (y - top) % MENU_ROW < MENU_ROW - 6 ? row : -1;
}

/* Returns true to leave the app. */
bool activate(int item, LibraryChoice &choice) {
    std::string keep = carts.empty() ? "" : carts[selected].file;
    switch (item) {
    case M_GET: {
        std::string added = getgames_run();
        scan(added.empty() ? keep : added);
        if (!added.empty()) {
            Logger_Write("library: added %s\n", added.c_str());
            notify(q2l_text("Added ") + ui::ascii(app::title_of(added)));
        }
        return false;
    }
    case M_SORT:
        sort_mode = sort_mode == SORT_TITLE ? SORT_RECENT : SORT_TITLE;
        save_config();
        scan(keep);
        return false;
    case M_CONTROLS:
        q2_overlay_set_visible(!q2_overlay_visible());
        save_config();
        return false;
    case M_REFRESH:
        scan(keep);
        if (q2l_on()) notify(q2l_text("Carts: ") + std::to_string(carts.size()));
        else notify(std::to_string(carts.size()) + (carts.size() == 1 ? " cart" : " carts"));
        return false;
    default:
        choice.exit = true;
        return true;
    }
}

/* Index of the cover under (x, y): the centre wins, then nearer covers. */
int cover_at(int x, int y) {
    int mid = (int)floorf(flow + 0.5f);
    for (int k = 0; k <= 8; ++k) {
        int i = mid + (k % 2 ? -(k + 1) / 2 : k / 2);
        if (i < 0 || i >= (int)carts.size()) continue;
        float d = (float)i - flow;
        if (coverflow::hit(covers::get(carts[i].file, d), d, x, y)) return i;
    }
    return -1;
}
/* --- the disk insert ---------------------------------------------------- */
void slot_text(uint32_t *target, int x, int y, const char *s, uint32_t ink, int size) {
    ui::set_target(target);
    ui::text(x, y, s, ink & 0xffffff, size >= 24 ? ui::LARGE : size >= 20 ? ui::MEDIUM : ui::SMALL);
    ui::set_target(nullptr);
}
int slot_text_width(const char *s, int size) {
    return ui::text_width(s, size >= 24 ? ui::LARGE : size >= 20 ? ui::MEDIUM : ui::SMALL);
}
bool slot_pump() {
    q2_input in = q2_read_input();
    return in.pressed || in.touch_began || in.wheel || in.quit;
}

/* The chosen cart's floppy goes into the computer, from where Cover Flow shows it. */
void insert(const Cart &cart) {
    if (!slot_ready()) return;
    Cover art;
    bool has_art = covers::label_art(cart.file, art);
    int rect[4];
    coverflow::centre_rect(covers::get(cart.file, 0), rect);
    bool centred = fabsf(flow - (float)selected) < 0.3f;
    slot_play(has_art ? art.px.data() : nullptr, art.w, art.h, has_art, cart.title.c_str(),
              centred ? rect : nullptr);
}
} // namespace

void library_save_controls() {
    if (q2_overlay_take_changed()) save_config();
}

void library_played(const std::string &cart) {
    load_config();
    recent.erase(std::remove(recent.begin(), recent.end(), cart), recent.end());
    recent.insert(recent.begin(), cart);
    if (recent.size() > 50) recent.resize(50);
    app::write_lines(recent_path(), recent);
}

LibraryChoice library_run(const std::string &keep, const std::string &message) {
    load_config();
    library_save_controls();
    {
        static const SlotHost host = {slot_text, slot_text_width, slot_pump};
        slot_open(app::library_dir().c_str(), &host);
        slot_open(app::asset_dir().c_str(), &host);
    }
    covers::set_dirs(app::cart_dir(), app::art_dir());
    scan(keep);
    Logger_Write("library: %zu carts, selected %d\n", carts.size(), selected);
    if (!message.empty()) notify(message);
    LibraryChoice choice;
    bool menu = false, dragging = false, dirty = true;
    WheelScroll wheel;
    int focus = 0, drag_x = 0;
    unsigned last_scan = q2_millis();
    float drag_flow = 0;
    title_since = q2_millis();
    q2_set_game_mode(0);
    while (true) {
        unsigned now = q2_millis();
        q2_input in = q2_read_input();
        if (in.quit) { choice.exit = true; break; }
        int steps = in.touch || dragging ? 0 : wheel.steps(in.wheel, now);
        bool was_menu = menu;
        if (menu) {
            if (in.pressed & (Q2_PAUSE | Q2_X)) menu = false;
            if (in.pressed & Q2_LEFT) --steps;
            if (in.pressed & Q2_RIGHT) ++steps;
            focus = (focus + steps % M_COUNT + M_COUNT) % M_COUNT;
            if (steps) dirty = true;
            int tapped = in.touch_ended ? menu_at(in.touch_x, in.touch_y) : -2;
            if (tapped == -1) menu = false;
            if (tapped >= 0) focus = tapped;
            if ((in.pressed & Q2_O) || tapped >= 0) {
                menu = false;
                wheel = {};
                if (activate(focus, choice)) break;
                q2_set_game_mode(0);
                dirty = true;
                continue;
            }
        } else {
            if (steps) select(selected + steps);
            if (in.pressed & Q2_LEFT) select(selected - 1);
            if (in.pressed & Q2_RIGHT) select(selected + 1);
            if (in.pressed & Q2_X) { menu = true; focus = 0; }
            if (in.pressed & Q2_PAUSE) { choice.exit = true; break; }
            if ((in.pressed & Q2_O) && !carts.empty()) {
                choice.cart = carts[selected].file;
                insert(carts[selected]);
                break;
            }
            if (in.touch_began) { drag_x = in.touch_start_x; drag_flow = flow; dragging = false; }
            if (in.touch && !carts.empty()) {
                int dx = in.touch_x - drag_x;
                if (!dragging && abs(dx) > 10 && in.touch_start_y > HEADER) dragging = true;
                if (dragging) {
                    flow = drag_flow - (float)dx / coverflow::DRAG_PIXELS;
                    flow = std::max(-0.4f, std::min((float)carts.size() - 0.6f, flow));
                    select((int)floorf(flow + 0.5f));
                }
            }
            if (in.touch_ended) {
                if (dragging) dragging = false;
                else if (in.touch_y < HEADER && in.touch_x > 250) { menu = true; focus = 0; }   /* the dots and stripes */
                else {
                    int i = cover_at(in.touch_x, in.touch_y);
                    if (i >= 0 && i == selected && fabsf(flow - (float)selected) < 0.3f) {
                        choice.cart = carts[selected].file;
                        insert(carts[selected]);
                        break;
                    }
                    if (i >= 0) select(i);
                }
            }
            if (!in.touch) dragging = false;
        }
        if (was_menu != menu) wheel = {};
        /* New carts copied over USB or by Get Games appear by themselves. */
        if (now - last_scan > 5000 && !menu && !dragging) {
            last_scan = now;
            std::vector<std::string> files = app::list_carts();
            if (files.size() != carts.size()) scan(carts.empty() ? "" : carts[selected].file);
        }
        bool moving = false;
        if (!dragging) {
            float d = (float)selected - flow;
            moving = fabsf(d) >= 0.01f;
            flow = moving ? flow + d * 0.38f : (float)selected;
        }
        bool input = in.pressed || in.touch || in.touch_began || in.touch_ended;
        bool scrolling_title = !carts.empty() &&
            ui::text_width(carts[selected].title, ui::LARGE) > ui::W - 36;
        bool toasting = toast_until && (int)(now - toast_until) < 200;
        /* Redraw only when something changes: an idle library sleeps. */
        if (dirty || input || moving || dragging || scrolling_title || toasting) {
            draw_shelf(now);
            if (menu) draw_menu(focus);
            q2_present_canvas();
            static bool first_shelf = true;
            if (first_shelf) {
                first_shelf = false;
                q2_debug_stage(7, 0xfff1e8, "first Cover Flow frame");
            }
            dirty = false;
        }
        if (covers::pump(covers::pending() ? 24 : 0)) dirty = true;
        if (!toasting && toast_until) toast_until = 0, dirty = true;
        unsigned spent = q2_millis() - now;
        unsigned frame = dirty || moving || dragging || scrolling_title || toasting ? FRAME_MS : 50;
        if (spent < frame) usleep((frame - spent) * 1000u);
    }
    if (choice.exit) Logger_Write("library: exit\n");
    else Logger_Write("library: launch %s\n", choice.cart.c_str());
    return choice;
}
