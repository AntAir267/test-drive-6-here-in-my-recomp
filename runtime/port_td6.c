/* Test Drive 6 on the AntiStatic runtime: the port's own set-up and frames, through the
   runtime core's port hooks (weak defaults in third_party/antistatic/runtime/win32). */
#include <stdlib.h>
#include <unistd.h>
#include <strings.h>
#include "runtime.h"
#include "image.h"
#include "options.h"
#include "widescreen.h"

void bink_init(void);
void wma_init(void);
void wma_run_due(double now);
void padgame_init(void);
void padgame_frame(unsigned long frame);
void camera_init(void);
void camera_frame(void);
void videomenu_init(void);
void widescreen_options(void);
void vkr_options(void);

/* the display layer (DirectDraw and Direct3D 7 on Vulkan), before DirectSound and DirectInput */
void port_graphics_init(void)
{
    ddraw_init();
}

/* the game's own stand-ins and extras, once, before the program starts (TD6's order: the Bink
   and WMA readers, widescreen, the controller code) */
void game_init(void)
{
    bink_init();
    wma_init();
    widescreen_init();
    padgame_init();
    camera_init();
    videomenu_init();
}

/* an option changed in the game's menus (videomenu.c): the renderer's resolution and widescreen
   read again (the toolkit has already done the frame limit and the controllers) */
void port_options_changed(void)
{
    vkr_options();
    widescreen_options();
}

/* each presented frame: in --test runs (with TD6_TEST_MUSIC=1) the music's samples come at frame
   ends on the virtual clock (wma.c) */
void game_frame(unsigned long frame)
{
    static long hang_at = -2;                   /* TD6_TEST_HANG=N (--test only): the game thread stops
                                                   at frame N for good, to prove the smoke test fails on
                                                   a freeze (tests/prove-hang.sh; as the Hard Truck 2 port) */
    if (hang_at == -2) {
        const char *h = port_getenv("TEST_HANG");
        hang_at = h && *h && deterministic ? atol(h) : -1;
    }
    if (hang_at >= 0 && frame >= (unsigned long)hang_at) {
        LOG(LOG_ALWAYS, "TD6_TEST_HANG: the game thread stops at frame %lu", frame);
        for (;;) sleep(60);
    }
    if (deterministic)
        wma_run_due(frame_clock_ms());
    camera_frame();
}

/* The front end reads no clock: its animations (the rev needle, the menu cursor, the car turning
   in the showroom) move a step a frame, so outside races frames are paced at menu_fps
   (options.txt, default 60) as TD6's own runtime did; races (the main loop's state 2, 0x63b740)
   keep the frame limit as set (none by default), as their physics run on the clock. The core's
   limiter calls this each frame outside test runs. */
double port_frame_limit_ms(double ms)
{
    static double menu_ms = -1;
    if (menu_ms < 0) {
        int mf = atoi(option_str("menu_fps", "60"));
        menu_ms = mf >= 10 ? 1000.0 / mf : 0;
    }
    if (R32(GAME_GAME_STATE) != 2 && menu_ms > ms)
        return menu_ms;
    return ms;
}

/* the controllers' frame (pad.c, after the scripted pad's presses): menus by pad, the race's
   layout, the bet screen, rumble strength */
void port_pad_frame(unsigned long frame)
{
    padgame_frame(frame);
}

/* options.txt: the first start (outside test runs) writes every option listed here, commented out at
   its default, each with its comment */
int port_option_default(int i, const char **key, const char **value)
{
    static const char *const def[][2] = {
        {"display", "window"}, {"resolution", "original"}, {"widescreen", "off"}, {"vsync", "on"},
        {"frame_limit", "off"}, {"menu_fps", "60"}, {"smooth_camera", "on"}, {"rumble", "on"},
        {"controller_deadzone", "6"}};
    if (i < 0 || i >= (int)(sizeof def / sizeof def[0]))
        return 0;
    *key = def[i][0];
    *value = def[i][1];
    return 1;
}

const char *port_option_help(const char *key)
{
    static const char *const help[][2] = {
        {"display", "display: window or fullscreen (Alt+Enter switches too)"},
        {"resolution", "resolution: original (the game's display mode, scaled to the window) or native "
                       "(drawn at the screen's own size; VIDEO OPTIONS then shows that size)"},
        {"widescreen", "widescreen: off (4:3 as shipped), on (match the screen), or an aspect such as 16:9"},
        {"vsync", "vsync: on (frames wait for the screen) or off"},
        {"frame_limit", "frame_limit: off (no limit; with vsync on, the screen's refresh), screen (3 under "
                        "the screen's refresh, for G-Sync / FreeSync) or a rate such as 60 or 144"},
        {"menu_fps", "menu_fps: the front end's frame rate (its animations move a step a frame, made for "
                     "60 Hz): 60, another rate, or off"},
        {"smooth_camera", "smooth_camera: on (races move evenly above 30 fps) or off (as the game: the "
                          "picture steps at each 30 Hz physics tick, seen on hills and jumps)"},
        {"rumble", "rumble: on (the game's own strength, 75 %), off, or a strength: 25, 50, 75 or 100"},
        {"controller_deadzone", "controller_deadzone: the sticks' dead zone against resting drift, percent"},
        {NULL, NULL}};
    for (int h = 0; help[h][0]; h++)
        if (!strcasecmp(help[h][0], key))
            return help[h][1];
    return NULL;
}

/* GlobalMemoryStatus as TD6's own runtime answered: 512 MB, plenty for 1999 and no overflow in
   its arithmetic */
API(KERNEL32, GlobalMemoryStatus, 1)
{
    uint32_t p = ARG(0);
    W32(p, 32);
    W32(p + 4, 30);                      /* memory load % */
    W32(p + 8, 512u << 20);
    W32(p + 12, 384u << 20);
    W32(p + 16, 1024u << 20);
    W32(p + 20, 1024u << 20);
    W32(p + 24, 0x7ffe0000u);
    W32(p + 28, 0x7f000000u);
    return 0;
}
