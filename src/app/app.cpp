// SPDX-License-Identifier: AGPL-3.0-only
#include "app.h"

#include "ui.h"

#include "platform/linux_input.h"
#include "viewmodel/app_viewmodel.h"

#include "lvgl.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#if USE_DESKTOP
#include <SDL.h>
#include <png.h>
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "/etc/artex-pocket.conf"
#endif
#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE ""
#endif

namespace app {
namespace {

volatile std::sig_atomic_t g_stop_requested = 0;

void handle_stop_signal(int) {
    g_stop_requested = 1;
}

constexpr int kWidth = 320;
constexpr int kHeight = 170;

#if USE_DESKTOP
std::vector<uint32_t> g_fb(kWidth * kHeight, 0);
bool g_fb_dirty = false;
bool g_use_png_shot = false;

void flush_to_fb(lv_display_t* display, const lv_area_t* area, uint8_t* px_map) {
    const int w = lv_area_get_width(area);
    for (int y = area->y1; y <= area->y2; ++y) {
        if (y < 0 || y >= kHeight) {
            continue;
        }
        for (int x = area->x1; x <= area->x2; ++x) {
            if (x < 0 || x >= kWidth) {
                continue;
            }
            const int idx = ((y - area->y1) * w + (x - area->x1)) * 4;
            uint32_t px = 0;
            std::memcpy(&px, px_map + idx, 4);
            g_fb[static_cast<size_t>(y * kWidth + x)] = px;
        }
    }
    g_fb_dirty = true;
    lv_display_flush_ready(display);
}

bool write_png(const std::string& path, const std::vector<uint32_t>& fb) {
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = kWidth;
    image.height = kHeight;
    image.format = PNG_FORMAT_RGBA;
    std::vector<uint8_t> rgba(static_cast<size_t>(kWidth * kHeight * 4));
    for (int i = 0; i < kWidth * kHeight; ++i) {
        const uint32_t px = fb[static_cast<size_t>(i)];
        rgba[static_cast<size_t>(i * 4 + 0)] = static_cast<uint8_t>((px >> 16) & 0xff);
        rgba[static_cast<size_t>(i * 4 + 1)] = static_cast<uint8_t>((px >> 8) & 0xff);
        rgba[static_cast<size_t>(i * 4 + 2)] = static_cast<uint8_t>(px & 0xff);
        rgba[static_cast<size_t>(i * 4 + 3)] = 0xff;
    }
    if (!png_image_write_to_file(&image, path.c_str(), 0, rgba.data(), 0, nullptr)) {
        std::fprintf(stderr, "png write failed: %s (%s)\n", path.c_str(), image.message);
        return false;
    }
    return true;
}
#endif

#if !USE_DESKTOP
std::string resolve_framebuffer_device() {
    const std::string configured = APP_FRAMEBUFFER_DEVICE;
    if (!configured.empty()) {
        return configured;
    }
    std::ifstream in("/proc/fb");
    std::string line;
    std::string single;
    int single_index = 0;
    int count = 0;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        ++count;
        int index = 0;
        char name[128] = {0};
        if (std::sscanf(line.c_str(), "%d %127s", &index, name) != 2) {
            continue;
        }
        single = name;
        single_index = index;
        std::string lower(name);
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
        if (lower.find("hdmi") != std::string::npos) {
            continue;
        }
        if (lower.find("st7789") != std::string::npos || lower.find("panel") != std::string::npos ||
            lower.find("mipi") != std::string::npos) {
            return "/dev/fb" + std::to_string(index);
        }
    }
    if (count == 1) {
        return "/dev/fb" + std::to_string(single_index);
    }
    return "/dev/fb0";
}
#endif

uint32_t tick_ms() {
    using namespace std::chrono;
    return static_cast<uint32_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

#if USE_DESKTOP
uint32_t sdl_key_to_lv(SDL_Keycode sym, uint16_t mod) {
    const bool shift = (mod & KMOD_SHIFT) != 0;
    switch (sym) {
        case SDLK_ESCAPE: return LV_KEY_ESC;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: return LV_KEY_ENTER;
        case SDLK_BACKSPACE: return LV_KEY_BACKSPACE;
        case SDLK_DELETE: return LV_KEY_DEL;
        case SDLK_UP: return LV_KEY_UP;
        case SDLK_DOWN: return LV_KEY_DOWN;
        case SDLK_LEFT: return LV_KEY_LEFT;
        case SDLK_RIGHT: return LV_KEY_RIGHT;
        case SDLK_PAGEUP: return LV_KEY_PREV;
        case SDLK_PAGEDOWN: return LV_KEY_NEXT;
        case SDLK_TAB: return LV_KEY_NEXT;
        default: break;
    }
    if (sym >= 32 && sym <= 126) {
        char c = static_cast<char>(sym);
        if (c >= 'a' && c <= 'z' && shift) {
            c = static_cast<char>(c - 'a' + 'A');
        } else if (shift) {
            switch (c) {
                case '1': c = '!'; break;
                case '2': c = '@'; break;
                case '3': c = '#'; break;
                case '4': c = '$'; break;
                case '5': c = '%'; break;
                case '6': c = '^'; break;
                case '7': c = '&'; break;
                case '8': c = '*'; break;
                case '9': c = '('; break;
                case '0': c = ')'; break;
                case '-': c = '_'; break;
                case '=': c = '+'; break;
                case ';': c = ':'; break;
                case '\'': c = '"'; break;
                case ',': c = '<'; break;
                case '.': c = '>'; break;
                case '/': c = '?'; break;
                case '\\': c = '|'; break;
                default: break;
            }
        }
        return static_cast<uint32_t>(static_cast<unsigned char>(c));
    }
    return 0;
}
#endif

int run_screenshot(const std::string& view) {
#if USE_DESKTOP
    g_use_png_shot = true;
    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_delay_set_cb([](uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); });

    lv_display_t* display = lv_display_create(kWidth, kHeight);
    if (!display) {
        return 1;
    }
    static std::vector<uint8_t> draw_buf(static_cast<size_t>(kWidth * kHeight * 4));
    lv_display_set_color_format(display, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(display, draw_buf.data(), nullptr, draw_buf.size(), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush_to_fb);

    viewmodel::AppViewModel vm("/tmp/artex-pocket-screenshot.conf");
    // The shot language comes from the environment: without this the stored
    // settings (default "en") win and every shot renders in English.
    if (const char* lang = std::getenv("ARTEX_POCKET_LANG")) {
        if (lang[0] != '\0') {
            vm.set_language(lang);
        }
    }
    view::Ui ui(vm);
    ui.mount();
    ui.goto_view(view);
    lv_refr_now(display);

    std::string dir = "screenshot";
    if (const char* env = std::getenv("ARTEX_POCKET_SCREENSHOT_DIR")) {
        if (env[0] != '\0') {
            dir = env;
        }
    }
    std::string path = dir + "/" + view + ".png";
    if (!write_png(path, g_fb)) {
        return 1;
    }
    std::printf("wrote %s\n", path.c_str());
    return 0;
#else
    (void)view;
    return 1;
#endif
}

#if USE_DESKTOP
int run_desktop() {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("ARTEX Pocket", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          kWidth, kHeight, SDL_WINDOW_SHOWN);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED) : nullptr;
    SDL_Texture* texture = renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                                        SDL_TEXTUREACCESS_STREAMING, kWidth, kHeight)
                                    : nullptr;
    if (!window || !renderer || !texture) {
        std::fprintf(stderr, "SDL window setup failed: %s\n", SDL_GetError());
        return 1;
    }

    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_delay_set_cb([](uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); });

    lv_display_t* display = lv_display_create(kWidth, kHeight);
    static std::vector<uint8_t> draw_buf(static_cast<size_t>(kWidth * kHeight * 4));
    lv_display_set_color_format(display, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(display, draw_buf.data(), nullptr, draw_buf.size(), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush_to_fb);

    viewmodel::AppViewModel vm;
    vm.start();
    view::Ui ui(vm);
    ui.mount();

    std::signal(SIGINT, handle_stop_signal);
    std::signal(SIGTERM, handle_stop_signal);
    g_stop_requested = 0;
    bool running = true;
    bool esc_down = false;
    uint32_t esc_started = 0;
    while (running && !g_stop_requested) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            } else if (event.type == SDL_KEYDOWN) {
                if ((event.key.keysym.mod & KMOD_CTRL) && event.key.keysym.sym == SDLK_q) {
                    running = false;
                    continue;
                }
                if (event.key.keysym.sym == SDLK_ESCAPE) {
                    if (!esc_down) {
                        esc_down = true;
                        esc_started = SDL_GetTicks();
                    }
                    continue;
                }
                const uint32_t key = sdl_key_to_lv(event.key.keysym.sym, event.key.keysym.mod);
                if (key != 0) {
                    ui.handle_key(key, false);
                }
            } else if (event.type == SDL_KEYUP) {
                if (event.key.keysym.sym == SDLK_ESCAPE && esc_down) {
                    esc_down = false;
                    const uint32_t held = SDL_GetTicks() - esc_started;
                    if (held >= 800) {
                        running = false;
                    } else {
                        ui.handle_key(LV_KEY_ESC, false);
                    }
                }
            }
        }
        lv_timer_handler();
        ui.on_tick();
        if (g_fb_dirty) {
            g_fb_dirty = false;
            SDL_UpdateTexture(texture, nullptr, g_fb.data(), kWidth * 4);
        }
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
#endif

#if !USE_DESKTOP
struct DeviceKeyState {
    view::Ui* ui = nullptr;
    bool* running = nullptr;
};

bool device_key_listener(uint32_t key, const char*, bool long_pressed, void* user_data) {
    auto* state = static_cast<DeviceKeyState*>(user_data);
    if (!state || !state->ui || !state->running) {
        return false;
    }
    if (long_pressed && key == LV_KEY_ESC) {
        *state->running = false;
        return true;
    }
    return state->ui->handle_key(key, long_pressed);
}

int run_device() {
    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_delay_set_cb([](uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); });

    lv_display_t* display = lv_linux_fbdev_create();
    if (!display) {
        std::fprintf(stderr, "failed to create framebuffer display\n");
        return 1;
    }
    const std::string fb_device = resolve_framebuffer_device();
    if (lv_linux_fbdev_set_file(display, fb_device.c_str()) != LV_RESULT_OK) {
        std::fprintf(stderr, "failed to open framebuffer %s\n", fb_device.c_str());
        lv_display_delete(display);
        return 1;
    }
    platform::init_key_input(display);

    viewmodel::AppViewModel vm;
    vm.start();
    view::Ui ui(vm);
    ui.mount();

    std::signal(SIGINT, handle_stop_signal);
    std::signal(SIGTERM, handle_stop_signal);
    g_stop_requested = 0;
    bool running = true;
    DeviceKeyState state{&ui, &running};
    platform::set_global_key_listener(device_key_listener, &state);

    while (running && !g_stop_requested) {
        const uint32_t wait = lv_timer_handler();
        ui.on_tick();
        const uint32_t sleep_ms = std::clamp<uint32_t>(wait == LV_NO_TIMER_READY ? 5 : wait, 1, 5);
        std::this_thread::sleep_for(std::chrono::milliseconds(sleep_ms));
    }
    platform::clear_global_key_listener(device_key_listener, &state);
    return 0;
}
#endif

} // namespace

int Application::run() {
    if (const char* shot = std::getenv("ARTEX_POCKET_SCREENSHOT")) {
        if (shot[0] != '\0') {
            return run_screenshot(shot);
        }
    }
#if USE_DESKTOP
    return run_desktop();
#else
    return run_device();
#endif
}

} // namespace app
