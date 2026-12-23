/* Controllers in TD6 (pad.h): menus by pad, a ready Xbox layout for races, keyboard beside it.

   Races. A player's controls are 16 entries per controller in their profile (0x65b688 +
   controller * 0x40: steer left, steer right, accelerate, brake, hand brake, horn, gear up, gear
   down, rear view, camera - the CONTROLLER OPTIONS screen's order; 0 the keyboard's key codes,
   else a joystick's: 1 / 2 X- / X+, 0x200 / 0x400 Y- / Y+, 0x40000 << b button b < 8). Entering a race (0x4450a0) the game turns the one the
   player chose (CONTROLLER in its options; the keyboard unless changed) into the live tables and
   0x409a50(ECX = joystick + 1, 0 the keyboard) applies them: with X on the steering and Y on the
   pedals it reads them as analog axes. A joystick it gives only the actions mapped on it from the
   keyboard; the rest stay keys.
   With a controller connected and the keyboard chosen, the race gets the XBOX layout here (hook on
   0x409a50): left stick steering, RT accelerate and LT brake (pad.c's Y), A hand brake, B gear up,
   X gear down, Y camera, LB rear view, RB horn; and every action keeps its key too. The race's
   ticks then read the controller in use - the one used last, so a second device for the same
   pad (Handheld Daemon's virtual one beside the built-in) or a second pad takes over as soon as
   it is used - with the keys, where the game would read the keyboard alone (hook on 0x408d00
   for its call from 0x446e50). A player who
   picks the controller in the game's options keeps their own mapping (the keys go on for what it
   leaves out, as the game does) - except that the game's untouched joystick default (X for
   steering, buttons 0-7 for the rest: A accelerating, B braking, no triggers) becomes the same
   XBOX layout in the profile, so the options screen shows what a race does and it can be changed
   there. That screen names a joystick's controls from DirectInput's object names ("X AXIS <",
   "BUTTON 0"; kept in the joystick's record, 0x40aaf0): they become the pad's (LS LEFT, RT, A).

   Menus. TD6's menus read the keyboard only (the pause menu also a joystick's X/Y and buttons in
   its digital mode). With a controller, outside races and in the pause menu (0x62e16c), the D-pad
   and the left stick are the arrow keys, A and Start Enter, B Escape; in a race Start is Escape
   (pause). The keys are pressed in the keyboard state the game reads, released when the
   controller lets go or the race goes on.

   Plugged in later. The game looks for joysticks once, at start-up (0x408eb0: EnumDevices with
   0x409ed0, which skips the ones it has and sets up a new one: device, data format, cooperative
   level); a controller connected after that is handed to that callback at a frame end, so it is
   the game's next joystick and the next race takes it. Unplugged, its device reads at rest and
   the keyboard goes on; one plugged back in takes the same joystick.

   In test runs none of this unless TD6_ENHANCED is set: the game's memory is then as shipped. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "runtime.h"
#include "image.h"
#include "input.h"
#include "pad.h"
#include "options.h"
#include "funcs.h"

#define RACE_PAUSED   0x62e16cu         /* the race is paused (its ticks skipped) */
#define JOY_COUNT     0x4e1f30u         /* joysticks the game set up */
#define LIVE_KEYS     0x4e1ef0u         /* the keyboard's 16 codes for the race (0x4450a0) */
#define LIVE_JOY      0x4e203cu         /* the joystick's 16 entries */
#define JOY_KEYS      0x509400u         /* the keys for what the joystick leaves out */
#define GAME_DI       0x4e2148u         /* the game's IDirectInput7 */
#define JOY_FOUND     0x409ed0u         /* its EnumDevices callback for joysticks */
#define CAR_JOYSTICK  0x5853d8u         /* per car: its joystick + 1 for force feedback (0x4317e0) */

static int allowed;
static int xbox_active;                 /* this race's controls are the XBOX layout */

/* Rumble (option "rumble", on unless off): controllers are force-feedback devices, so the game
   creates and plays its effects (dinput.c turns them into the motors' rumble; DESIGN, decision 2).
   It plays them for the cars that have a joystick (0x5853d8, set from the controller chosen):
   with the XBOX layout the player's car is given the joystick it reads there too. */
static int rumble_percent(void)         /* 0 off, -1 the game's own strength, else the percentage */
{
    const char *v = option_str("rumble", NULL);
    if (!v)
        return -1;
    int n = atoi(v);
    if (n > 0)
        return n > 100 ? 100 : n;
    return option_bool("rumble", 1) || !strcasecmp(v, "on") ? -1 : 0;
}

int ifc_rumble_wanted(void)
{
    return (!deterministic || getenv("TD6_ENHANCED")) && rumble_percent() != 0;
}

/* "rumble = <percent>": the game's force-feedback strength (0x50ae50, from its settings in 25 %
   steps, 0.75 unless changed) */
static void rumble_strength(void)
{
    int p = rumble_percent();
    if (p <= 0)
        return;
    float want = (float)p / 100.0f;
    uint32_t u;
    memcpy(&u, &want, 4);
    if (R32(0x50ae50u) != u)
        W32(0x50ae50u, u);
}

static const uint32_t xbox_layout[16] = {
    1, 2, 0x200, 0x400,                 /* X- X+ Y- Y+: steer, accelerate, brake */
    0x400000,                           /* A: hand brake */
    0x100000,                           /* B: gear up */
    0x200000,                           /* X: gear down */
    0x2000000,                          /* Y: camera */
    0x800000,                           /* LB: rear view */
    0x1000000,                          /* RB: horn */
    0, 0, 0, 0, 0, 0};

/* The game's joystick (0-based) for the controller in use - the one used last: a handheld can
   show one controller as more than one device (Handheld Daemon's virtual pad beside the built-in
   one) and a docked one has more; else the first. */
static int race_joystick(void)
{
    uint32_t n = R32(JOY_COUNT);
    int slot = pad_active_slot();
    for (uint32_t j = 0; j < n && j < 8 && slot >= 0; j++) {
        uint32_t rec = R32(0x4e20c4u + 4 * j);
        if (rec && dinput_device_slot(R32(rec)) == slot)
            return (int)j;
    }
    return 0;
}

static int race_joy = -1;               /* the joystick the XBOX layout reads now */

static void use_joystick(int j)
{
    if (j == race_joy)
        return;
    race_joy = j;
    if (ifc_rumble_wanted())
        W32(CAR_JOYSTICK, (uint32_t)j + 1);   /* the player's car rumbles on it */
    LOG(LOG_ALWAYS, "controller: the race reads joystick %d (the XBOX layout)", j + 1);
}

/* 0x409a50 at entry: ECX = the joystick + 1 chosen for the race, 0 the keyboard */
static int controls_apply_hook(CPU *c)
{
    xbox_active = 0;
    if (c->ecx != 0 || !pad_count() || (int32_t)R32(JOY_COUNT) < 1)
        return 0;
    for (int i = 0; i < 16; i++) {
        W32(JOY_KEYS + 4 * i, R32(LIVE_KEYS + 4 * i));     /* every action keeps its key */
        W32(LIVE_JOY + 4 * i, xbox_layout[i]);
    }
    race_joy = -1;
    use_joystick(race_joystick());
    c->ecx = (uint32_t)race_joy + 1;
    xbox_active = 1;
    LOG(LOG_INPUT, "padgame: the race takes the XBOX layout on joystick 1, the keys beside it");
    return 0;
}

/* 0x408d00, the keyboard's controls for a race tick, called by 0x446e50 when the player's
   controller is the keyboard: with the XBOX layout, joystick 1's instead (0x408cf0, which reads
   the keys for every action as well) */
static int race_keys_hook(CPU *c)
{
    if (!xbox_active || R32(c->esp) != 0x446e91u)
        return 0;
    use_joystick(race_joystick());
    c->ecx = (uint32_t)race_joy;
    F_00408cf0(c);
    return 1;
}

/* ------------------------------------------------------------------ the options screen */
#define JOY_RECORDS   0x4e20c4u         /* the joysticks' records */
#define PROFILE_CTL   0x65b688u         /* the player's controls, 0x40 per controller */

/* The game's default for a joystick, and the XBOX layout in the profile's terms */
static const uint32_t joy_default[10] = {1, 2, 0x40000, 0x80000, 0x100000, 0x200000, 0x400000, 0x800000,
                                         0x1000000, 0x2000000};
static const uint32_t joy_xbox[10] = {
    1, 2,                               /* steering: the left stick */
    0x200, 0x400,                       /* accelerate RT, brake LT (Y- / Y+) */
    0x40000 << 0,                       /* hand brake A */
    0x40000 << 5,                       /* horn RB */
    0x40000 << 1,                       /* gear up B */
    0x40000 << 2,                       /* gear down X */
    0x40000 << 4,                       /* rear view LB */
    0x40000 << 3};                      /* camera Y */

static const char *const axis_label[4] = {"LS LEFT", "LS RIGHT", "RT", "LT"};
static const char *const button_label[11] = {"A", "B", "X", "Y", "LB", "RB", "BACK", "START",
                                             "LS PRESS", "RS PRESS", "GUIDE"};

static void wstr(uint32_t a, const char *t)
{
    size_t n = strlen(t);
    memcpy(gptr(a), t, n + 1);
}

static void options_screen(void)
{
    uint32_t n = R32(JOY_COUNT);
    for (uint32_t j = 0; j < n && j < 8; j++) {
        uint32_t rec = R32(JOY_RECORDS + 4 * j);
        if (!rec || strcmp((const char *)gptr(rec + 0x2f8), "X AXIS <"))
            continue;
        for (int a = 0; a < 4; a++)
            wstr(rec + 0x2f8 + 0x1a * (uint32_t)a, axis_label[a]);
        for (int b = 0; b < 11; b++)
            wstr(rec + 0x360 + 0x1a * (uint32_t)b, button_label[b]);
        LOG(LOG_INPUT, "padgame: joystick %u's controls named as a pad's", j + 1);
    }
    for (uint32_t ctl = 1; ctl <= n && ctl <= 8; ctl++) {
        uint32_t p = PROFILE_CTL + 0x40 * ctl;
        int dflt = 1;
        for (int i = 0; i < 10 && dflt; i++)
            dflt = R32(p + 4 * (uint32_t)i) == joy_default[i];
        if (!dflt)
            continue;
        for (int i = 0; i < 10; i++)
            W32(p + 4 * (uint32_t)i, joy_xbox[i]);
        LOG(LOG_INPUT, "padgame: joystick %u's default controls made the XBOX layout", ctl);
    }
}

/* ------------------------------------------------------------------ menus by pad */
enum { MK_UP, MK_DOWN, MK_LEFT, MK_RIGHT, MK_ENTER, MK_ESCAPE, MK_N };
static const int mk_dik[MK_N] = {0xc8, 0xd0, 0xcb, 0xcd, 0x1c, 0x01};
static int mk_down[MK_N];

static void mk_set(int k, int down)
{
    if (mk_down[k] == down)
        return;
    mk_down[k] = down;
    input_key(mk_dik[k], down);
}

/* ------------------------------------------------------------------ the bet screen */
/* PLACE YOUR BET (menu screen 114 in 0x65e260 [verified: memory reads, 79 the single race menu
   before it, 129 the prize money after; 125 between, its list of bets]) takes the bet only as typed digits: a digit makes it
   bet * 10 + digit (refused past 5 digits), Backspace bet / 10 [verified: 500, three Backspaces,
   0, then 7: 7] (the keyboard's characters, WM_CHAR, queued at 0x509300),
   and OK raises a bet under the minimum to it (0x413481). Up and down move between OK and
   CANCEL; left and right do nothing. With a controller, left and right (D-pad or stick, held to
   repeat) lower and raise the bet by 100 between the minimum (0x65dbb0) and the lower of the
   maximum (0x65dbac) and the player's credits (0x65bcb8) [verified: read at the screen: 500,
   2000, 16000; the bet itself 0x65bdb0], typed as five Backspaces and its digits through the
   window procedure as the keyboard's are; and the screen's title (entry 102 of the menus' string table, 0x482570)
   says so while it is up. */
#define MENU_SCREEN   0x65e260u
#define SCREEN_BET    114
#define SCREEN_BET_LIST 125
#define BET_VALUE     0x65bdb0u
#define BET_MIN       0x65dbb0u
#define BET_MAX       0x65dbacu
#define CREDITS       0x65bcb8u
#define TITLE_BET     0x482570u         /* -> "PLACE YOUR BET" (0x4846c0) */

static int bet_typing[10], bet_ntyping, bet_ntyped, bet_key_down, bet_held, bet_hold_frames;
static uint32_t bet_title, bet_title_orig;

static void bet_key(int dik, int down)
{
    input_key(dik, down);
    if (input_script_key_hook)
        input_script_key_hook(dik, down);
}

static void bet_screen(int on)
{
    if (!bet_title_orig)
        bet_title_orig = R32(TITLE_BET);
    if (!on) {
        if (R32(TITLE_BET) != bet_title_orig)
            W32(TITLE_BET, bet_title_orig);
        if (bet_key_down) {
            bet_key(bet_key_down, 0);
            bet_key_down = 0;
        }
        bet_ntyped = bet_ntyping = 0;
        bet_held = 0;
        return;
    }
    if (!bet_title) {
        static const char t[] = "PLACE YOUR BET - LEFT/RIGHT";
        bet_title = galloc(sizeof t);
        memcpy(gptr(bet_title), t, sizeof t);
    }
    W32(TITLE_BET, bet_title);

    /* the digits being typed: one a presented frame, pressed on one and released on the next
       (the menu takes one character a frame [verified: five a frame left two]) */
    extern unsigned long frame_count;
    static unsigned long last_frame;
    if (bet_key_down || bet_ntyped < bet_ntyping) {
        if (frame_count == last_frame)
            return;
        last_frame = frame_count;
    }
    if (bet_key_down) {
        bet_key(bet_key_down, 0);
        bet_key_down = 0;
        return;
    }
    if (bet_ntyped < bet_ntyping) {
        bet_key_down = bet_typing[bet_ntyped++];
        bet_key(bet_key_down, 1);
        return;
    }

    int lx = pad_axis_value(PAD_LX);
    int dir = (pad_held(PAD_DRIGHT) || lx > 20000) - (pad_held(PAD_DLEFT) || lx < -20000);
    if (!dir || dir != bet_held) {
        bet_held = dir;
        bet_hold_frames = 0;
        if (!dir)
            return;
    } else if (++bet_hold_frames < 24 || bet_hold_frames % 6)
        return;                                       /* held: again after 0.4 s, then 10 a second */
    int32_t bet = (int32_t)R32(BET_VALUE), lo = (int32_t)R32(BET_MIN), hi = (int32_t)R32(BET_MAX);
    int32_t credits = (int32_t)R32(CREDITS);
    if (credits < hi)
        hi = credits;
    if (hi < lo)
        return;
    int32_t want = bet + 100 * dir;
    want = want < lo ? lo : want > hi ? hi : want;
    if (want > 99999)
        want = 99999;
    if (want == bet)
        return;
    char digits[8];
    int n = snprintf(digits, sizeof digits, "%d", (int)want);
    bet_ntyping = bet_ntyped = 0;
    for (int32_t v = bet; v > 0 && bet_ntyping < 5; v /= 10)
        bet_typing[bet_ntyping++] = 0x0e;             /* DIK_BACK, one per digit of the bet */
    for (int i = 0; i < n; i++)
        bet_typing[bet_ntyping++] = digits[i] == '0' ? 0x0b : 0x01 + (digits[i] - '0');   /* DIK_0, DIK_1..9 */
    LOG(LOG_INPUT, "padgame: bet %d -> %d", bet, want);
}

/* A connected controller the game has no device for: through its own callback */
static void claim_joysticks(void)
{
    static int refused[INPUT_MAX_JOYS];
    int s = dinput_joy_unclaimed();
    if (s < 0 || refused[s] || !R32(GAME_DI) || !current_cpu())
        return;
    uint32_t n = R32(JOY_COUNT);
    if (n < 8) {
        uint32_t inst = dinput_joy_instance(s), caps = galloc(0x244);
        memset(gptr(caps), 0, 0x244);
        W32(caps, 0x244);
        guest_call(current_cpu(), JOY_FOUND, 2, inst, caps);
        gfree(caps);
        gfree(inst);
    }
    if (R32(JOY_COUNT) != n + 1) {
        refused[s] = 1;
        LOG(LOG_ALWAYS, "controller: joystick %d connected after start-up, but the game took no more joysticks", s);
        return;
    }
    LOG(LOG_ALWAYS, "controller: joystick %d connected after start-up is the game's joystick %u", s, n + 1);
}

/* TD6_AUTOPILOT=1 (tests): the AI drives the player's car, so a scripted run reaches a race's
   end. Each car has a kind for the race's ticks (0x62e634 + car * 0x4c, read by 0x428f00): 1 a
   player's (its controls from 0x656bc0, put on the car by 0x43a290), 2 an AI racer's; the
   player's car is made an AI racer. */
static void autopilot(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("TD6_AUTOPILOT");
        on = e && *e && *e != '0';
    }
    if (on && R32(GAME_GAME_STATE) == 2 && R8(0x62e634u) == 1) {
        W8(0x62e634u, 2);
        LOG(LOG_ALWAYS, "TD6_AUTOPILOT: the AI drives the player's car");
    }
}

void padgame_frame(unsigned long frame)
{
    (void)frame;
    autopilot();
    if (!allowed)
        return;
    claim_joysticks();
    rumble_strength();
    if (R32(GAME_GAME_STATE) == 1)
        options_screen();
    {   /* (the menu loop sets 0x65e260 to each of the screen's panels in turn: 114, then 125 for
           its list of bets [verified: alternate reads at the bet screen]) */
        static int at_bet;
        uint32_t scr = R32(MENU_SCREEN);
        at_bet = pad_count() && R32(GAME_GAME_STATE) == 1 &&
                 (scr == SCREEN_BET || (at_bet && scr == SCREEN_BET_LIST));
        bet_screen(at_bet);
    }
    int want[MK_N] = {0};
    if (pad_count()) {
        int state = (int)R32(GAME_GAME_STATE), paused = R32(RACE_PAUSED) != 0;
        int lx = pad_axis_value(PAD_LX), ly = pad_axis_value(PAD_LY);
        if (state != 2 || paused) {
            want[MK_UP] = pad_held(PAD_DUP) || ly < -20000;
            want[MK_DOWN] = pad_held(PAD_DDOWN) || ly > 20000;
            want[MK_LEFT] = pad_held(PAD_DLEFT) || lx < -20000;
            want[MK_RIGHT] = pad_held(PAD_DRIGHT) || lx > 20000;
            want[MK_ENTER] = pad_held(PAD_A) || (state != 2 && pad_held(PAD_START));
            want[MK_ESCAPE] = pad_held(PAD_B) || (paused && pad_held(PAD_START));
        } else
            want[MK_ESCAPE] = pad_held(PAD_START);
    }
    for (int k = 0; k < MK_N; k++)
        mk_set(k, want[k]);
}

/* The joystick TD6 sees (pad.c's port_pad_send; the toolkit merges every controller into it).
   TD6 reads a joystick's X and Y axes and its first buttons only (0x40a010): X steers, Y is one
   axis for accelerating (up, -) and braking (down, +), as wheel pedals were then. So its Y is the
   triggers together (LT - RT: RT accelerates, LT brakes, as Windows' driver puts an Xbox
   controller's triggers on one axis) and the left stick's up/down goes to Z: the layout TD6's
   own runtime gave it. The toolkit's default is Windows' with Y and Z the other way round, which
   left the races with no pedals [verified 2026-11-14: the maintainer, "controllers are broken outside of
   menu"; the race's Y read the left stick]. Buttons and the D-pad as the toolkit's (the same
   order TD6's runtime used). */
static const int td6_joy_button[PAD_BUTTONS] = {0, 1, 2, 3, 6, 10, 7, 8, 9, 4, 5, -1, -1, -1, -1, 11,
                                                12, 13, 14, 15, -1, -1, -1, -1, -1, -1};
static int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

int port_pad_send(int joy, const PadState *st)
{
    input_joy_axis(joy, INPUT_AXIS_X, st->axis[PAD_LX]);
    input_joy_axis(joy, INPUT_AXIS_Y, clamp16(st->axis[PAD_LT] - st->axis[PAD_RT]));
    input_joy_axis(joy, INPUT_AXIS_Z, st->axis[PAD_LY]);
    input_joy_axis(joy, INPUT_AXIS_RX, st->axis[PAD_RX]);
    input_joy_axis(joy, INPUT_AXIS_RY, st->axis[PAD_RY]);
    for (int b = 0; b < PAD_BUTTONS; b++)
        if (td6_joy_button[b] >= 0)
            input_joy_button(joy, td6_joy_button[b], st->button[b]);
    int up = st->button[PAD_DUP], dn = st->button[PAD_DDOWN], l = st->button[PAD_DLEFT], r = st->button[PAD_DRIGHT];
    int v = INPUT_POV_CENTERED;
    if (up && r) v = 4500; else if (r && dn) v = 13500;
    else if (dn && l) v = 22500; else if (l && up) v = 31500;
    else if (up) v = 0; else if (r) v = 9000; else if (dn) v = 18000; else if (l) v = 27000;
    input_joy_pov(joy, 0, v);
    return 1;
}

void padgame_init(void)
{
    allowed = !deterministic || getenv("TD6_ENHANCED");
    if (allowed) {
        hook_controls_apply = controls_apply_hook;
        hook_race_keys = race_keys_hook;
    }
}
