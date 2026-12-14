/* VIDEO OPTIONS (Enhanced; off in --test runs unless TD6_ENHANCED): the screen's RESOLUTION line goes
   one step past the game's largest mode to NATIVE (options.txt resolution = native: drawn at the
   screen's or window's own size), and a FRAME RATE line before EXIT sets options.txt frame_limit.
   Both are saved to options.txt and applied at once (issue #1 of the public repository).

   The front end's screens are templates (49 of them, 0x3a8 bytes, copied to 0x65de40 by 0x41f840)
   holding up to 16 lines in parallel arrays: each line's string id, its type (the value drawn by
   the switch at 0x41feeb: 0x17 the resolution, 0x420078's table), a pointer to its 16-bit value,
   the step left and right add, its minimum and maximum, a flag (1: selectable) and the value as
   the screen opened. Left and right are generic (0x41fadf: add the step, clamp, write through the
   pointer), so a line is data only. VIDEO OPTIONS is screen 9 (record 0x479ef8, handler 0x41c0d0:
   state 0 sets it up, then each frame); a chosen line returns its number + 1, which the record
   maps to the next screen (+0x20: 0 Escape and 6 EXIT to 11, 1-5 to 12). The FRAME RATE line is
   put in as line 5 and EXIT moved to 6, so the record's map gets 6 -> 12 and 7 -> 11. Its label is
   string 0x1e8, empty and unused in every template and language (0x4823d8, 0x482c20, 0x483008).

   The resolution's value is an index into the game's mode list (0x581978: count, then width,
   height, depth), which on leaving (0x41c270) becomes the mode's size (0x65bcbe..) and the mode
   the races set. NATIVE is the index one past the list: on leaving, the game is given its largest
   mode (the renderer draws at the screen's size whatever the mode, as with resolution = native in
   options.txt), and the screen opens on NATIVE again while the option says native. */
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include "runtime.h"
#include "options.h"
#include "funcs.h"
#include "vk.h"

#define MENU        0x65de40u           /* the open screen's template */
#define M_ID        (MENU + 0x1a)       /* s16[16] string ids (0xffff ends) */
#define M_TYPE      (MENU + 0x3a)       /* s16[16] */
#define M_PTR       (MENU + 0x5c)       /* u32[16] the values */
#define M_STEP      (MENU + 0x9c)
#define M_MIN       (MENU + 0xbc)
#define M_MAX       (MENU + 0xdc)
#define M_FLAG      (MENU + 0xfc)
#define M_CUR       (MENU + 0x11c)
#define M_COUNT     0x65e1deu           /* the lines */
#define M_SPACING   0x65e1e0u           /* pixels between lines */
#define SCREEN_STATE 0x65b674u          /* 0: the handler sets the screen up */
#define VIDEO_RECORD 0x479ef8u          /* screen 9's record; +0x20: next screen per return value */
#define MODES       0x581978u           /* the mode list: count, chosen, then {w, h, bits} */
#define RES_VALUE   0x65bcbcu           /* RESOLUTION's value: an index into the list */
#define FR_LINE     5
#define FR_STRING   0x1e8

static const struct { const char *label, *value; } rates[] = {
    {"60", "60"}, {"75", "75"}, {"90", "90"}, {"120", "120"}, {"144", "144"}, {"165", "165"},
    {"240", "240"}, {"SCREEN", "screen"}, {"UNLIMITED", "off"}};
#define NRATES (int)(sizeof rates / sizeof rates[0])

static uint32_t fr_value, text_buf;
static int on, in_video, leaving, last_fr = -1, last_native = -1;

static void first_open(void);
static int16_t r16s(uint32_t a) { return (int16_t)R16(a); }

static int rate_index(void)
{
    const char *v = option_str("frame_limit", "off");
    for (int i = 0; i < NRATES; i++)
        if (!strcasecmp(v, rates[i].value))
            return i;
    int n = atoi(v), best = NRATES - 1, bd = 1 << 30;  /* another number: the nearest listed */
    if (n > 0)
        for (int i = 0; i < 7; i++) {
            int d = abs(atoi(rates[i].value) - n);
            if (d < bd) bd = d, best = i;
        }
    return best;
}

static int native_on(void) { return !strcasecmp(option_str("resolution", "original"), "native"); }

/* the screen set up: the FRAME RATE line in before EXIT, RESOLUTION allowed one past the list */
static void setup(void)
{
    int n = r16s(M_COUNT);
    if (n != 6 || r16s(M_ID + 2 * FR_LINE) != 0x1ef)      /* (not the layout this was made for) */
        return;
    static const uint32_t arr16[] = {M_ID, M_TYPE, M_STEP, M_MIN, M_MAX, M_FLAG, M_CUR};
    for (unsigned k = 0; k < sizeof arr16 / sizeof arr16[0]; k++)   /* EXIT to line 6 */
        W16(arr16[k] + 2 * 6, R16(arr16[k] + 2 * FR_LINE));
    W32(M_PTR + 4 * 6, R32(M_PTR + 4 * FR_LINE));
    W16(M_ID + 2 * 7, 0xffff);
    W16(M_TYPE + 2 * 7, 0xffff);
    int fi = rate_index();
    W16(fr_value, (uint16_t)fi);
    W16(M_ID + 2 * FR_LINE, FR_STRING);
    W16(M_TYPE + 2 * FR_LINE, 0x17);                        /* drawn by 0x422fa0, whose hook draws it */
    W32(M_PTR + 4 * FR_LINE, fr_value);
    W16(M_STEP + 2 * FR_LINE, 1);
    W16(M_MIN + 2 * FR_LINE, 0);
    W16(M_MAX + 2 * FR_LINE, NRATES - 1);
    W16(M_FLAG + 2 * FR_LINE, 1);
    W16(M_CUR + 2 * FR_LINE, (uint16_t)fi);
    W16(M_COUNT, 7);
    if (R16(MENU + 8) == 6)                                 /* (the line buttons drawn) */
        W16(MENU + 8, 7);
    if (R16(MENU + 0x0c))                                   /* (spacing from the height, as 0x41f91d) */
        W16(M_SPACING, (uint16_t)(r16s(MENU + 6) / 7));
    int modes = (int)R32(MODES);
    W16(M_MAX, (uint16_t)modes);                            /* RESOLUTION: NATIVE one past the list */
    if (native_on()) {
        W16(RES_VALUE, (uint16_t)modes);
        W16(M_CUR, (uint16_t)modes);
    }
    last_fr = fi;
    last_native = native_on();
}

/* each frame on the screen: a changed line saved and applied */
static void frame(void)
{
    int changed = 0;
    if (r16s(M_COUNT) != 7)
        return;
    int fi = r16s(fr_value);
    if (fi >= 0 && fi < NRATES && fi != last_fr) {
        option_set("frame_limit", rates[fi].value);
        last_fr = fi;
        changed = 1;
    }
    int nat = r16s(RES_VALUE) >= (int)R32(MODES);
    if (!leaving && nat != last_native) {                   /* (leaving: the value given the game) */
        option_set("resolution", nat ? "native" : "original");
        last_native = nat;
        changed = 1;
    }
    if (changed) {
        LOG(LOG_ALWAYS, "VIDEO OPTIONS: resolution %s, frame_limit %s", option_str("resolution", "original"),
            option_str("frame_limit", "off"));
        options_save();
        options_changed();
    }
}

static int video_options_hook(CPU *c)
{
    int setting_up = R32(SCREEN_STATE) == 0;
    if (setting_up && !fr_value)
        first_open();
    in_video = 1;
    leaving = 0;
    F_0041c0d0_orig(c);
    in_video = 0;
    if (setting_up)
        setup();
    else
        frame();
    return 1;
}

/* leaving: NATIVE gives the game its largest mode */
static int video_mode_sync_hook(CPU *c)
{
    (void)c;
    leaving = 1;
    int modes = (int)R32(MODES);
    if (modes > 0 && r16s(RES_VALUE) >= modes)
        W16(RES_VALUE, (uint16_t)(modes - 1));
    return 0;
}

/* a line's value drawn as 0x422fa0 draws RESOLUTION's (ECX the line, EDX passed on, the stack
   argument the line's y): text at the template's x + 0x118 by 0x413980 (ECX 2, EDX x; y, text) */
static void draw_text(CPU *c, const char *s)
{
    uint32_t y = R32(c->esp + 4);
    size_t n = strlen(s);
    for (size_t i = 0; i <= n; i++)
        W8(text_buf + (uint32_t)i, (uint8_t)s[i]);
    c->ecx = 2;
    c->edx = (uint32_t)(r16s(MENU) + 0x118);
    guest_call(c, 0x413980u, 2, y, text_buf);
}

int videomenu_text_hook(CPU *c)
{
    char s[64];
    if (!on || !in_video)
        return 0;
    if ((int)c->ecx == FR_LINE && r16s(M_COUNT) == 7) {
        int fi = r16s(fr_value);
        snprintf(s, sizeof s, "%s", fi >= 0 && fi < NRATES ? rates[fi].label : "?");
    } else if (c->ecx == 0 && r16s(RES_VALUE) >= (int)R32(MODES)) {
        int w = 0, h = 0;
        vk_native_size(&w, &h);
        if (w > 0 && h > 0)
            snprintf(s, sizeof s, "NATIVE %d, %d", w, h);
        else
            snprintf(s, sizeof s, "NATIVE");
    } else {
        return 0;
    }
    draw_text(c, s);
    c->ret = R32(c->esp);                                   /* 0x422fa0's own return: ret 4 */
    c->esp += 8;
    return 1;
}

/* the first time the screen opens (not at start, so runs that never open it keep their memory) */
static void first_open(void)
{
    static const char label[] = "FRAME RATE";
    uint32_t s = galloc(sizeof label);
    for (unsigned i = 0; i < sizeof label; i++)
        W8(s + i, (uint8_t)label[i]);
    static const uint32_t tables[] = {0x4823d8u, 0x482c20u, 0x483008u};   /* the three languages */
    for (int t = 0; t < 3; t++)
        W32(tables[t] + 4 * FR_STRING, s);
    W16(VIDEO_RECORD + 0x20 + 2 * 6, 0x0c);                 /* return 6 (FRAME RATE): as lines 1-5 */
    W16(VIDEO_RECORD + 0x20 + 2 * 7, 0x0b);                 /* return 7 (EXIT): as EXIT was */
    fr_value = galloc(2);
    text_buf = galloc(64);
}

void videomenu_init(void)
{
    on = !deterministic || port_getenv("ENHANCED");
    if (!on)
        return;
    hook_video_options = video_options_hook;
    hook_video_mode_sync = video_mode_sync_hook;
}
