/* Navigation (ARCHITECTURE.md):
 *   X/MOD / Y/MOD short: next / previous page; long: MOD page filtered to
 *     joystick X + X IN / joystick Y + Y IN (like the stock XMOD/YMOD pages)
 *   SAVE short: select / confirm;  SAVE long: Actions menu
 *   FREQ short: back / cancel (to PLAY from a page's top level)
 *   DATA: move focus, or change the value while editing
 *   MOD grid: hold X/MOD + DATA = destinations (x), hold Y/MOD + DATA =
 *     sources (y), DATA alone = depth of the focused cell
 * Pages: PLAY, MODEL, MOD, LFO 1, ENV 1, PATCH; the route editor is a
 * sub-page opened from MOD, LFO or ENV.
 *
 * Text geometry: font_body capitals occupy the 7 rows above the baseline.
 * A 9-pixel row at y has its baseline at y + 8, leaving one clear row above
 * the text inside a highlight bar and one between the bar and the next row. */
/* The panel UI runs once per 20 ms frame and never touches audio: compiled
   for size (image space), which leaves the sound unchanged. */
#pragma GCC optimize ("Os")

#include "ui/app.h"
#include "ui/gfx.h"
#include "ui/format.h"
#include "ui/ui.h"
#include "ui/graphs.h"
#include "engine.h"
#include "analog.h"
#include "mathx.h"
#include "midi_map.h"
#include "victor_dev.h"
#include "usb_midi.h"
#include "settings.h"
#include "filter.h"
#include "delay.h"
#include "dyn.h"
#include "display.h"
#include "version.h"
#include "synth/model.h"

/* Pages in X/MOD order. Each page LED shows up to two pages: green for the
   first, red for the second. page_led[] gives the LED (0-5)
   and colour (0 green, 1 red) of each page. MODEL follows PLAY (the most
   used page, its own LED); LFO and ENV share the mod-source LED. SCOPE (red
   on the PLAY LED) is last, so Y/MOD on PLAY reaches it in one press. */
/* FX is three tab pages (FLT, CHR, VRB) in the X/MOD cycle, sharing the FX
   LED colour; the title shows them as tabs (room for more effects later). */
/* Pages in X/MOD order, grouped as the six page LEDs: each
   group's pages are the tabs in the title. page_led[] gives the LED (0-5)
   and colour (0 green, 1 red); the FX tabs share FX's red. Holding FREQ
   opens the page overview for long jumps. */
typedef enum { PAGE_PLAY, PAGE_SCOPE, PAGE_MODEL, PAGE_FLT, PAGE_CHR, PAGE_DLY, PAGE_VRB, PAGE_DYN, PAGE_TUNE, PAGE_IO, PAGE_MOD,
               PAGE_SEQ, PAGE_LFO, PAGE_ENV, PAGE_PATCH, PAGE_SYSTEM, PAGE_COUNT } page_id;
static const char *const page_titles[PAGE_COUNT] = {"PLAY", "SCOPE", "MODEL", "FLT", "CHR", "DLY", "VRB", "DYN", "TUNE", "I/O", "MOD",
                                                    "SEQ", "LFO", "ENV", "PATCH", "SYS"};
static const char *const page_names[PAGE_COUNT] = {"PLAY", "SCOPE", "MODEL", "FILTER", "CHORUS", "DELAY", "REVERB", "DYNAMICS", "TUNE",
                                                   "I/O", "MOD MATRIX", "SEQUENCER", "LFO", "ENVELOPE", "PATCH", "SYSTEM"};
static const uint8_t page_led[PAGE_COUNT][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {2, 1}, {3, 0},
                                                {3, 1}, {4, 0}, {4, 1}, {5, 0}, {5, 1}};
static const char *const scope_tabs[3] = {"WAV", "SPC", "VEC"};
/* 7x7 page icons, '#' = lit. */
static const char *const page_icons[PAGE_COUNT][7] = {
    {"...##..", "...#.#.", "...#...", "...#...", ".###...", "####...", ".##...."},   /* PLAY: note */
    {"#######", "#.....#", "#.#...#", "##.#.##", "#...#.#", "#.....#", "#######"},   /* SCOPE: screen */
    {".......", "..#....", ".#.#...", "#...#.#", ".....#.", ".......", "......."},   /* MODEL: wave */
    {"####...", "....#..", "....#..", ".....#.", ".....#.", "......#", "......#"},   /* FLT: low-pass */
    {".##.##.", "#..#..#", ".......", ".##.##.", "#..#..#", ".......", "......."},   /* CHR: two waves */
    {"#......", "#......", "#..#...", "#..#...", "#..#..#", "#..#..#", "......."},   /* DLY: echoes */
    {"#......", "#.#....", "#.#....", "#.#.#..", "#.#.#..", "#.#.#.#", "#######"},   /* VRB: decay */
    {"....###", "...#...", "..#....", ".#.....", "#......", "#......", "#######"},   /* DYN: knee */
    {"#...#..", "#...#..", "#...#..", ".#.#...", "..#....", "..#....", "..#...."},   /* TUNE: fork */
    {".###...", "#...#..", "#.#.#..", "#...#..", ".###...", "..#....", "..#...."},   /* I/O: jack */
    {"###.###", "#.#.#.#", "###.###", ".......", "###.###", "#.#.#.#", "###.###"},   /* MOD: grid */
    {"......#", "....#.#", "..#.#.#", "#.#.#.#", "#.#.#.#", "#.#.#.#", "#######"},   /* SEQ: steps */
    {"...#...", "..#.#..", ".#...#.", "#.....#", ".......", ".......", "......."},   /* LFO: triangle */
    {".#.....", "#.#....", "#..###.", "#....#.", "#.....#", ".......", "......."},   /* ENV: ADSR */
    {".###...", "#...###", "#.....#", "#.....#", "#.....#", "#######", "......."},   /* PATCH: folder */
    {".#.#.#.", "#######", ".#...#.", "##.#.##", ".#...#.", "#######", ".#.#.#."},   /* SYSTEM: gear */
};

static const param_id flt_params[] = {P_FILTER_TYPE, P_FILTER_INPUT, P_FILTER_CUTOFF, P_FILTER_RES, P_FILTER_SPREAD, P_FILTER_KEYTRACK, P_FILTER_DRIVE};
static const param_id chr_params[] = {P_CHORUS_MIX, P_CHORUS_RATE, P_CHORUS_DEPTH};
static const param_id dly_params[] = {P_DLY_TYPE, P_DLY_MIX, P_DLY_SYNC, P_DLY_TIME, P_DLY_FEEDBACK, P_DLY_TONE, P_DLY_MOD};
static const param_id vrb_params[] = {P_REVERB_TYPE, P_REVERB_AMOUNT,
                                     P_REVERB_TIME, P_REVERB_DIFFUSION, P_REVERB_FILTER};
/* VECTOR shows each wave's COARSE / FINE under it (model_uses_param). */
static const param_id model_params[] = {P_MODEL, P_WAVE_A, P_WAVE_A_COARSE, P_WAVE_A_FINE, P_WAVE_B, P_WAVE_B_COARSE, P_WAVE_B_FINE,
                                        P_WAVE_C, P_WAVE_C_COARSE, P_WAVE_C_FINE, P_WAVE_D, P_WAVE_D_COARSE, P_WAVE_D_FINE,
                                        P_TIMBRE, P_COLOR, P_VEC_X, P_VEC_Y, P_LEVEL, P_MORPH, P_MORPH_TARGET};
/* MIDI CHANNEL is global now (SYSTEM page); P_MIDI_CHANNEL stays unused. */
static const param_id tune_params[] = {P_KNOB_RANGE, P_KNOB_BASE, P_COARSE, P_FINE, P_TRANSPOSE, P_SCALE, P_LOW_FREQ, P_MIDI_PITCH};
static const param_id dyn_params[] = {P_DYN_TYPE, P_DYN_THRESH, P_DYN_RATIO, P_DYN_ATTACK, P_DYN_RELEASE, P_DYN_MAKEUP};
static const param_id io_out_params[] = {P_VOLUME, P_X_OUT_MODE, P_Y_OUT_MODE};
static const param_id input_params[] = {P_IN1_POLARITY, P_IN1_RESPONSE, P_IN1_SMOOTH, P_IN1_OFFSET};
static const char *const input_names[INPUT_COUNT] = {"JOY X", "JOY Y", "X IN", "Y IN", "FM IN", "FM KNOB"};
/* LFO / ENV pages list generator 1's IDs; the selected generator n adds 8 * n. */
static const param_id lfo_params[] = {P_LFO1_SHAPE, P_LFO1_RATE, P_LFO1_WIDTH, P_LFO1_PHASE, P_LFO1_RESET, P_LFO1_POLARITY, P_LFO1_SMOOTH, P_LFO1_AXIS};
static const param_id env_params[] = {P_ENV1_MODE, P_ENV1_ATTACK, P_ENV1_DECAY, P_ENV1_SUSTAIN, P_ENV1_RELEASE, P_ENV1_CURVE, P_ENV1_RETRIG, P_ENV1_AXIS};
static const param_id play_cycle[] = {P_TIMBRE, P_COLOR, P_LEVEL, P_COARSE};

/* List geometry: 6 rows from y = 10, or 4 rows below a graph strip on the
   LFO / ENV pages (set per frame by ui_app_draw / draw_list). */
static int list_rows = 6, list_y0 = 10;
#define ROWS list_rows
#define ROW_Y(r) (list_y0 + (r) * 9)

typedef enum { ITEM_PARAM, ITEM_ROUTE, ITEM_ADD, ITEM_SELECT, ITEM_RECORD, ITEM_INPUT, ITEM_CALIBRATE, ITEM_USB,
               ITEM_STEPS, ITEM_INFO, ITEM_SETTING, ITEM_MIDIMAP } item_kind;
enum { INFO_VERSION, INFO_CPU, INFO_PATCHES, INFO_GATE };
enum { SETTING_CHANNEL, SETTING_CLOCK_OUT, SETTING_OUTPUT, SETTING_BRIGHTNESS, SETTING_SAVER, SETTING_POPUP, SETTING_SLIDE, SETTING_GATE, SETTING_GATE_IN };
typedef struct { uint8_t kind, arg; } item;   /* arg: param id, route slot, or source for ADD */

typedef enum { FILTER_NONE, FILTER_X, FILTER_Y } route_filter;
typedef enum { RF_SOURCE, RF_DEST, RF_DEPTH, RF_OFFSET, RF_ACTIVE, RF_COUNT } route_field;
static const char *const route_field_names[RF_COUNT] = {"SOURCE", "DESTINATION", "DEPTH", "OFFSET", "ACTIVE"};

typedef enum { MENU_NONE, MENU_ACTIONS, MENU_CONFIRM, MENU_ROUTES, MENU_MIDIMAP } menu_kind;
typedef enum {
    ACT_SAVE_CURRENT, ACT_SAVE_HERE, ACT_RESET_PARAM, ACT_INIT_PATCH, ACT_LOAD_DISCARD,
    ACT_ADD_ROUTE, ACT_DELETE_ROUTE, ACT_TOGGLE_ROUTE, ACT_ROUTE_DETAILS,
    ACT_RENAME, ACT_COPY_TO, ACT_LOAD_SOUND, ACT_MIDI_LEARN, ACT_MIDI_FORGET, ACT_ROUTES_HERE,
    ACT_COMPARE, ACT_MORPH_TO, ACT_SAVE_AS, ACT_MOVE_TO, ACT_SWAP_WITH, ACT_REVERT, ACT_DELETE_SLOT,
    ACT_MAP_FORGET, ACT_UNDO_ROUTES,
    ACT_ASSIGN, ACT_REMOVE_ROUTE,        /* parameter's route menu (hold Y/MOD on it) */
    /* TIDY ROUTES menu (MOD page, hold Y/MOD), in menu order; then the
       parameter menu's CLEAR ALL HERE (confirmed like them) */
    ACT_DEFAULT_CONTROLS, ACT_CLEAR_JOY, ACT_CLEAR_FMKNOB, ACT_CLEAR_JACKS, ACT_CLEAR_LFOS, ACT_CLEAR_ENVS,
    ACT_CLEAR_SEQ, ACT_CLEAR_OFF, ACT_CLEAR_ALL, ACT_CLEAR_HERE,
} action_id;
/* Slot picker operations (hold SAVE > COPY TO / MOVE TO / ...). */
typedef enum { PICK_COPY, PICK_MOVE, PICK_SWAP, PICK_SAVE_AS, PICK_MORPH } pick_op;
#define MENU_MAX 24
#define MENU_VISIBLE 5

static struct {
    page_id page;
    int focus[PAGE_COUNT], top[PAGE_COUNT];
    route_filter filter;
    int editing;
    float edit_before;
    float model_candidate;
    int play_param;
    int grid_row, grid_col, grid_top, grid_left;   /* MOD grid cursor and scroll */
    mod_route grid_before;
    int grid_had_route;
    int lfo_sel, env_sel;        /* generator shown on the LFO / ENV page (0-3) */
    int input_sel;               /* input shown on the I/O page (0-5) */
    int recording;               /* motion capture in progress */
    int rec_gen;                 /* 0-3 LFO, 4-7 ENV */
    int8_t trail_x[48], trail_y[48];
    int route_open;              /* route editor showing */
    int route_slot, route_focus, route_top;
    mod_route route_before;
    patch current;
    int slot;
    int dirty;
    menu_kind menu;
    action_id menu_items[MENU_MAX];
    uint8_t menu_arg[MENU_MAX];  /* per item: route slot for REMOVE */
    int label_arg;               /* arg of the item being labelled */
    int menu_count, menu_focus, menu_top;
    int action_param;            /* parameter the actions apply to, or -1 */
    int renaming, ren_pos;       /* rename editor */
    char ren_name[PATCH_NAME_LEN + 1];
    int picking, copy_src, copy_dst;
    pick_op pick;
    int comparing;               /* hearing the saved version (COMPARE) */
    int morphing;                /* MORPH screen */
    int steps_open, step_cursor, step_editing;   /* SEQ step editor */
    int scope_zoom, scope_view;      /* SCOPE: 0 wave, 1 spectrogram, 2 vector */
    int map_focus, map_param;    /* SYSTEM > MIDI MAP list */
    const char *menu_title;      /* ACTIONS or TIDY ROUTES */
    int assigning;               /* ASSIGN screen (hold Y/MOD on a parameter) */
    int as_dest, as_src, as_pair, as_frames, as_busy;
    float as_lo[6], as_hi[6];    /* per learn source: range while settling, then the reference */
    mod_route undo[MOD_ROUTES];  /* routes before the last ASSIGN / TIDY change */
    int undo_ok;
    int ymod_frames, ymod_chord; /* Y/MOD hold on the MOD page (TIDY ROUTES on release) */
    unsigned frame;
    int overview, ov_cursor;     /* page overview (hold FREQ) */
    int popup_frames, popup_param;   /* big value popup while turning DATA */
    int slide_step, slide_dir;   /* page change slide */
    unsigned idle_frames;        /* frames without a control (dim / saver) */
    int route_list[MOD_ROUTES], route_list_n, route_list_focus;
    action_id confirm_action;
    char confirm_text[24];
    char names[PATCH_SLOTS][PATCH_NAME_LEN + 1];
    uint8_t valid[PATCH_SLOTS];
    char message[24];
    int message_frames;
    int calibrating, cal_sampling, cal_count, cal_save_err;
    uint32_t cal_sum, cal_half;
    uint16_t cal_min, cal_max;
    voct_calibration cal;
    /* CALIBRATE X/Y OUT: 1 / 3 prompt for X / Y, 2 / 4 measuring, 5 saved.
       oc_phase: settle A, sample A, settle B, sample B. */
    int outcal, oc_phase, oc_wait;
    float oc_v[2];
    out_calibration oc;
    voct_calibration oc_vin;
    const char *cal_error;
} ui;

static void grid_init(void);
static void draw_generator_graph(void);
static int selected_model(void);

static void copy_str(char *dst, const char *src, unsigned max)
{
    unsigned i = 0;
    for (; src[i] && i < max - 1; ++i) dst[i] = src[i];
    dst[i] = 0;
}

static void say(const char *text)
{
    copy_str(ui.message, text, sizeof ui.message);
    ui.message_frames = 75;
}

static void refresh_names(void)
{
    for (int s = 0; s < PATCH_SLOTS; ++s) ui.valid[s] = patch_peek_name((unsigned)s, ui.names[s]) == 0;
}

/* ---------- morph target, compare ---------- */

static float morph_target_base[P_COUNT];

/* Give the engine the MORPH TO slot's sound (or none) for sound s. */
static void morph_sync(const engine_sound *s)
{
    static patch tp;
    int t = (int)param_to_value(P_MORPH_TARGET, s->base[P_MORPH_TARGET]);
    int ok = t > 0 && patch_load((unsigned)(t - 1), &tp) == 0;
    if (ok) for (unsigned p = 0; p < P_COUNT; ++p) morph_target_base[p] = tp.sound.base[p];
    uint32_t start = victor_cycles();
    while (!engine_set_morph_target(ok ? morph_target_base : 0) && victor_cycles() - start < 8000000u) { }
}

/* engine_load_sound, waiting up to 20 ms for a previous load (fade) to finish. */
static int load_sound_wait(const engine_sound *s)
{
    uint32_t start = victor_cycles();
    ui.undo_ok = 0;                          /* the routes it would restore belong to the old sound */
    while (victor_cycles() - start < 8000000u)
        if (engine_load_sound(s)) return 1;
    return 0;
}

static void compare_exit(void)
{
    if (!ui.comparing) return;
    ui.comparing = 0;
    load_sound_wait(&ui.current.sound);
    morph_sync(&ui.current.sound);
}

void ui_app_init(const patch *initial, int slot, int dirty)
{
    ui.current = *initial;
    ui.slot = slot;
    ui.dirty = dirty;
    ui.page = settings_last_page() < PAGE_COUNT ? (page_id)settings_last_page() : PAGE_PLAY;
    grid_init();
    refresh_names();
    morph_sync(&ui.current.sound);
}

int ui_app_working(patch *out, int *slot, int *dirty)
{
    if (ui.comparing) return 0;
    *out = ui.current;
    for (unsigned p = 0; p < P_COUNT; ++p) out->sound.base[p] = engine_base[p];   /* MIDI CC, USB edits too */
    *slot = ui.slot;
    *dirty = ui.dirty;
    return 1;
}

/* ---------- routes ---------- */

static mod_route *route(int slot) { return &ui.current.sound.routes[slot]; }

static int route_used(int slot) { return route(slot)->source != SRC_NONE; }

/* Send a route to the engine; returns 0 if it would create a loop. */
static int push_route(int slot, const mod_route *r)
{
    uint32_t start = victor_cycles();
    while (victor_cycles() - start < 800000u) {   /* up to 2 ms: a block is 0.48 ms */
        if (!engine_busy()) {
            if (!engine_set_route((unsigned)slot, r)) return 0;
            *route(slot) = *r;
            ui.dirty = 1;
            return 1;
        }
    }
    return 0;
}

static int next_modulatable(int id, int dir)
{
    for (int n = 0; n < P_COUNT; ++n) {
        id = (id + dir + P_COUNT) % P_COUNT;
        const param_desc *d = param_get((param_id)id);
        if (d && d->modulatable) return id;
    }
    return id;
}

static void add_route(unsigned source)
{
    for (int s = 0; s < MOD_ROUTES; ++s) {
        if (route_used(s)) continue;
        mod_route r = {1, (uint8_t)(source ? source : SRC_LFO1), P_TIMBRE, 0.25f, 0.0f};
        if (!push_route(s, &r)) { say("WOULD LOOP"); return; }
        ui.route_open = 1;
        ui.route_slot = s;
        ui.route_focus = RF_DEST;
        ui.route_top = 0;
        say("ROUTE ADDED");
        return;
    }
    say("ALL 16 ROUTES USED");
}

static void route_label(char *buf, int slot, int max)
{
    const mod_route *r = route(slot);
    const param_desc *d = param_get((param_id)r->dest);
    int n = 0;
    for (const char *s = mod_source_name((mod_source)r->source); *s && n < max - 1; ) buf[n++] = *s++;
    if (n < max - 1) buf[n++] = '>';
    for (const char *s = d ? model_param_name(selected_model(), (param_id)r->dest) : "?"; *s && n < max - 1; ) buf[n++] = *s++;
    buf[n] = 0;
}

/* ---------- list items ---------- */

static int is_motion(int gen)
{
    if (gen < 4) return (int)param_to_value(LFO_PARAM(gen, P_LFO1_SHAPE), engine_base[LFO_PARAM(gen, P_LFO1_SHAPE)]) == LFO_MOTION;
    return (int)param_to_value(ENV_PARAM(gen - 4, P_ENV1_MODE), engine_base[ENV_PARAM(gen - 4, P_ENV1_MODE)]) == ENV_MODE_MOTION;
}

static char *put_u5(char *q, unsigned v)   /* up to 5 digits, no padding */
{
    char d[5]; int n = 0;
    do { d[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < 5);
    while (n) *q++ = d[--n];
    return q;
}

static int build_items(page_id p, item *out)
{
    int n = 0;
    const param_id *params = 0;
    int count = 0, source = -1, gen = -1, offset = 0;
    if (p == PAGE_MODEL) { params = model_params; count = (int)(sizeof model_params / sizeof *model_params); }
    if (p == PAGE_FLT) { params = flt_params; count = (int)(sizeof flt_params / sizeof *flt_params); }
    if (p == PAGE_CHR) { params = chr_params; count = (int)(sizeof chr_params / sizeof *chr_params); }
    if (p == PAGE_DLY) { params = dly_params; count = (int)(sizeof dly_params / sizeof *dly_params); }
    if (p == PAGE_VRB) { params = vrb_params; count = (int)(sizeof vrb_params / sizeof *vrb_params); }
    if (p == PAGE_DYN) { params = dyn_params; count = (int)(sizeof dyn_params / sizeof *dyn_params); }
    if (p == PAGE_TUNE) {
        for (unsigned i = 0; i < sizeof tune_params / sizeof *tune_params; ++i) out[n++] = (item){ITEM_PARAM, (uint8_t)tune_params[i]};
        return n;
    }
    if (p == PAGE_IO) {
        for (unsigned i = 0; i < sizeof io_out_params / sizeof *io_out_params; ++i) out[n++] = (item){ITEM_PARAM, (uint8_t)io_out_params[i]};
        out[n++] = (item){ITEM_INPUT, (uint8_t)ui.input_sel};
        out[n++] = (item){ITEM_PARAM, (uint8_t)IN_LEVEL(ui.input_sel)};   /* attenuverter first */
        for (unsigned i = 0; i < sizeof input_params / sizeof *input_params; ++i)
            out[n++] = (item){ITEM_PARAM, (uint8_t)IN_PARAM(ui.input_sel, input_params[i])};
        return n;
    }
    if (p == PAGE_SEQ) {
        /* Only what the current MODE and CLOCK use. */
        int mode = (int)param_to_value(P_SEQ_MODE, engine_base[P_SEQ_MODE]);
        int clock = (int)param_to_value(P_SEQ_CLOCK, engine_base[P_SEQ_CLOCK]);
        out[n++] = (item){ITEM_PARAM, P_SEQ_MODE};
        if (!mode) return n;
        if (mode == 1) out[n++] = (item){ITEM_STEPS, 0};
        out[n++] = (item){ITEM_PARAM, P_SEQ_CLOCK};
        if (clock == 0) out[n++] = (item){ITEM_PARAM, P_SEQ_BPM};
        if (clock != 1) out[n++] = (item){ITEM_PARAM, P_SEQ_RATE};
        if (mode == 1) {
            out[n++] = (item){ITEM_PARAM, P_SEQ_LENGTH};
            out[n++] = (item){ITEM_PARAM, P_SEQ_DIRECTION};
        } else {
            out[n++] = (item){ITEM_PARAM, P_ARP_PATTERN};
            out[n++] = (item){ITEM_PARAM, P_ARP_OCTAVES};
            out[n++] = (item){ITEM_PARAM, P_ARP_CHORD};
        }
        out[n++] = (item){ITEM_PARAM, P_SEQ_GATE};
        if (clock == 0) out[n++] = (item){ITEM_PARAM, P_SEQ_SWING};
        return n;
    }
    if (p == PAGE_SYSTEM) {
        out[n++] = (item){ITEM_INFO, INFO_VERSION};
        out[n++] = (item){ITEM_INFO, INFO_CPU};
        out[n++] = (item){ITEM_INFO, INFO_PATCHES};
        out[n++] = (item){ITEM_INFO, INFO_GATE};
        out[n++] = (item){ITEM_SETTING, SETTING_CHANNEL};
        out[n++] = (item){ITEM_SETTING, SETTING_CLOCK_OUT};
        out[n++] = (item){ITEM_SETTING, SETTING_OUTPUT};
        out[n++] = (item){ITEM_SETTING, SETTING_BRIGHTNESS};
        out[n++] = (item){ITEM_SETTING, SETTING_SAVER};
        out[n++] = (item){ITEM_SETTING, SETTING_POPUP};
        out[n++] = (item){ITEM_SETTING, SETTING_SLIDE};
        out[n++] = (item){ITEM_SETTING, SETTING_GATE};
        out[n++] = (item){ITEM_SETTING, SETTING_GATE_IN};
        out[n++] = (item){ITEM_MIDIMAP, 0};
        out[n++] = (item){ITEM_CALIBRATE, 0};
        out[n++] = (item){ITEM_CALIBRATE, 1};
        out[n++] = (item){ITEM_USB, 0};
        out[n++] = (item){ITEM_USB, 1};
        return n;
    }
    if (p == PAGE_SCOPE) return 0;
    if (p == PAGE_LFO) {
        params = lfo_params; count = (int)(sizeof lfo_params / sizeof *lfo_params);
        gen = ui.lfo_sel; offset = 8 * gen; source = SRC_LFO1 + gen;
    }
    if (p == PAGE_ENV) {
        params = env_params; count = (int)(sizeof env_params / sizeof *env_params);
        gen = 4 + ui.env_sel; offset = 8 * ui.env_sel; source = SRC_ENV1 + ui.env_sel;
    }
    if (gen >= 0) out[n++] = (item){ITEM_SELECT, (uint8_t)gen};
    for (int i = 0; i < count; ++i) {
        param_id id = (param_id)(params[i] + offset);
        if (!model_uses_param(selected_model(), id)) continue;
        if (id == P_DLY_TIME && (int)param_to_value(P_DLY_SYNC, engine_base[P_DLY_SYNC]) > 0) continue;   /* SYNC sets it */
        if (p == PAGE_DYN && id != P_DYN_TYPE) {           /* OFF: nothing else; LIMIT: no RATIO / ATTACK */
            int dt = (int)param_to_value(P_DYN_TYPE, engine_base[P_DYN_TYPE]);
            if (!dt || (dt == DYN_LIMIT && (id == P_DYN_RATIO || id == P_DYN_ATTACK))) continue;
        }
        if (id == P_FILTER_SPREAD) {                       /* only FORMANT, COMB and PHASER use it */
            int ft = (int)param_to_value(P_FILTER_TYPE, engine_base[P_FILTER_TYPE]);
            if (ft != FILTER_FORMANT && ft != FILTER_COMB && ft != FILTER_PHASER) continue;
        }
        if ((params[i] == P_LFO1_AXIS || params[i] == P_ENV1_AXIS) && !is_motion(gen)) continue;
        out[n++] = (item){ITEM_PARAM, (uint8_t)id};
    }
    if (gen >= 0 && is_motion(gen)) out[n++] = (item){ITEM_RECORD, (uint8_t)gen};
    if (source >= 0) {
        for (int s = 0; s < MOD_ROUTES; ++s) {
            if (!route_used(s) || route(s)->source != (unsigned)source) continue;
            out[n++] = (item){ITEM_ROUTE, (uint8_t)s};
        }
        out[n++] = (item){ITEM_ADD, (uint8_t)source};
    }
    return n;
}

static int selected_model(void)
{
    int m = (int)param_to_value(P_MODEL, engine_base[P_MODEL]);
    return m < 0 || m >= MODEL_COUNT ? 0 : m;
}

static void set_param(param_id id, float norm)
{
    norm = param_quantise(id, norm);
    engine_base[id] = norm;
    ui.current.sound.base[id] = norm;
    ui.dirty = 1;
    if (id == P_MORPH_TARGET) morph_sync(&ui.current.sound);
}

static void edit_value(param_id id, int steps)
{
    const param_desc *d = param_get(id);
    if (!d || !steps) return;
    float v = engine_base[id];
    const model_desc *md = models[selected_model()];
    if (id >= P_WAVE_A && id <= P_WAVE_D && md->choice_count > 0) {
        int last = md->choice_count - 1, c = (int)param_to_value(id, v);
        c = (c > last ? last : c) + steps;
        set_param(id, param_from_value(id, (float)(c < 0 ? 0 : (c > last ? last : c))));
    } else if (id == P_TIMBRE && md->timbre_count > 1) {   /* named steps */
        int last = md->timbre_count - 1, c = (int)(clampf(v, 0.0f, 1.0f) * (float)last + 0.5f) + steps;
        set_param(id, (float)(c < 0 ? 0 : (c > last ? last : c)) / (float)last);
    } else if (d->curve == CURVE_INT) {
        set_param(id, param_from_value(id, param_to_value(id, v) + (float)steps));
    } else {
        set_param(id, v + (float)steps * (1.0f / 200.0f));
    }
}

/* Enabled routes into id. */
static int route_count(param_id id)
{
    int n = 0;
    for (int r = 0; r < MOD_ROUTES; ++r) n += route(r)->enabled && route_used(r) && route(r)->dest == id;
    return n;
}

static int has_route(param_id id) { return route_count(id) > 0; }

/* A GM program as "NN NAME" (1-based, as on GM charts), up to 12 characters. */
static void program_label(char *buf, int program)
{
    const model_desc *md = models[selected_model()];
    if (program >= md->choice_count) program = md->choice_count - 1;   /* as the model plays it */
    if (program < 0) program = 0;
    const char *name = md->choice_count > 0 ? md->choice_names[program] : "?";
    int n = fmt_int(buf, program + 1, 0);
    buf[n++] = ' ';
    for (int i = 0; name[i] && n < 12; ++i) buf[n++] = name[i];
    buf[n] = 0;
}

static void wave_label(char *buf, param_id id)
{
    program_label(buf, (int)param_to_value(id, engine_base[id]));
}

static int dyn_limit(void) { return (int)param_to_value(P_DYN_TYPE, engine_base[P_DYN_TYPE]) == DYN_LIMIT; }

/* A parameter's name as shown: the model's own names, and names that
   follow a mode (UI_STYLE.md: Words). List rows and the value popup. */
static const char *shown_name(param_id id)
{
    int rtype = (int)param_to_value(P_REVERB_TYPE, engine_base[P_REVERB_TYPE]);
    if (id == P_REVERB_FILTER && rtype == 2) return "FEEDBACK";          /* CLOUDS */
    if (id == P_FILTER_SPREAD && (int)param_to_value(P_FILTER_TYPE, engine_base[P_FILTER_TYPE]) == FILTER_COMB) return "DAMPING";
    if (id == P_DYN_MAKEUP && dyn_limit()) return "CEILING";
    if (id == P_DLY_MOD) {                             /* what MOD does for this delay type */
        static const char *const mods[DLY_TYPES] = {"WOBBLE", "CHORUS", "WOW", "WIDTH", "SWING", "JITTER", "CHANCE", "OCTAVE"};
        return mods[(int)param_to_value(P_DLY_TYPE, engine_base[P_DLY_TYPE]) & 7];
    }
    return model_param_name(selected_model(), id);
}

static void value_text(char *buf, param_id id, float norm)
{
    if (id == P_DYN_MAKEUP && dyn_limit()) {           /* CEILING: 0 .. -24 dB */
        int n = fmt_int(buf, -(int)roundf_fast(param_to_value(id, norm)), 0);
        copy_str(buf + n, " dB", 4);
    } else if (id >= P_WAVE_A && id <= P_WAVE_D) wave_label(buf, id);
    else if (id == P_TIMBRE && models[selected_model()]->timbre_count > 0) {
        const model_desc *md = models[selected_model()];
        int c = (int)(clampf(norm, 0.0f, 1.0f) * (float)(md->timbre_count - 1) + 0.5f);
        copy_str(buf, md->timbre_names[c], 13);
    }
    else if (id == P_MORPH_TARGET) {
        int t = (int)param_to_value(id, norm);
        if (t <= 0) { buf[0] = 'O'; buf[1] = 'F'; buf[2] = 'F'; buf[3] = 0; return; }
        int n = fmt_int(buf, t, 0);
        buf[n++] = ' ';
        for (int i = 0; i < 8 && ui.names[t - 1][i]; ++i) buf[n++] = ui.names[t - 1][i];
        buf[n] = 0;
    } else fmt_param(buf, id, norm);
}

/* ---------- drawing helpers ---------- */

static void page_icon(int x, int y, int page, gfx_ink ink)
{
    for (int r = 0; r < 7; ++r)
        for (int c = 0; c < 7; ++c)
            if (page_icons[page][r][c] == '#') gfx_pixel(x + c, y + r, ink);
}

/* Six dots at the right of the title, one per LED group; the current
   group's is a 3x3 square (1 px clear between them). */
static void group_dots(void)
{
    int g = page_led[ui.page][0];
    for (int k = 0; k < 6; ++k) {
        int x = 111 + k * 3;
        if (k == g) gfx_fill(x - 1, 3, 3, 3, INK_CLEAR);
        else gfx_pixel(x, 4, INK_CLEAR);
    }
}

/* Title bar of a sub-screen: page icon, text, group dots. */
static void draw_title(const char *title)
{
    gfx_fill(0, 0, 128, 9, INK_SET);
    page_icon(2, 1, ui.page, INK_CLEAR);
    int w = gfx_text(&font_body, 12, 8, title, INK_CLEAR);
    if (ui.dirty && title[0] && 12 + w + 8 < 108) gfx_text(&font_body, 12 + w + 3, 8, "*", INK_CLEAR);
    group_dots();
}

/* Title bar of a page: icon, the group's pages as tabs (the current one a
   clear box with dark text), an optional small suffix, group dots. */
static void draw_page_title(const char *suffix)
{
    gfx_fill(0, 0, 128, 9, INK_SET);
    page_icon(2, 1, ui.page, INK_CLEAR);
    int g = page_led[ui.page][0], x = 13;
    char name[8];
    /* Tab names (LFO / ENV with the selected generator). */
    static char names[PAGE_COUNT][8];
    for (int pg = 0; pg < PAGE_COUNT; ++pg) {
        copy_str(names[pg], page_titles[pg], sizeof names[pg]);
        if (pg == PAGE_LFO || pg == PAGE_ENV) {
            int n = 0;
            while (names[pg][n]) ++n;
            names[pg][n++] = ' ';
            names[pg][n++] = (char)('1' + (pg == PAGE_LFO ? ui.lfo_sel : ui.env_sel));
            names[pg][n] = 0;
        }
    }
    /* If the group's tabs would reach the group dots (x 109), the other tabs
       use the small font (the current one stays in the body font), and if
       even that is too wide (six FX tabs) the strip slides so the current
       tab shows whole; tabs cut by either edge are left out. */
    int need = 0;
    for (int pg = 0; pg < PAGE_COUNT; ++pg)
        if (page_led[pg][0] == g) need += gfx_text_width(&font_body, names[pg]) + 5;
    int compact = 13 + need > 106, shift = 0;
    if (compact) {
        int cx = 13;
        for (int pg = 0; pg < PAGE_COUNT; ++pg) {
            if (page_led[pg][0] != g) continue;
            cx += pg == (int)ui.page ? gfx_text_width(&font_body, names[pg]) + 4 : gfx_text_width(&font_small, names[pg]) + 4;
            if (pg == (int)ui.page && cx > 128) shift = cx - 128;
        }
    }
    x -= shift;
    for (int pg = 0; pg < PAGE_COUNT; ++pg) {
        if (page_led[pg][0] != g) continue;
        copy_str(name, names[pg], sizeof name);
        int cur = pg == (int)ui.page, w = gfx_text_width(cur || !compact ? &font_body : &font_small, name);
        if (x < 13 || x + w > 127) { x += w + (compact ? 4 : 5); continue; }
        if (cur) {
            gfx_fill(x - 2, 1, w + 4, 8, INK_CLEAR);
            gfx_text(&font_body, x, 8, name, INK_SET);
        } else {
            gfx_text(compact ? &font_small : &font_body, x, compact ? 7 : 8, name, INK_CLEAR);
        }
        x += w + (compact ? 4 : 5);
    }
    if (suffix) x += gfx_text(&font_small, x + 1, 7, suffix, INK_CLEAR) + 4;
    if (ui.dirty && x + 4 < 108) gfx_text(&font_body, x - 1, 8, "*", INK_CLEAR);
    if (!compact) group_dots();                          /* compact: the LED shows the group */
}

/* One list row: label left, value right; focused rows are highlighted, or
   (while editing) only the value is boxed. */
static void draw_row(int r, const char *label, const char *value, int focused, int editing, int marked)
{
    int y = ROW_Y(r);
    if (focused && !editing) gfx_fill(0, y, 127, 9, INK_SET);
    gfx_ink ink = (focused && !editing) ? INK_CLEAR : INK_SET;
    int w = gfx_text(&font_body, 2, y + 8, label, ink);
    if (marked) gfx_text(&font_small, w + 4, y + 7, "~", ink);
    int vw = gfx_text_width(&font_body, value);
    if (focused && editing) {
        gfx_fill(124 - vw - 4, y, vw + 6, 9, INK_SET);
        gfx_text(&font_body, 124 - vw - 1, y + 8, value, INK_CLEAR);
    } else if (vw) {
        gfx_text(&font_body, 125 - vw, y + 8, value, ink);
    }
}

/* Split "1.20 Hz" / "62%" into number and unit (units only from a known set,
   so menu labels such as "LP 12" stay whole). */
static void split_unit(const char *v, char *num, char *unit)
{
    static const char *const units[] = {"ms", "s", "Hz", "st", "ct", "deg", "oct", "dB"};
    int n = 0;
    while (v[n]) ++n;
    unit[0] = 0;
    copy_str(num, v, FMT_MAX + 8);
    if (n > 1 && v[n - 1] == '%') { num[n - 1] = 0; unit[0] = '%'; unit[1] = 0; return; }
    for (int i = n - 1; i > 0; --i) {
        if (v[i] != ' ') continue;
        for (unsigned k = 0; k < sizeof units / sizeof units[0]; ++k) {
            const char *u = units[k];
            int j = 0;
            while (u[j] && v[i + 1 + j] == u[j]) ++j;
            if (!u[j] && !v[i + 1 + j]) { num[i] = 0; copy_str(unit, u, 8); return; }
        }
        return;
    }
}

/* Continuous parameters get a slider between label and value. */
static int bar_wanted(param_id id)
{
    const param_desc *d = param_get(id);
    if (!d || d->unit == UNIT_ENUM || id == P_MORPH_TARGET || (id >= P_WAVE_A && id <= P_WAVE_D)) return 0;
    return 1;
}

/* Slider from x0 to x1 at row middle: dotted track, solid fill (from the
   centre for bipolar ranges), a 5 px tick at the modulated value. */
static void draw_slider(int x0, int x1, int y, param_id id, float norm, float mod, gfx_ink ink)
{
    const param_desc *d = param_get(id);
    int w = x1 - x0;
    for (int x = x0; x <= x1; x += 2) gfx_pixel(x, y, ink);
    int pos = x0 + (int)(clampf(norm, 0.0f, 1.0f) * (float)w + 0.5f);
    if (d && d->min < 0.0f) {
        int c = x0 + w / 2;
        gfx_hline(pos < c ? pos : c, y, (pos < c ? c - pos : pos - c) + 1, ink);
        gfx_vline(c, y - 1, 3, ink);
    } else {
        gfx_hline(x0, y, pos - x0 + 1, ink);
    }
    if (mod >= 0.0f) gfx_vline(x0 + (int)(clampf(mod, 0.0f, 1.0f) * (float)w + 0.5f), y - 2, 5, ink);
}

/* Parameter row: label, slider (at least 4 px clear of both texts), value
   with its unit in the small font. mod < 0: no modulation tick. */
static void draw_param_row(int r, param_id id, const char *label, const char *value, int focused, int editing,
                           int marked, float norm, float mod)
{
    int y = ROW_Y(r), inv = focused && !editing;
    if (inv) gfx_fill(0, y, 127, 9, INK_SET);
    gfx_ink ink = inv ? INK_CLEAR : INK_SET;
    int lx = 2 + gfx_text(&font_body, 2, y + 8, label, ink);
    if (marked) {                                /* ~, or ~2 when several sources drive it */
        char m[3] = {'~', marked > 1 ? (char)('0' + (marked > 9 ? 9 : marked)) : 0, 0};
        lx += 2 + gfx_text(&font_small, lx + 2, y + 7, m, ink);
    }
    char num[FMT_MAX + 8], unit[8];
    split_unit(value, num, unit);
    int nw = gfx_text_width(&font_body, num), uw = unit[0] ? gfx_text_width(&font_small, unit) + 1 : 0;
    int vx = 125 - nw - uw;
    if (focused && editing) {
        gfx_fill(vx - 3, y, nw + uw + 5, 9, INK_SET);
        gfx_text(&font_body, vx, y + 8, num, INK_CLEAR);
        if (unit[0]) gfx_text(&font_small, 125 - uw + 1, y + 8, unit, INK_CLEAR);
    } else {
        gfx_text(&font_body, vx, y + 8, num, ink);
        if (unit[0]) gfx_text(&font_small, 125 - uw + 1, y + 8, unit, ink);
    }
    if (bar_wanted(id)) {
        int x1 = vx - (focused && editing ? 8 : 5), x0 = lx + 5;
        if (x0 < x1 - 40) x0 = x1 - 40;
        if (x1 - x0 >= 10) draw_slider(x0, x1, y + 4, id, norm, mod, ink);
    }
}

static void scroll(int *focus, int *top, int count)
{
    if (*focus >= count) *focus = count ? count - 1 : 0;
    if (*focus < *top) *top = *focus;
    if (*focus >= *top + ROWS) *top = *focus - ROWS + 1;
    if (count > ROWS) {
        int span = ROWS * 9, h = span * ROWS / count, y = list_y0 + span * *top / count;
        gfx_vline(127, y, h, INK_SET);
    }
}

static float atanf_approx(float x)
{
    float a = x < 0.0f ? -x : x, r = a > 1.0f ? 1.0f / a : a;
    float t = r * (0.9998660f + r * r * (-0.3302995f + r * r * (0.1801410f + r * r * (-0.0851330f + r * r * 0.0208351f))));
    t = a > 1.0f ? 1.5707963f - t : t;
    return x < 0.0f ? -t : t;
}

/* FLT: the filter's response, 20 Hz - 20 kHz (log), +15 to -30 dB, with the
   live (modulated) cutoff, resonance and spread; dotted line at the cutoff. */
static void draw_filter_graph(const engine_status *st)
{
    int type = (int)param_to_value(P_FILTER_TYPE, engine_base[P_FILTER_TYPE]);
    float fc = param_to_value(P_FILTER_CUTOFF, clampf(engine_base[P_FILTER_CUTOFF] + st->dest[P_FILTER_CUTOFF], 0.0f, 1.0f));
    float res = param_to_value(P_FILTER_RES, clampf(engine_base[P_FILTER_RES] + st->dest[P_FILTER_RES], 0.0f, 1.0f)) * 0.01f;
    float sp = param_to_value(P_FILTER_SPREAD, clampf(engine_base[P_FILTER_SPREAD] + st->dest[P_FILTER_SPREAD], 0.0f, 1.0f)) * 0.01f;
    const int top = 11, bottom = 27;
    if (type == FILTER_OFF) {
        gfx_dotted_hline(0, 19, 128, 2);
        gfx_text(&font_small, 58, 16, "OFF", INK_SET);
        return;
    }
    static const float ratio[3] = {1.0f, 1.9f, 3.6f};
    int prev = 0;
    for (int x = 0; x < 128; ++x) {
        float f = 20.0f * exp2f_fast((float)x * (9.966f / 127.0f)), q = f / fc, mag2;
        if (type == FILTER_LADDER) {
            float k = 4.0f * res, re = (1.0f - q * q) * (1.0f - q * q) - 4.0f * q * q + k, im = 4.0f * q * (1.0f - q * q);
            mag2 = (1.0f + 0.5f * k) * (1.0f + 0.5f * k) / (re * re + im * im);
        } else if (type == FILTER_FORMANT) {
            float k = 1.4f - 1.32f * res, sum = 0.0f;
            static const float gain[3] = {1.0f, 0.7f, 0.45f};
            for (int n = 0; n < 3; ++n) {
                float r = f / (fc * exp2f_fast(2.0f * sp * log2f_fast(ratio[n])));
                sum += gain[n] * 1.2f * k * (r * k) / (exp2f_fast(0.5f * log2f_fast((1.0f - r * r) * (1.0f - r * r) + r * r * k * k)));
            }
            mag2 = sum * sum;
        } else if (type == FILTER_COMB) {
            float fb = 0.98f * res, c = sin2pi(q + 0.25f);
            mag2 = 0.25f / (1.0f + fb * fb - 2.0f * fb * c);
        } else if (type == FILTER_PHASER) {
            float ph = 0.0f;
            for (int n = 0; n < 6; ++n) ph += -2.0f * atanf_approx(f / (fc * exp2f_fast(sp * 2.0f * ((float)n - 2.5f) / 2.5f)));
            float c = sin2pi(ph * (0.5f / 6.2831853f) + 0.25f);
            mag2 = c * c;
        } else {
            float k = 2.0f - 2.0f * res, d = (1.0f - q * q) * (1.0f - q * q) + q * q * k * k;
            float n2 = type == FILTER_LP12 ? 1.0f : type == FILTER_HP ? q * q * q * q : type == FILTER_BP ? q * q : (1.0f - q * q) * (1.0f - q * q);
            mag2 = n2 / (d > 1e-9f ? d : 1e-9f);
        }
        float db = 10.0f * 0.30103f * log2f_fast(mag2 + 1e-9f);
        int y = top + (int)((15.0f - clampf(db, -30.0f, 15.0f)) * ((float)(bottom - top) / 45.0f) + 0.5f);
        if (x && (y - prev > 1 || prev - y > 1)) gfx_vline(x, y < prev ? y : prev, (y < prev ? prev - y : y - prev) + 1, INK_SET);
        else gfx_pixel(x, y, INK_SET);
        prev = y;
    }
    int xc = (int)(log2f_fast(fc / 20.0f) * (127.0f / 9.966f));
    for (int y = top; y <= bottom; y += 2) gfx_pixel(xc, y, INK_SET);
}

/* VRB: early reflections, then a hatched tail as long as REV TIME. */
static void draw_reverb_graph(const engine_status *st)
{
    float amount = clampf(engine_base[P_REVERB_AMOUNT] + st->dest[P_REVERB_AMOUNT], 0.0f, 1.0f);
    float time = clampf(engine_base[P_REVERB_TIME] + st->dest[P_REVERB_TIME], 0.0f, 1.0f);
    float diff = clampf(engine_base[P_REVERB_DIFFUSION] + st->dest[P_REVERB_DIFFUSION], 0.0f, 1.0f);
    gfx_hline(0, 27, 128, INK_SET);
    if (amount <= 0.0f) { gfx_text(&font_small, 58, 22, "OFF", INK_SET); return; }
    int count = 3 + (int)(diff * 5.0f), h = 4 + (int)(amount * 12.0f);
    for (int k = 0; k < count; ++k) gfx_vline(3 + k * 4, 27 - (h - k * h / (count + 1)), h - k * h / (count + 1), INK_SET);
    int x0 = 5 + count * 4, span = 16 + (int)(time * 100.0f), prev = 27 - h;
    for (int x = x0; x < 128 && x < x0 + span; ++x) {
        float a = exp2f_fast(-6.0f * (float)(x - x0) / (float)span);
        int y = 27 - (int)(a * (float)h);
        if (y - prev > 1) gfx_vline(x, prev, y - prev + 1, INK_SET); else gfx_pixel(x, y, INK_SET);
        if (((x - x0) % 3) == 0) gfx_vline(x, y, 27 - y, INK_SET);
        prev = y;
    }
}

/* SEQ (mode SEQ): the 16 steps as bars by note (outlined = tie, dot = off,
   beyond LENGTH = baseline only); the playing step on an inverted column. */
static void draw_seq_graph(const engine_status *st)
{
    int length = (int)param_to_value(P_SEQ_LENGTH, engine_base[P_SEQ_LENGTH]);
    for (int i = 0; i < SEQ_STEPS; ++i) {
        int x = i * 8, note = ui.current.sound.seq_note[i], playing = st->seq_step == i;
        unsigned f = ui.current.sound.seq_flags[i];
        if (playing) gfx_fill(x, 10, 8, 18, INK_SET);
        gfx_ink ink = playing ? INK_CLEAR : INK_SET;
        if (i >= length) { gfx_hline(x + 2, 26, 4, ink); continue; }
        if (!(f & SEQ_ON)) { gfx_pixel(x + 3, 25, ink); gfx_pixel(x + 4, 25, ink); continue; }
        int h = 2 + (note + 24) * 13 / 48, y = 26 - h + 1;
        if (f & SEQ_TIE) gfx_rect(x + 2, y, 5, h, ink); else gfx_fill(x + 2, y, 5, h, ink);
    }
}

/* DLY: the dry hit and its repeats over about a second (feedback sets how
   they fall; MULTITAP shows its four taps, PING-PONG alternates up / down). */
static void draw_delay_graph(const engine_status *st)
{
    int type = (int)param_to_value(P_DLY_TYPE, engine_base[P_DLY_TYPE]);
    float mix = clampf(engine_base[P_DLY_MIX] + st->dest[P_DLY_MIX], 0.0f, 1.0f);
    float fb = clampf(engine_base[P_DLY_FEEDBACK] + st->dest[P_DLY_FEEDBACK], 0.0f, 1.0f);
    int sync = (int)param_to_value(P_DLY_SYNC, engine_base[P_DLY_SYNC]);
    static const float beats[13] = {0.0f, 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.375f, 0.5f,
                                    2.0f / 3.0f, 0.75f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f};
    float t = sync > 0 ? beats[sync] * 60.0f / param_to_value(P_SEQ_BPM, engine_base[P_SEQ_BPM])
                       : param_to_value(P_DLY_TIME, clampf(engine_base[P_DLY_TIME] + st->dest[P_DLY_TIME], 0.0f, 1.0f));
    gfx_hline(0, 27, 128, INK_SET);
    gfx_vline(2, 11, 16, INK_SET);                         /* the dry hit */
    if (mix <= 0.0f) { gfx_text(&font_small, 58, 22, "OFF", INK_SET); return; }
    float px = 120.0f / 1.5f;                              /* 1.5 s across */
    if (type == DLY_MULTITAP) {
        static const float pos[4] = {0.25f, 0.5f, 0.75f, 1.0f};
        for (int r = 0; r < 4; ++r) {
            float level = 1.0f;
            for (int k = 0; k < 3; ++k, level *= fb) {
                for (int n = 0; n < 4; ++n) {
                    int x = 2 + (int)((float)k * t * px + pos[n] * t * px);
                    int h = (int)(14.0f * level * (0.6f + 0.1f * (float)n));
                    if (x < 128 && h > 0) gfx_vline(x, 27 - h, h, INK_SET);
                }
            }
            break;
        }
        return;
    }
    float level = 0.85f;
    for (int k = 1; k < 40 && level > 0.04f; ++k, level *= fb) {
        int x = 2 + (int)((float)k * t * px);
        if (x >= 128) break;
        int h = (int)(15.0f * level + 0.5f);
        if (type == DLY_PINGPONG && (k & 1)) { gfx_vline(x, 27 - h, h, INK_SET); gfx_pixel(x, 11, INK_SET); }
        else if (type == DLY_REVERSE) gfx_line(x - 4, 26, x, 27 - h, INK_SET);   /* reversed swell */
        else gfx_vline(x, 27 - h, h, INK_SET);
    }
}

/* DYN: the transfer curve (input -48..0 dB across, output up), and the gain
   reduction now as a bar from the top at the right. */
static void draw_dyn_graph(const engine_status *st)
{
    int type = (int)param_to_value(P_DYN_TYPE, engine_base[P_DYN_TYPE]);
    gfx_hline(0, 27, 128, INK_SET);
    if (!type) { gfx_text(&font_small, 58, 22, "OFF", INK_SET); return; }
    float v[6];
    for (int k = 1; k < 6; ++k) {
        param_id id = (param_id)(P_DYN_TYPE + k);
        v[k] = param_to_value(id, clampf(engine_base[id] + st->dest[id], 0.0f, 1.0f));
    }
    int lim = type == DYN_LIMIT;
    float slope = lim ? 1.0f : 1.0f - 1.0f / v[2];
    /* LIMIT: input raised by CEILING - THRESHOLD, then held at the ceiling. */
    float pre = lim ? -v[5] - v[1] : 0.0f, knee = lim ? -v[5] : v[1], post = lim ? 0.0f : v[5];
    int prev = -1;
    for (int x = 0; x < 118; ++x) {
        float in = -48.0f + 48.0f * (float)x / 117.0f + pre, over = in - knee;
        float out = (over > 0.0f ? in - slope * over : in) + post;
        int y = 27 - (int)((out + 48.0f) * (16.0f / 48.0f) + 0.5f);
        y = y < 11 ? 11 : (y > 26 ? 26 : y);
        if (prev >= 0 && (y < prev - 1 || y > prev + 1)) gfx_vline(x, y < prev ? y : prev, (y < prev ? prev - y : y - prev) + 1, INK_SET);
        else gfx_pixel(x, y, INK_SET);
        prev = y;
    }
    int gr = (int)(-st->dyn_reduction_db * (16.0f / 24.0f) + 0.5f);   /* 24 dB full */
    gfx_rect(121, 10, 7, 17, INK_SET);
    if (gr > 0) gfx_fill(123, 11, 3, gr > 15 ? 15 : gr, INK_SET);
}

static void draw_list(void)
{
    static engine_status st;
    engine_get_status(&st);
    int seq_steps = ui.page == PAGE_SEQ && (int)param_to_value(P_SEQ_MODE, engine_base[P_SEQ_MODE]) == 1;
    if (ui.page == PAGE_LFO || ui.page == PAGE_ENV || ui.page == PAGE_FLT || ui.page == PAGE_VRB || ui.page == PAGE_DLY ||
        ui.page == PAGE_DYN || seq_steps) {
        list_rows = 4;
        list_y0 = 29;
        if (ui.page == PAGE_FLT) draw_filter_graph(&st);
        else if (ui.page == PAGE_VRB) draw_reverb_graph(&st);
        else if (ui.page == PAGE_DLY) draw_delay_graph(&st);
        else if (ui.page == PAGE_DYN) draw_dyn_graph(&st);
        else if (seq_steps) draw_seq_graph(&st);
        else draw_generator_graph();
    }
    item items[40];
    int count = build_items(ui.page, items);
    int *focus = &ui.focus[ui.page], *top = &ui.top[ui.page];
    if (ui.page == PAGE_MOD && ui.filter != FILTER_NONE) draw_title(ui.filter == FILTER_X ? "X ROUTES" : "Y ROUTES");
    else draw_page_title(0);
    scroll(focus, top, count);
    char label[24], value[FMT_MAX + 8];
    for (int r = 0; r < ROWS && *top + r < count; ++r) {
        int i = *top + r, focused = i == *focus;
        item it = items[i];
        if (it.kind == ITEM_PARAM) {
            param_id id = (param_id)it.arg;
            const param_desc *d = param_get(id);
            float norm = (id == P_MODEL && ui.editing && focused) ? ui.model_candidate : engine_base[id];
            value_text(value, id, norm);
            const char *name = shown_name(id);
            int rtype = (int)param_to_value(P_REVERB_TYPE, engine_base[P_REVERB_TYPE]);
            if (id == P_REVERB_TIME && rtype == 3 && norm >= 0.95f) copy_str(value, "FREEZE", sizeof value);   /* ELEMENTS */
            int routed = d->modulatable ? route_count(id) : 0, flip = id == P_DYN_MAKEUP && dyn_limit();   /* CEILING: full = 0 dB */
            float mod = clampf(norm + st.dest[id], 0.0f, 1.0f);
            draw_param_row(r, id, name, value, focused, focused && ui.editing, routed, flip ? 1.0f - norm : norm,
                           routed ? (flip ? 1.0f - mod : mod) : -1.0f);
        } else if (it.kind == ITEM_ROUTE) {
            const mod_route *rt = route(it.arg);
            if (ui.page == PAGE_MOD) route_label(label, it.arg, 15);
            else { copy_str(label, "> ", sizeof label); copy_str(label + 2, model_param_name(selected_model(), (param_id)rt->dest), sizeof label - 2); }
            if (rt->enabled) fmt_depth(value, (param_id)rt->dest, rt->depth);
            else copy_str(value, "OFF", sizeof value);
            draw_row(r, label, value, focused, 0, 0);
        } else if (it.kind == ITEM_SELECT) {
            copy_str(label, it.arg < 4 ? "LFO" : "ENV", sizeof label);
            value[0] = (char)('1' + (it.arg & 3));
            value[1] = 0;
            draw_row(r, label, value, focused, focused && ui.editing, 0);
        } else if (it.kind == ITEM_INPUT) {
            draw_row(r, "INPUT", input_names[it.arg % INPUT_COUNT], focused, focused && ui.editing, 0);
        } else if (it.kind == ITEM_CALIBRATE) {
            draw_row(r, it.arg ? "CALIBRATE X/Y OUT" : "CALIBRATE V/OCT", ">", focused, 0, 0);
        } else if (it.kind == ITEM_USB) {
            /* Read-only USB diagnostics: bus resets, setup requests, MIDI
               packets in / out (each wraps at 1000). */
            /* Row 2: IN recoveries (T resends, L missed completions, C self
               reconnects). */
            const uint32_t v[4] = {usb_midi_resets, usb_midi_setups, usb_midi_rx_packets, usb_midi_tx_packets};
            const uint32_t w[4] = {usb_midi_tx_recoveries, usb_midi_tx_lost_irqs, usb_midi_reconnects, 0};
            const char tag[4] = {'R', 'S', 'I', 'O'}, tag2[3] = {'T', 'L', 'C'};
            char *q = label;
            *q++ = 'U'; *q++ = 'S'; *q++ = 'B';
            if (it.arg == 0) for (int k = 0; k < 4; ++k) { *q++ = ' '; *q++ = tag[k]; q = put_u5(q, v[k] % 1000u); }
            else for (int k = 0; k < 3; ++k) { *q++ = ' '; *q++ = tag2[k]; q = put_u5(q, w[k] % 1000u); }
            *q = 0;
            draw_row(r, label, "", focused, 0, 0);
        } else if (it.kind == ITEM_STEPS) {
            draw_row(r, "EDIT STEPS", ">", focused, 0, 0);
        } else if (it.kind == ITEM_INFO) {
            static engine_status st;
            int n2 = 0;
            if (it.arg == INFO_VERSION) copy_str(value, VICTOR_CFW_VERSION, sizeof value);
            else if (it.arg == INFO_CPU) {
                engine_get_status(&st);
                n2 = fmt_int(value, (int)(st.load_permille + 5) / 10, 0);
                value[n2++] = '%'; value[n2++] = ' '; value[n2++] = 'P'; value[n2++] = 'K'; value[n2++] = ' ';
                n2 += fmt_int(value + n2, (int)(st.peak_permille + 5) / 10, 0);
                value[n2++] = '%'; value[n2] = 0;
            } else if (it.arg == INFO_GATE) {
                /* GATE IN diagnostics: raw input level, the state the engine
                   reads, and whether a cable is detected. */
                engine_get_status(&st);
                int raw = 100 - (int)((float)analog_scan_adc1(ANALOG_GATE_IN) * (100.0f / 65535.0f) + 0.5f);   /* inverted, as the engine reads it */
                n2 = fmt_int(value, raw, 0);
                copy_str(value + n2, st.gate_patched ? (raw > 60 ? "% HI" : raw < 40 ? "% LO" : "% --") : "% NC", sizeof value - n2);
            } else {
                int used = 0;
                for (int k = 0; k < PATCH_SLOTS; ++k) used += ui.valid[k] != 0;
                n2 = fmt_int(value, used, 0);
                copy_str(value + n2, "/64 USED", sizeof value - n2);
            }
            draw_row(r, it.arg == INFO_VERSION ? "VERSION" : it.arg == INFO_CPU ? "CPU" : it.arg == INFO_GATE ? "GATE IN" : "PATCHES",
                     value, focused, 0, 0);
        } else if (it.kind == ITEM_SETTING) {
            if (it.arg == SETTING_CHANNEL) {
                int c = settings_midi_channel();
                if (c) { int n2 = fmt_int(value, c, 0); value[n2] = 0; } else copy_str(value, "OMNI", sizeof value);
            } else if (it.arg == SETTING_CLOCK_OUT) copy_str(value, settings_clock_out() ? "ON" : "OFF", sizeof value);
            else if (it.arg == SETTING_OUTPUT) {
                static const char *const modes[OUTPUT_MODE_COUNT] = {"MAIN", "L+R", "MAIN FX", "AUX FX"};
                copy_str(value, modes[settings_output_mode()], sizeof value);
            } else if (it.arg == SETTING_BRIGHTNESS) {
                int n2 = fmt_int(value, settings_brightness(), 0);
                value[n2++] = '%'; value[n2] = 0;
            } else {
                if (it.arg == SETTING_SAVER) {
                    unsigned sec = settings_saver_seconds();
                    if (!sec) copy_str(value, "OFF", sizeof value);
                    else { int n2 = fmt_int(value, (int)(sec < 60u ? sec : sec / 60u), 0); copy_str(value + n2, sec < 60u ? " s" : " min", sizeof value - n2); }
                } else if (it.arg == SETTING_GATE) {
                    static const char *const modes[LEVEL_ENV_MODES] = {"AUTO", "ENVELOPE", "IGNORE"};
                    copy_str(value, modes[settings_level_env()], sizeof value);
                } else if (it.arg == SETTING_GATE_IN) {
                    copy_str(value, settings_gate_mode() == GATE_MODE_TRIGGER ? "TRIGGER" : "GATE", sizeof value);
                }
                else copy_str(value, (it.arg == SETTING_POPUP ? settings_popup() : settings_slide()) ? "ON" : "OFF", sizeof value);
            }
            static const char *const names[9] = {"MIDI CHANNEL", "MIDI CLOCK OUT", "OUTPUT", "BRIGHTNESS", "SCREEN SAVER",
                                                 "VALUE POPUP", "PAGE SLIDE", "LEVEL ENV", "GATE IN"};
            draw_row(r, names[it.arg], value, focused, focused && ui.editing, 0);
        } else if (it.kind == ITEM_MIDIMAP) {
            unsigned cc; int prm, k = 0;
            while (midi_map_entry((unsigned)k, &cc, &prm)) ++k;
            int n2 = fmt_int(value, k, 0);
            copy_str(value + n2, " CC >", sizeof value - n2);
            draw_row(r, "MIDI MAP", value, focused, 0, 0);
        } else if (it.kind == ITEM_RECORD) {
            const motion_rec *m = &ui.current.sound.motion[it.arg];
            if (m->duration_ms) { int n2 = fmt_fixed(value, (float)m->duration_ms * 0.001f, 1, 0); value[n2++] = ' '; value[n2++] = 's'; value[n2] = 0; }
            else copy_str(value, "EMPTY", sizeof value);
            draw_row(r, "RECORD MOTION", value, focused, 0, 0);
        } else {
            draw_row(r, "+ ADD ROUTE", "", focused, 0, 0);
        }
    }
    if (!count) gfx_text(&font_body, 2, 30, "NO ROUTES", INK_SET);
}

static void route_field_value(char *buf, route_field f)
{
    const mod_route *r = route(ui.route_slot);
    switch (f) {
    case RF_SOURCE: copy_str(buf, mod_source_name((mod_source)r->source), FMT_MAX); break;
    case RF_DEST: copy_str(buf, param_get((param_id)r->dest) ? model_param_name(selected_model(), (param_id)r->dest) : "?", FMT_MAX); break;
    case RF_DEPTH: fmt_depth(buf, (param_id)r->dest, r->depth); break;
    case RF_OFFSET: fmt_depth(buf, (param_id)r->dest, r->offset); break;
    default: copy_str(buf, r->enabled ? "ON" : "OFF", FMT_MAX); break;
    }
}

static void draw_route_editor(void)
{
    char title[16] = "ROUTE ";
    fmt_int(title + 6, ui.route_slot + 1, 0);
    draw_title(title);
    char value[FMT_MAX + 8];
    scroll(&ui.route_focus, &ui.route_top, RF_COUNT);
    for (int r = 0; r < ROWS && ui.route_top + r < RF_COUNT; ++r) {
        int f = ui.route_top + r;
        route_field_value(value, (route_field)f);
        draw_row(r, route_field_names[f], value, f == ui.route_focus, f == ui.route_focus && ui.editing, 0);
    }
    /* Live source activity under the fields. */
    const mod_route *rt = route(ui.route_slot);
    static engine_status st;
    engine_get_status(&st);
    float s = st.source[rt->source];
    gfx_text(&font_small, 2, 63, "SOURCE", INK_SET);
    gfx_bar_bipolar(30, 58, 60, 5, clampf(s, -1.0f, 1.0f));
}

static int step(int value, int raw, int lo, int hi);

/* ---------- MOD grid: sources (rows) x destinations (columns) ---------- */

static const uint8_t grid_sources[] = {
    SRC_JOY_X, SRC_JOY_Y, SRC_X_IN, SRC_Y_IN, SRC_FM_IN, SRC_FM_KNOB, SRC_GATE,
    SRC_LFO1, SRC_LFO2, SRC_LFO3, SRC_LFO4, SRC_ENV1, SRC_ENV2, SRC_ENV3, SRC_ENV4, SRC_SEQ,
};
#define GRID_SOURCES ((int)(sizeof grid_sources / sizeof grid_sources[0]))
#define GRID_ROWS 5
#define GRID_COLS 14
#define GRID_X0 30
#define GRID_Y0 11

static uint8_t grid_dests[P_COUNT];
static int grid_dest_count;

/* Grid columns in signal order (FX early): the sound
   parameters, FILTER -> CHORUS -> REVERB, MORPH and SEQ, X/Y OUT CV, then
   the LFO and ENV settings. Any other modulatable parameter follows. */
static void grid_init(void)
{
    static const uint8_t order[][2] = {   /* id ranges, inclusive */
        {P_MODEL, P_WAVE_D}, {P_WAVE_A_COARSE, P_WAVE_D_FINE}, {P_FILTER_TYPE, P_FILTER_INPUT}, {P_CHORUS_MIX, P_CHORUS_DEPTH}, {P_DLY_TYPE, P_DLY_MOD},
        {P_REVERB_TYPE, P_REVERB_FILTER}, {P_DYN_TYPE, P_DYN_MAKEUP}, {P_VOLUME, P_VOLUME},
        {P_MORPH, P_MORPH}, {P_SEQ_MODE, P_ARP_CHORD}, {P_X_OUT_MODE, P_Y_OUT_CV},
        {P_LFO1_RATE, P_ENV1_MODE + 31},
    };
    static uint8_t seen[P_COUNT];
    grid_dest_count = 0;
    for (unsigned g = 0; g <= sizeof order / sizeof order[0]; ++g) {
        int lo = g < sizeof order / sizeof order[0] ? order[g][0] : 0, hi = g < sizeof order / sizeof order[0] ? order[g][1] : P_COUNT - 1;
        for (int id = lo; id <= hi; ++id) {
            const param_desc *d = param_get((param_id)id);
            if (d && d->modulatable && !seen[id]) { seen[id] = 1; grid_dests[grid_dest_count++] = (uint8_t)id; }
        }
    }
}

static int find_route(unsigned src, unsigned dst)
{
    for (int s = 0; s < MOD_ROUTES; ++s)
        if (route_used(s) && route(s)->source == src && route(s)->dest == dst) return s;
    return -1;
}

static int free_route(void)
{
    for (int s = 0; s < MOD_ROUTES; ++s) if (!route_used(s)) return s;
    return -1;
}

/* Destination groups: 0 sound, 1 LFOs, 2 envelopes, 3 FX / SEQ / MORPH. */
static int dest_group(int id)
{
    if (id >= P_LFO1_RATE && id < P_ENV1_MODE) return 1;
    if (id >= P_ENV1_MODE && id < P_KNOB_RANGE) return 2;
    return id >= P_CHORUS_MIX ? 3 : 0;
}

static void grid_scroll(void)
{
    if (ui.grid_row < ui.grid_top) ui.grid_top = ui.grid_row;
    if (ui.grid_row >= ui.grid_top + GRID_ROWS) ui.grid_top = ui.grid_row - GRID_ROWS + 1;
    if (ui.grid_col < ui.grid_left) ui.grid_left = ui.grid_col;
    if (ui.grid_col >= ui.grid_left + GRID_COLS) ui.grid_left = ui.grid_col - GRID_COLS + 1;
}

/* Full destination names: "LFO 2 RATE", "ENV 1 ATTACK", else the parameter name. */
static void dest_name(char *buf, int id, unsigned max)
{
    const param_desc *d = param_get((param_id)id);
    int g = dest_group(id), n = 0;
    if (g == 1 || g == 2) {
        int idx = (id - (g == 1 ? P_LFO1_RATE : P_ENV1_MODE)) / 8 + 1;
        const char *pre = g == 1 ? "LFO " : "ENV ";
        while (*pre) buf[n++] = *pre++;
        buf[n++] = (char)('0' + idx);
        buf[n++] = ' ';
    }
    for (const char *p = d ? model_param_name(selected_model(), (param_id)id) : "?"; *p && n < (int)max - 1; ) buf[n++] = *p++;
    buf[n] = 0;
}

static void draw_grid(void)
{
    draw_page_title(0);
    grid_scroll();
    for (int r = 0; r < GRID_ROWS && ui.grid_top + r < GRID_SOURCES; ++r) {
        int row = ui.grid_top + r, y = GRID_Y0 + r * 7;
        unsigned src = grid_sources[row];
        gfx_text(&font_small, 1, y + 6, mod_source_name((mod_source)src), INK_SET);
        for (int c = 0; c < GRID_COLS && ui.grid_left + c < grid_dest_count; ++c) {
            int col = ui.grid_left + c, x = GRID_X0 + c * 7, dst = grid_dests[col];
            if (r == 0 && col > 0 && dest_group(dst) != dest_group(grid_dests[col - 1]))
                for (int yy = GRID_Y0; yy < GRID_Y0 + GRID_ROWS * 7 - 1; yy += 2) gfx_pixel(x - 1, yy, INK_SET);
            gfx_rect(x, y, 6, 6, INK_SET);
            int slot = find_route(src, (unsigned)dst);
            if (slot >= 0) {
                const mod_route *rt = route(slot);
                float a = rt->depth < 0 ? -rt->depth : rt->depth;
                int h = (int)(a * 4.0f + 0.5f);
                if (h < 1 && a > 0.0f) h = 1;
                if (!rt->enabled) gfx_pixel(x + 2, y + 2, INK_SET);          /* disabled: dot */
                else if (rt->depth >= 0) gfx_fill(x + 1, y + 5 - h, 4, h, INK_SET);
                else gfx_fill(x + 1, y + 1, 4, h, INK_SET);
            }
            if (row == ui.grid_row && col == ui.grid_col) gfx_rect(x - 1, y - 1, 8, 8, INK_SET);
        }
    }
    if (ui.grid_left > 0) gfx_text(&font_small, GRID_X0 - 5, GRID_Y0 + 20, "<", INK_SET);
    if (ui.grid_left + GRID_COLS < grid_dest_count) gfx_pixel(127, GRID_Y0 + 17, INK_SET);
    gfx_hline(0, 47, 128, INK_SET);
    unsigned src = grid_sources[ui.grid_row];
    int dst = grid_dests[ui.grid_col], slot = find_route(src, (unsigned)dst);
    char line[28], value[FMT_MAX];
    copy_str(line, mod_source_name((mod_source)src), sizeof line);
    int n = 0;
    while (line[n]) ++n;
    line[n++] = ' '; line[n++] = '>'; line[n] = 0;
    gfx_text(&font_body, 2, 56, line, INK_SET);
    dest_name(line, dst, sizeof line);
    gfx_text(&font_body, 2, 64, line, INK_SET);
    if (slot >= 0) {
        if (route(slot)->enabled) fmt_depth(value, (param_id)dst, route(slot)->depth);
        else copy_str(value, "OFF", sizeof value);
    } else copy_str(value, "-", sizeof value);
    gfx_text_right(&font_body, 125, 56, value, INK_SET);
}

static void grid_set_depth(float depth)
{
    unsigned src = grid_sources[ui.grid_row];
    int dst = grid_dests[ui.grid_col], slot = find_route(src, (unsigned)dst);
    float offset = slot >= 0 ? route(slot)->offset : 0.0f;
    if (slot < 0) {
        if (depth == 0.0f) return;
        slot = free_route();
        if (slot < 0) { say("ALL 16 ROUTES USED"); return; }
    }
    mod_route r = {1, (uint8_t)src, (uint8_t)dst, clampf(depth, -1.0f, 1.0f), offset};
    if (!push_route(slot, &r)) say("WOULD LOOP");
}

static void grid_delete_if_zero(void)
{
    int slot = find_route(grid_sources[ui.grid_row], grid_dests[ui.grid_col]);
    if (slot >= 0 && route(slot)->depth == 0.0f && route(slot)->offset == 0.0f) {
        mod_route empty = {0};
        push_route(slot, &empty);
    }
}

static void handle_grid(const control_events *e)
{
    /* Hold X/MOD + Y/MOD: the joystick points at the cell (fast selection;
       the sound keeps the stick's last position, see ui_app_handle) and
       DATA sets that cell's depth. */
    int both = e->held[BTN_XMOD] && e->held[BTN_YMOD];
    if (both) {
        float jx, jy;
        engine_joystick_raw(&jx, &jy);
        float fx = clampf(0.5f * (jx / 0.9f + 1.0f), 0.0f, 1.0f);   /* full scale a little inside the edges */
        float fy = clampf(0.5f * (1.0f - jy / 0.9f), 0.0f, 1.0f);  /* up = first row */
        ui.grid_col = (int)(fx * (float)(grid_dest_count - 1) + 0.5f);
        ui.grid_row = (int)(fy * (float)(GRID_SOURCES - 1) + 0.5f);
    }
    /* Hold X/MOD + DATA = x axis (destinations), hold Y/MOD +
       DATA = y axis (sources), DATA alone = depth of the focused cell. The
       holds are chords, so they cause no page change. */
    if (!both && e->held[BTN_XMOD] && e->encoder)
        ui.grid_col = (int)clampf((float)(ui.grid_col + e->encoder), 0.0f, (float)(grid_dest_count - 1));
    else if (!both && e->held[BTN_YMOD] && e->encoder_raw)
        ui.grid_row = step(ui.grid_row, e->encoder_raw, 0, GRID_SOURCES - 1);
    else if (e->encoder) {
        int slot = find_route(grid_sources[ui.grid_row], grid_dests[ui.grid_col]);
        float depth = slot >= 0 ? route(slot)->depth : 0.0f;
        depth = roundf_fast((depth + (float)e->encoder * 0.01f) * 100.0f) / 100.0f;
        grid_set_depth(depth);
        grid_delete_if_zero();
    }
    if (e->press[BTN_FREQ] == PRESS_SHORT) ui.page = PAGE_PLAY;
}

/* ---------- motion recording ---------- */

static void start_recording(int gen)
{
    ui.recording = 1;
    ui.rec_gen = gen;
    for (int i = 0; i < 48; ++i) ui.trail_x[i] = ui.trail_y[i] = 0;
    engine_record_start();
}

static void finish_recording(int keep)
{
    static int8_t x[MOTION_CAPTURE_MAX], y[MOTION_CAPTURE_MAX];
    uint16_t dur;
    unsigned n = engine_record_stop(x, y, &dur);
    ui.recording = 0;
    if (!keep) { say("CANCELLED"); return; }
    if (n < 2) { say("TOO SHORT"); return; }
    motion_rec *m = &ui.current.sound.motion[ui.rec_gen];
    for (int i = 0; i < MOTION_POINTS; ++i) {           /* resample to 128 points */
        float pos = (float)i * (float)(n - 1) / (float)(MOTION_POINTS - 1);
        unsigned k = (unsigned)pos;
        if (k >= n - 1) k = n - 2;
        float f = pos - (float)k;
        m->x[i] = (int8_t)roundf_fast((float)x[k] + f * (float)(x[k + 1] - x[k]));
        m->y[i] = (int8_t)roundf_fast((float)y[k] + f * (float)(y[k + 1] - y[k]));
    }
    m->duration_ms = dur;
    uint32_t start = victor_cycles();
    while (!engine_set_motion((unsigned)ui.rec_gen, m) && victor_cycles() - start < 800000u) { }
    ui.dirty = 1;
    say("RECORDED");
}

static void handle_recording(const control_events *e)
{
    float jx, jy;
    unsigned count = engine_record_progress(&jx, &jy);
    for (int i = 47; i > 0; --i) { ui.trail_x[i] = ui.trail_x[i - 1]; ui.trail_y[i] = ui.trail_y[i - 1]; }
    ui.trail_x[0] = (int8_t)(clampf(jx, -1.0f, 1.0f) * 127.0f);
    ui.trail_y[0] = (int8_t)(clampf(jy, -1.0f, 1.0f) * 127.0f);
    if (e->press[BTN_SAVE] == PRESS_SHORT || count >= MOTION_CAPTURE_MAX) finish_recording(1);
    else if (e->press[BTN_FREQ] == PRESS_SHORT) finish_recording(0);
}

static void draw_recording(void)
{
    char title[24] = "RECORD ";
    title[7] = ui.rec_gen < 4 ? 'L' : 'E';
    title[8] = ui.rec_gen < 4 ? 'F' : 'N';
    title[9] = ui.rec_gen < 4 ? 'O' : 'V';
    title[10] = ' ';
    title[11] = (char)('1' + (ui.rec_gen & 3));
    title[12] = 0;
    draw_title(title);
    const int x0 = 4, y0 = 12, size = 40;
    gfx_rect(x0, y0, size, size, INK_SET);
    for (int i = 47; i >= 0; --i) {
        int px = x0 + size / 2 + ui.trail_x[i] * (size / 2 - 2) / 127;
        int py = y0 + size / 2 - ui.trail_y[i] * (size / 2 - 2) / 127;
        if (i == 0) gfx_fill(px - 1, py - 1, 3, 3, INK_SET);
        else gfx_pixel(px, py, INK_SET);
    }
    float jx, jy;
    unsigned count = engine_record_progress(&jx, &jy);
    char t[FMT_MAX];
    int n = fmt_fixed(t, (float)count * (float)MOTION_MAX_S / (float)MOTION_CAPTURE_MAX * 1.05f, 1, 0);
    t[n++] = ' '; t[n++] = 's'; t[n] = 0;
    gfx_text(&font_large, 52, 30, t, INK_SET);
    gfx_bar(52, 36, 72, 6, (float)count / (float)MOTION_CAPTURE_MAX);
    gfx_text(&font_small, 52, 52, "SAVE = KEEP", INK_SET);
    gfx_text(&font_small, 52, 60, "FREQ = CANCEL", INK_SET);
}

/* ---------- PATCH page ---------- */

static void draw_patch_page(void)
{
    draw_page_title(0);
    int *focus = &ui.focus[PAGE_PATCH], *top = &ui.top[PAGE_PATCH];
    scroll(focus, top, PATCH_SLOTS);
    char num[4], label[24];
    for (int r = 0; r < ROWS; ++r) {
        int s = *top + r;
        num[0] = (char)('0' + (s + 1) / 10); num[1] = (char)('0' + (s + 1) % 10); num[2] = ' '; num[3] = 0;
        copy_str(label, num, sizeof label);
        copy_str(label + 3, ui.valid[s] ? ui.names[s] : "- EMPTY -", sizeof label - 3);
        draw_row(r, label, s == ui.slot ? "ACTIVE" : "", s == *focus, 0, 0);
    }
}

/* ---------- SEQ step editor ---------- */

static void seq_step_set(int i, int note, unsigned flags)
{
    ui.current.sound.seq_note[i] = (int8_t)note;
    ui.current.sound.seq_flags[i] = (uint8_t)flags;
    engine_set_seq_step((unsigned)i, note, flags);
    ui.dirty = 1;
}

/* DATA moves the cursor (or, after SAVE, changes the note); X/MOD turns the
   step on / off, Y/MOD ties it to the next (legato, no new attack); FREQ
   goes back to the SEQ list. */
static void handle_steps(const control_events *e)
{
    int i = ui.step_cursor, note = ui.current.sound.seq_note[i];
    unsigned flags = ui.current.sound.seq_flags[i];
    if (ui.step_editing) {
        if (e->encoder) {
            note += e->encoder;
            note = note < -24 ? -24 : (note > 24 ? 24 : note);
            seq_step_set(i, note, flags | SEQ_ON);
        }
        if (e->press[BTN_SAVE] == PRESS_SHORT || e->press[BTN_FREQ] == PRESS_SHORT) ui.step_editing = 0;
    } else {
        ui.step_cursor = step(i, e->encoder_raw, 0, SEQ_STEPS - 1);
        if (e->press[BTN_SAVE] == PRESS_SHORT) ui.step_editing = 1;
        if (e->press[BTN_FREQ] == PRESS_SHORT) ui.steps_open = 0;
    }
    if (e->press[BTN_XMOD] == PRESS_SHORT) seq_step_set(i, note, flags ^ SEQ_ON);
    if (e->press[BTN_YMOD] == PRESS_SHORT) seq_step_set(i, note, flags ^ SEQ_TIE);
}

static void draw_steps(void)
{
    static engine_status st;
    engine_get_status(&st);
    int length = (int)param_to_value(P_SEQ_LENGTH, engine_base[P_SEQ_LENGTH]);
    draw_title("SEQ STEPS");
    char t[8];
    for (int i = 0; i < SEQ_STEPS; ++i) {
        int x = (i % 8) * 16, y = 11 + (i / 8) * 18;
        unsigned f = ui.current.sound.seq_flags[i];
        int cur = i == ui.step_cursor;
        if (i >= length) {                                   /* beyond LENGTH: corners only */
            gfx_pixel(x, y, INK_SET); gfx_pixel(x + 14, y, INK_SET);
            gfx_pixel(x, y + 11, INK_SET); gfx_pixel(x + 14, y + 11, INK_SET);
        } else gfx_rect(x, y, 15, 12, INK_SET);
        if (cur) gfx_fill(x + 1, y + 1, 13, 10, INK_SET);
        gfx_ink ink = cur ? INK_CLEAR : INK_SET;
        if (f & SEQ_ON) {
            int n = fmt_int(t, ui.current.sound.seq_note[i], 0);
            t[n] = 0;
            gfx_text_right(&font_small, x + 13, y + 9, t, ink);
        } else {
            gfx_text_right(&font_small, x + 10, y + 9, "-", ink);
        }
        if ((f & SEQ_TIE) && (f & SEQ_ON)) gfx_hline(x + 8, y + 13, 16, INK_SET);    /* tie into the next */
        if (st.seq_step == i) gfx_fill(x + 2, y + 15, 11, 2, INK_SET);           /* playing */
    }
    int i = ui.step_cursor;
    char line[32];
    copy_str(line, "STEP ", sizeof line);
    int n = 5 + fmt_int(line + 5, i + 1, 0);
    line[n++] = ' ';
    line[n++] = ' ';
    if (ui.current.sound.seq_flags[i] & SEQ_ON) {
        n += fmt_int(line + n, ui.current.sound.seq_note[i], 1);
        copy_str(line + n, " ST", sizeof line - n);
        while (line[n]) ++n;
        if (ui.current.sound.seq_flags[i] & SEQ_TIE) copy_str(line + n, "  TIE", sizeof line - n);
    } else copy_str(line + n, "OFF", sizeof line - n);
    if (ui.step_editing) {
        int w = gfx_text_width(&font_body, line);
        gfx_fill(0, 47, w + 4, 9, INK_SET);
        gfx_text(&font_body, 2, 55, line, INK_CLEAR);
    } else gfx_text(&font_body, 2, 55, line, INK_SET);
    gfx_text(&font_small, 2, 63, "SAVE NOTE  X ON/OFF  Y TIE", INK_SET);
}

/* ---------- SCOPE / TUNER ---------- */

/* WAV: tuner + oscilloscope of the output (after the filter, before LEVEL),
   1/2/4/8 cycles. */
static void draw_scope_wave(void)
{
    static engine_status st;
    static float wave[128];
    static const char *const names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    engine_get_status(&st);
    float f = st.freq_hz;
    char line[24];
    if (f > 1.0f) {
        float note = 69.0f + 12.0f * log2f_fast(f / 440.0f);
        int nearest = (int)floorf_fast(note + 0.5f);
        int cents = (int)roundf_fast((note - (float)nearest) * 100.0f);
        int pc = ((nearest % 12) + 12) % 12, octave = (nearest - pc) / 12 - 1;
        copy_str(line, names[pc], sizeof line);
        int n = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10 ? 2 : 1;
        n += fmt_int(line + n, octave, 0);
        line[n] = 0;
        gfx_text(&font_large, 2, 26, line, INK_SET);
        n = fmt_int(line, cents, 1);
        line[n++] = 'c'; line[n] = 0;
        gfx_text(&font_body, 44, 20, line, INK_SET);
        n = fmt_fixed(line, f, f < 100.0f ? 2 : 1, 0);
        copy_str(line + n, " HZ", sizeof line - n);
        gfx_text_right(&font_body, 125, 20, line, INK_SET);
        gfx_hline(14, 29, 100, INK_SET);                 /* cents bar, +-50 c */
        gfx_vline(64, 27, 5, INK_SET);
        int x = 64 + (cents < -50 ? -50 : (cents > 50 ? 50 : cents));
        gfx_fill(x - 1, 26, 3, 7, INK_SET);
    } else {
        gfx_text(&font_body, 2, 22, "NO PITCH", INK_SET);
    }
    engine_scope(wave, 128, (float)(1 << ui.scope_zoom));
    int prev = 0;
    for (int x = 0; x < 128; ++x) {
        float v = clampf(wave[x], -1.0f, 1.0f);
        int y = 49 - (int)(v * 13.0f);
        if (x && (y - prev > 1 || prev - y > 1)) gfx_vline(x, y < prev ? y : prev, (y < prev ? prev - y : y - prev) + 1, INK_SET);
        else gfx_pixel(x, y, INK_SET);
        prev = y;
    }
    line[0] = 'x'; line[1] = (char)('0' + (1 << ui.scope_zoom)); line[2] = 0;
    gfx_text(&font_small, 1, 63, line, INK_SET);
}

/* SPC: scrolling spectrogram of the output (left + right), 40 Hz - 8 kHz on a
   log scale, newest column at the right; brightness by 2x2 dithering over
   0 to -60 dB. DATA: one column per 1/2/4/8 frames (2.3 to 18 s shown). */
#define SPEC_N 512                     /* FFT size at ~16.8 kHz: 33 Hz bins */
#define SPEC_X0 14
#define SPEC_W (128 - SPEC_X0)
#define SPEC_ROWS 54
static uint8_t spec_hist[SPEC_W][SPEC_ROWS] VICTOR_DTCM;   /* DTCM: not cleared at boot */
static int spec_cleared;
static unsigned spec_head, spec_tick;

static void fft(float *re, float *im, unsigned n)
{
    static float cos_t[SPEC_N / 2], sin_t[SPEC_N / 2];
    static int ready;
    if (!ready) {
        for (unsigned k = 0; k < SPEC_N / 2; ++k) { sin_t[k] = sin2pi((float)k / SPEC_N); cos_t[k] = sin2pi((float)k / SPEC_N + 0.25f); }
        ready = 1;
    }
    for (unsigned i = 1, j = 0; i < n; ++i) {            /* bit reversal */
        unsigned bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (unsigned len = 2; len <= n; len <<= 1) {
        unsigned step_t = SPEC_N / len;
        for (unsigned i = 0; i < n; i += len)
            for (unsigned k = 0; k < len / 2; ++k) {
                float wr = cos_t[k * step_t], wi = -sin_t[k * step_t];
                float *ar = &re[i + k], *ai = &im[i + k], *br = &re[i + k + len / 2], *bi = &im[i + k + len / 2];
                float tr = *br * wr - *bi * wi, ti = *br * wi + *bi * wr;
                *br = *ar - tr; *bi = *ai - ti;
                *ar += tr; *ai += ti;
            }
    }
}

static void spectrogram_column(void)
{
    static float l[2 * SPEC_N] VICTOR_DTCM, r[2 * SPEC_N] VICTOR_DTCM, re[SPEC_N] VICTOR_DTCM, im[SPEC_N] VICTOR_DTCM;
    unsigned rate = engine_capture(l, r, 2 * SPEC_N) / 2u;   /* pairs averaged below */
    for (unsigned i = 0; i < SPEC_N; ++i) {
        float x = 0.25f * (l[2 * i] + l[2 * i + 1] + r[2 * i] + r[2 * i + 1]);
        float w = 0.5f - 0.5f * sin2pi((float)i / SPEC_N + 0.25f);   /* Hann */
        re[i] = x * w;
        im[i] = 0.0f;
    }
    fft(re, im, SPEC_N);
    uint8_t *col = spec_hist[spec_head];
    for (int row = 0; row < SPEC_ROWS; ++row) {
        /* Row 0 is the top (8 kHz); each row covers its slice of the log axis. */
        float f_lo = 40.0f * exp2f_fast(7.64f * (float)(SPEC_ROWS - 1 - row) / SPEC_ROWS);
        float f_hi = 40.0f * exp2f_fast(7.64f * (float)(SPEC_ROWS - row) / SPEC_ROWS);
        unsigned b0 = (unsigned)(f_lo * SPEC_N / (float)rate), b1 = (unsigned)(f_hi * SPEC_N / (float)rate);
        if (b1 < b0) b1 = b0;
        if (b1 >= SPEC_N / 2) b1 = SPEC_N / 2 - 1;
        float m = 0.0f;
        for (unsigned b = b0; b <= b1; ++b) { float p = re[b] * re[b] + im[b] * im[b]; if (p > m) m = p; }
        /* A full-scale sine gives |X| ~ N/4 (Hann): 0 dB there. */
        float db = 10.0f * log2f_fast(m / ((float)SPEC_N * SPEC_N / 16.0f) + 1e-12f) * 0.30103f;
        int level = (int)((db + 60.0f) * (4.0f / 60.0f) + 0.5f);
        col[row] = (uint8_t)(level < 0 ? 0 : (level > 4 ? 4 : level));
    }
    spec_head = (spec_head + 1u) % SPEC_W;
}

static void draw_scope_spectrogram(void)
{
    if (!spec_cleared) {
        for (int c = 0; c < SPEC_W; ++c) for (int row = 0; row < SPEC_ROWS; ++row) spec_hist[c][row] = 0;
        spec_cleared = 1;
    }
    if (++spec_tick >= (1u << ui.scope_zoom)) { spec_tick = 0; spectrogram_column(); }
    static const uint8_t bayer[2][2] = {{0, 2}, {3, 1}};
    for (int c = 0; c < SPEC_W; ++c) {
        const uint8_t *col = spec_hist[(spec_head + (unsigned)c) % SPEC_W];   /* oldest at the left */
        int x = SPEC_X0 + c;
        for (int row = 0; row < SPEC_ROWS; ++row)
            if (col[row] > bayer[x & 1][row & 1]) gfx_pixel(x, 10 + row, INK_SET);
    }
    /* Frequency marks: 8k, 1k, 100 (log axis 40 Hz - 8 kHz). */
    static const struct { const char *t; float hz; } marks[3] = {{"8K", 8000.0f}, {"1K", 1000.0f}, {"100", 100.0f}};
    for (int k = 0; k < 3; ++k) {
        int row = SPEC_ROWS - 1 - (int)(log2f_fast(marks[k].hz / 40.0f) / 7.64f * SPEC_ROWS);
        if (row < 0) row = 0;
        gfx_text(&font_small, 0, 10 + row + (row < 4 ? 5 : 2), marks[k].t, INK_SET);
        gfx_pixel(SPEC_X0 - 1, 10 + row, INK_SET);
    }
}

/* VEC: stereo vector (goniometer): mid up, side across, the L and R axes
   diagonal; a mono sound is a vertical line. Right: correlation, +1 (mono)
   at the top to -1 (out of phase). DATA zooms x1-x8. */
static void draw_scope_vector(void)
{
    static float l[512] VICTOR_DTCM, r[512] VICTOR_DTCM;
    engine_capture(l, r, 512);
    float gain = 26.0f * (float)(1 << ui.scope_zoom), sll = 0.0f, srr = 0.0f, slr = 0.0f;
    for (int k = -24; k <= 24; k += 4) { gfx_pixel(64 + k, 37 - (k < 0 ? -k : k), INK_SET); }   /* L / R axes */
    gfx_text(&font_small, 36, 16, "L", INK_SET);
    gfx_text(&font_small, 89, 16, "R", INK_SET);
    for (int i = 0; i < 512; ++i) {
        float m = 0.5f * (l[i] + r[i]), sd = 0.5f * (l[i] - r[i]);
        int x = 64 + (int)(sd * gain), y = 37 - (int)(m * gain);
        if (x >= 30 && x < 98 && y >= 10 && y < 64) gfx_pixel(x, y, INK_SET);
        sll += l[i] * l[i]; srr += r[i] * r[i]; slr += l[i] * r[i];
    }
    float corr = sll > 1e-9f && srr > 1e-9f ? slr / (exp2f_fast(0.5f * log2f_fast(sll * srr))) : 1.0f;
    gfx_vline(118, 12, 49, INK_SET);
    gfx_hline(116, 36, 5, INK_SET);
    int y = 36 - (int)(clampf(corr, -1.0f, 1.0f) * 24.0f);
    gfx_fill(115, y - 1, 7, 3, INK_SET);
    gfx_text(&font_small, 108, 17, "+", INK_SET);
    gfx_text(&font_small, 108, 62, "-", INK_SET);
    char z[3] = {'x', (char)('0' + (1 << ui.scope_zoom)), 0};
    gfx_text(&font_small, 1, 63, z, INK_SET);
}

static void draw_scope(void)
{
    draw_page_title(scope_tabs[ui.scope_view]);
    if (ui.scope_view == 0) draw_scope_wave();
    else if (ui.scope_view == 1) draw_scope_spectrogram();
    else draw_scope_vector();
}

/* ---------- menus ---------- */

static int focused_item(item *out)
{
    item items[40];
    if (ui.page == PAGE_PLAY || ui.page == PAGE_PATCH || ui.route_open) return 0;
    int count = build_items(ui.page, items);
    if (!count) return 0;
    *out = items[ui.focus[ui.page] < count ? ui.focus[ui.page] : count - 1];
    return 1;
}

static int focused_param(void)
{
    item it;
    if (ui.page == PAGE_PLAY && !ui.route_open) return ui.play_param < 4 ? (int)play_cycle[ui.play_param] : -1;
    if (focused_item(&it) && it.kind == ITEM_PARAM) return it.arg;
    return -1;
}

static int routes_to(int id, int *list)
{
    int n = 0;
    for (int r = 0; r < MOD_ROUTES; ++r) {
        const mod_route *rt = route(r);
        if (rt->source && rt->dest == id) { if (list) list[n] = r; ++n; }
    }
    return n;
}

static const char *action_label(action_id a, char *buf)
{
    switch (a) {
    case ACT_RENAME: return "RENAME PATCH";
    case ACT_COPY_TO: return "COPY TO...";
    case ACT_LOAD_SOUND: return "LOAD SOUND ONLY";
    case ACT_MIDI_LEARN: return "MIDI LEARN";
    case ACT_MIDI_FORGET: {
        int cc = midi_map_cc_of(ui.action_param), n;
        copy_str(buf, "FORGET CC ", 24);
        n = 10 + fmt_int(buf + 10, cc, 0);
        buf[n] = 0;
        return buf;
    }
    case ACT_ROUTES_HERE: {
        int n;
        copy_str(buf, "ROUTES HERE (", 24);
        n = 13 + fmt_int(buf + 13, routes_to(ui.action_param, 0), 0);
        buf[n++] = ')'; buf[n] = 0;
        return buf;
    }
    case ACT_SAVE_CURRENT:
        copy_str(buf, "SAVE TO ", 24);
        buf[8] = (char)('0' + (ui.slot + 1) / 10); buf[9] = (char)('0' + (ui.slot + 1) % 10); buf[10] = 0;
        return buf;
    case ACT_SAVE_HERE: return "SAVE HERE";
    case ACT_RESET_PARAM: return "RESET TO DEFAULT";
    case ACT_INIT_PATCH: return "INIT PATCH";
    case ACT_ADD_ROUTE: return "ADD ROUTE";
    case ACT_DELETE_ROUTE: return "DELETE ROUTE";
    case ACT_TOGGLE_ROUTE: return route(ui.route_slot)->enabled ? "DISABLE ROUTE" : "ENABLE ROUTE";
    case ACT_ROUTE_DETAILS: return "ROUTE DETAILS";
    case ACT_UNDO_ROUTES: return "UNDO ROUTES";
    case ACT_ASSIGN: return "ASSIGN...";
    case ACT_REMOVE_ROUTE:
        copy_str(buf, "REMOVE ", 24);
        copy_str(buf + 7, mod_source_name((mod_source)route(ui.label_arg)->source), 17);
        return buf;
    case ACT_CLEAR_HERE: return "CLEAR ALL HERE";
    case ACT_DEFAULT_CONTROLS: return "DEFAULT CONTROLS";
    case ACT_CLEAR_JOY: return "CLEAR JOYSTICK";
    case ACT_CLEAR_FMKNOB: return "CLEAR FM KNOB";
    case ACT_CLEAR_JACKS: return "CLEAR JACKS";
    case ACT_CLEAR_LFOS: return "CLEAR LFOS";
    case ACT_CLEAR_ENVS: return "CLEAR ENVS";
    case ACT_CLEAR_SEQ: return "CLEAR SEQ";
    case ACT_CLEAR_OFF: return "CLEAR DISABLED";
    case ACT_CLEAR_ALL: return "CLEAR ALL";
    case ACT_COMPARE: return "COMPARE";
    case ACT_MORPH_TO: return "MORPH TO...";
    case ACT_SAVE_AS: return "SAVE AS...";
    case ACT_MOVE_TO: return "MOVE TO...";
    case ACT_SWAP_WITH: return "SWAP WITH...";
    case ACT_REVERT: return "REVERT TO SAVED";
    case ACT_DELETE_SLOT: {
        int s2 = ui.focus[PAGE_PATCH] + 1;
        copy_str(buf, "DELETE SLOT ", 24);
        buf[12] = (char)('0' + s2 / 10); buf[13] = (char)('0' + s2 % 10); buf[14] = 0;
        return buf;
    }
    default: return "?";
    }
}

/* The slot COPY / MOVE / SWAP start from: the focused one on the PATCH page,
   else the current patch's. */
static int pick_source(void) { return ui.page == PAGE_PATCH ? ui.focus[PAGE_PATCH] : ui.slot; }

static void add_action(action_id a)
{
    if (ui.menu_count < MENU_MAX) { ui.menu_arg[ui.menu_count] = 0; ui.menu_items[ui.menu_count++] = a; }
}

static void open_actions(void)
{
    ui.menu = MENU_ACTIONS;
    ui.menu_title = "ACTIONS";
    ui.menu_count = 0;
    ui.menu_focus = ui.menu_top = 0;
    ui.action_param = focused_param();
    item it;
    /* Patch commands first, then the focused element's. */
    if (ui.page == PAGE_PATCH) {
        add_action(ACT_SAVE_HERE);
        if (ui.valid[ui.focus[PAGE_PATCH]]) add_action(ACT_LOAD_SOUND);
    }
    add_action(ACT_SAVE_CURRENT);
    if (ui.valid[ui.slot]) add_action(ACT_COMPARE);
    add_action(ACT_MORPH_TO);
    add_action(ACT_SAVE_AS);
    if (ui.valid[pick_source()]) { add_action(ACT_COPY_TO); add_action(ACT_MOVE_TO); }
    add_action(ACT_SWAP_WITH);
    add_action(ACT_RENAME);
    if (ui.valid[ui.slot] && ui.dirty) add_action(ACT_REVERT);
    add_action(ACT_INIT_PATCH);
    if (ui.page == PAGE_PATCH && ui.valid[ui.focus[PAGE_PATCH]]) add_action(ACT_DELETE_SLOT);
    if (ui.undo_ok) add_action(ACT_UNDO_ROUTES);
    if (ui.action_param >= 0 && !ui.route_open) {
        ui.menu_items[ui.menu_count++] = midi_map_cc_of(ui.action_param) >= 0 ? ACT_MIDI_FORGET : ACT_MIDI_LEARN;
        if (routes_to(ui.action_param, 0) > 0) ui.menu_items[ui.menu_count++] = ACT_ROUTES_HERE;
    }
    if (ui.route_open) {
        ui.menu_items[ui.menu_count++] = ACT_TOGGLE_ROUTE;
        ui.menu_items[ui.menu_count++] = ACT_DELETE_ROUTE;
    } else if (ui.page == PAGE_PLAY) {
        ui.menu_items[ui.menu_count++] = ACT_RESET_PARAM;
    } else if (ui.page == PAGE_MOD) {
        int slot = find_route(grid_sources[ui.grid_row], grid_dests[ui.grid_col]);
        if (slot >= 0) {
            ui.route_slot = slot;
            ui.menu_items[ui.menu_count++] = ACT_ROUTE_DETAILS;
            ui.menu_items[ui.menu_count++] = ACT_TOGGLE_ROUTE;
            ui.menu_items[ui.menu_count++] = ACT_DELETE_ROUTE;
        }
    } else if (focused_item(&it)) {
        if (it.kind == ITEM_PARAM) ui.menu_items[ui.menu_count++] = ACT_RESET_PARAM;
        if (it.kind == ITEM_ROUTE) {
            ui.route_slot = it.arg;
            ui.menu_items[ui.menu_count++] = ACT_TOGGLE_ROUTE;
            ui.menu_items[ui.menu_count++] = ACT_DELETE_ROUTE;
        }
        if (ui.page == PAGE_LFO || ui.page == PAGE_ENV) ui.menu_items[ui.menu_count++] = ACT_ADD_ROUTE;
    }
}

/* ---------- route housekeeping: undo, TIDY ROUTES ---------- */

static void undo_save(void)
{
    for (int s = 0; s < MOD_ROUTES; ++s) ui.undo[s] = *route(s);
    ui.undo_ok = 1;
}

static void undo_routes(void)
{
    mod_route empty = {0};
    for (int s = 0; s < MOD_ROUTES; ++s) push_route(s, &empty);      /* clear first: no transient loops */
    for (int s = 0; s < MOD_ROUTES; ++s) if (ui.undo[s].source) push_route(s, &ui.undo[s]);
    ui.undo_ok = 0;
    say("ROUTES RESTORED");
}

static int is_control(unsigned s)              /* panel controls and their jacks */
{
    return (s >= SRC_X && s <= SRC_FM_IN) || s == SRC_FM_KNOB;
}

/* Whether a TIDY ROUTES command removes route r. CLEAR ENVS / CLEAR ALL keep
   envelopes into LEVEL: they are the sound's amp envelope (LEVEL base 0). */
static int tidy_match(action_id a, const mod_route *r)
{
    unsigned s = r->source;
    if (!s) return 0;
    if ((a == ACT_CLEAR_ENVS || a == ACT_CLEAR_ALL) && s >= SRC_ENV1 && s <= SRC_ENV4 && r->dest == P_LEVEL) return 0;
    switch (a) {
    case ACT_DEFAULT_CONTROLS: return is_control(s);
    case ACT_CLEAR_JOY: return s >= SRC_X && s <= SRC_JOY_Y;          /* X / Y also follow the stick */
    case ACT_CLEAR_FMKNOB: return s == SRC_FM_KNOB;
    case ACT_CLEAR_JACKS: return s == SRC_X || s == SRC_Y || (s >= SRC_X_IN && s <= SRC_GATE);
    case ACT_CLEAR_LFOS: return s >= SRC_LFO1 && s <= SRC_LFO4;
    case ACT_CLEAR_ENVS: return s >= SRC_ENV1 && s <= SRC_ENV4;
    case ACT_CLEAR_SEQ: return s == SRC_SEQ;
    case ACT_CLEAR_OFF: return !r->enabled;
    case ACT_CLEAR_HERE: return r->dest == ui.action_param;
    default: return 1;                                                /* CLEAR ALL */
    }
}

static int tidy_count(action_id a)
{
    int n = 0;
    for (int s = 0; s < MOD_ROUTES; ++s) n += tidy_match(a, route(s));
    return n;
}

static void tidy_run(action_id a)
{
    undo_save();
    mod_route empty = {0};
    for (int s = 0; s < MOD_ROUTES; ++s) if (tidy_match(a, route(s))) push_route(s, &empty);
    if (a == ACT_DEFAULT_CONTROLS)
        for (int k = 0; k < PATCH_DEFAULT_CONTROLS; ++k) {
            int s = free_route();
            if (s >= 0) push_route(s, &patch_default_controls[k]);
        }
    say(a == ACT_DEFAULT_CONTROLS ? "CONTROLS RESET" : a == ACT_CLEAR_ENVS || a == ACT_CLEAR_ALL ? "CLEARED, LEVEL KEPT" : "ROUTES CLEARED");
}

/* MOD page, hold Y/MOD and let go: commands for groups of routes. Groups with
   nothing to clear are left out. */
static void open_tidy(void)
{
    ui.menu = MENU_ACTIONS;
    ui.menu_title = "TIDY ROUTES";
    ui.menu_count = 0;
    ui.menu_focus = ui.menu_top = 0;
    if (ui.undo_ok) add_action(ACT_UNDO_ROUTES);
    add_action(ACT_DEFAULT_CONTROLS);
    for (int a = ACT_CLEAR_JOY; a <= ACT_CLEAR_ALL; ++a) if (tidy_count((action_id)a)) add_action((action_id)a);
}

static void ask(action_id a, const char *text)
{
    ui.menu = MENU_CONFIRM;
    ui.confirm_action = a;
    copy_str(ui.confirm_text, text, sizeof ui.confirm_text);
}

static void draw_menu(void)
{
    char buf[24];
    if (ui.menu == MENU_ACTIONS || ui.menu == MENU_ROUTES) {
        int count = ui.menu == MENU_ACTIONS ? ui.menu_count : ui.route_list_n;
        int focus = ui.menu == MENU_ACTIONS ? ui.menu_focus : ui.route_list_focus;
        if (focus < ui.menu_top) ui.menu_top = focus;
        if (focus >= ui.menu_top + MENU_VISIBLE) ui.menu_top = focus - MENU_VISIBLE + 1;
        int shown = count < MENU_VISIBLE ? count : MENU_VISIBLE;
        int h = shown * 9 + 12, y0 = 32 - h / 2;
        gfx_fill(10, y0, 108, h, INK_CLEAR);
        gfx_rect(10, y0, 108, h, INK_SET);
        gfx_text(&font_small, 14, y0 + 7, ui.menu == MENU_ACTIONS ? ui.menu_title : "ROUTES HERE", INK_SET);
        if (ui.menu_top > 0) gfx_text(&font_small, 110, y0 + 7, "^", INK_SET);
        if (ui.menu_top + shown < count) gfx_text(&font_small, 110, y0 + h - 2, "v", INK_SET);
        for (int r = 0; r < shown; ++r) {
            int i = ui.menu_top + r, y = y0 + 10 + r * 9;
            if (i == focus) gfx_fill(12, y, 96, 9, INK_SET);
            if (ui.menu == MENU_ACTIONS) {
                ui.label_arg = ui.menu_arg[i];
                gfx_text(&font_body, 15, y + 8, action_label(ui.menu_items[i], buf), i == focus ? INK_CLEAR : INK_SET);
            } else {
                const mod_route *rt = route(ui.route_list[i]);
                char val[FMT_MAX + 4];
                if (rt->enabled) fmt_depth(val, (param_id)rt->dest, rt->depth); else copy_str(val, "OFF", sizeof val);
                gfx_text(&font_body, 15, y + 8, mod_source_name((mod_source)rt->source), i == focus ? INK_CLEAR : INK_SET);
                gfx_text_right(&font_body, 106, y + 8, val, i == focus ? INK_CLEAR : INK_SET);
            }
        }
    } else if (ui.menu == MENU_MIDIMAP) {
        unsigned cc; int prm, count = 0;
        while (midi_map_entry((unsigned)count, &cc, &prm)) ++count;
        if (ui.map_focus >= count) ui.map_focus = count ? count - 1 : 0;
        if (ui.map_focus < ui.menu_top) ui.menu_top = ui.map_focus;
        if (ui.map_focus >= ui.menu_top + MENU_VISIBLE) ui.menu_top = ui.map_focus - MENU_VISIBLE + 1;
        int shown = count < MENU_VISIBLE ? (count ? count : 1) : MENU_VISIBLE;
        int h = shown * 9 + 12, y0 = 32 - h / 2;
        gfx_fill(10, y0, 108, h, INK_CLEAR);
        gfx_rect(10, y0, 108, h, INK_SET);
        gfx_text(&font_small, 14, y0 + 7, "MIDI MAP  SAVE = FORGET", INK_SET);
        if (!count) gfx_text(&font_body, 15, y0 + 18, "NOTHING LEARNED", INK_SET);
        for (int r = 0; r < shown && count; ++r) {
            int i = ui.menu_top + r, y = y0 + 10 + r * 9;
            if (!midi_map_entry((unsigned)i, &cc, &prm)) break;
            if (i == ui.map_focus) gfx_fill(12, y, 96, 9, INK_SET);
            copy_str(buf, "CC ", sizeof buf);
            int n = 3 + fmt_int(buf + 3, (int)cc, 0);
            buf[n] = 0;
            gfx_text(&font_body, 15, y + 8, buf, i == ui.map_focus ? INK_CLEAR : INK_SET);
            gfx_text_right(&font_body, 106, y + 8, model_param_name(selected_model(), (param_id)prm), i == ui.map_focus ? INK_CLEAR : INK_SET);
        }
    } else if (ui.menu == MENU_CONFIRM) {
        gfx_fill(8, 18, 112, 30, INK_CLEAR);
        gfx_rect(8, 18, 112, 30, INK_SET);
        gfx_text(&font_body, 13, 29, ui.confirm_text, INK_SET);
        gfx_text(&font_small, 13, 42, "SAVE = YES   FREQ = NO", INK_SET);
    }
}

/* ---------- actions ---------- */

static void do_save(int slot)
{
    compare_exit();
    int err = patch_save((unsigned)slot, &ui.current);
    if (err) { say(err == 2 ? "SAVE FAILED: BUS" : "SAVE FAILED"); return; }
    ui.slot = slot;
    ui.dirty = 0;
    ui.valid[slot] = 1;
    copy_str(ui.names[slot], ui.current.name, PATCH_NAME_LEN + 1);
    say("SAVED");
}

static void do_load(int slot)
{
    static patch p;
    if (patch_load((unsigned)slot, &p)) { say("EMPTY SLOT"); return; }
    if (!load_sound_wait(&p.sound)) { say("BUSY, TRY AGAIN"); return; }
    ui.current = p;
    ui.slot = slot;
    ui.dirty = 0;
    ui.route_open = 0;
    morph_sync(&ui.current.sound);
    say("LOADED");
}

/* Load only the sound of a slot: keep this patch's setup (TUNE, I/O, X/Y OUT)
   and name. */
static int is_setup_param(int id)
{
    return (id >= P_X_OUT_MODE && id <= P_Y_OUT_CV) || (id >= P_KNOB_RANGE && id <= P_MIDI_CHANNEL) ||
           (id >= P_IN1_POLARITY && id < P_IN1_POLARITY + 4 * INPUT_COUNT) ||
           (id >= P_IN1_LEVEL && id < P_IN1_LEVEL + INPUT_COUNT);
}

static void do_load_sound(int slot)
{
    static patch p;
    if (patch_load((unsigned)slot, &p)) { say("EMPTY SLOT"); return; }
    for (int id = 0; id < P_COUNT; ++id) if (is_setup_param(id)) p.sound.base[id] = engine_base[id];
    if (!load_sound_wait(&p.sound)) { say("BUSY, TRY AGAIN"); return; }
    ui.current.sound = p.sound;
    ui.dirty = 1;
    ui.route_open = 0;
    morph_sync(&ui.current.sound);
    say("SOUND LOADED");
}

static void slot_written(int slot, const patch *p)
{
    ui.valid[slot] = p != 0;
    copy_str(ui.names[slot], p ? p->name : "", PATCH_NAME_LEN + 1);
}

static void do_copy(int src, int dst)
{
    static patch p;
    if (src == dst) return;
    if (patch_load((unsigned)src, &p)) { say("EMPTY SLOT"); return; }
    if (patch_save((unsigned)dst, &p)) { say("COPY FAILED"); return; }
    slot_written(dst, &p);
    ui.focus[PAGE_PATCH] = dst;
    say("COPIED");
}

/* Copy, then mark the source empty; the current patch follows its slot. */
static void do_move(int src, int dst)
{
    static patch p;
    if (src == dst) return;
    if (patch_load((unsigned)src, &p)) { say("EMPTY SLOT"); return; }
    if (patch_save((unsigned)dst, &p)) { say("MOVE FAILED"); return; }
    slot_written(dst, &p);
    if (patch_delete((unsigned)src)) { say("COPIED, SOURCE KEPT"); return; }
    slot_written(src, 0);
    if (ui.slot == src) ui.slot = dst;
    ui.focus[PAGE_PATCH] = dst;
    say("MOVED");
}

static void do_swap(int a, int b)
{
    static patch pa, pb;
    if (a == b) return;
    int ha = patch_load((unsigned)a, &pa) == 0, hb = patch_load((unsigned)b, &pb) == 0;
    if (!ha && !hb) { say("BOTH EMPTY"); return; }
    int err = hb ? patch_save((unsigned)a, &pb) : patch_delete((unsigned)a);
    if (!err) err = ha ? patch_save((unsigned)b, &pa) : patch_delete((unsigned)b);
    if (err) { say("SWAP FAILED"); refresh_names(); return; }
    slot_written(a, hb ? &pb : 0);
    slot_written(b, ha ? &pa : 0);
    if (ui.slot == a) ui.slot = b; else if (ui.slot == b) ui.slot = a;
    ui.focus[PAGE_PATCH] = b;
    say("SWAPPED");
}

static void do_delete(int s)
{
    if (patch_delete((unsigned)s)) { say("DELETE FAILED"); return; }
    slot_written(s, 0);
    if (s == ui.slot) ui.dirty = 1;          /* the sound is still here, unsaved */
    say("DELETED");
}

static void start_pick(pick_op op, int src)
{
    ui.picking = 1;
    ui.pick = op;
    ui.copy_src = src;
    int t = (int)param_to_value(P_MORPH_TARGET, engine_base[P_MORPH_TARGET]);
    ui.copy_dst = op == PICK_MORPH && t > 0 ? t - 1 : (src + 1 < PATCH_SLOTS ? src + 1 : 0);
}

/* MORPH screen: SAVE bakes the morphed sound into the patch. */
static void morph_bake(void)
{
    float amount = engine_base[P_MORPH], base[P_COUNT];
    for (unsigned p = 0; p < P_COUNT; ++p) base[p] = ui.current.sound.base[p];
    engine_morph_apply(morph_target_base, amount, base);
    base[P_MORPH] = 0.0f;
    base[P_MORPH_TARGET] = 0.0f;
    for (unsigned p = 0; p < P_COUNT; ++p) { engine_base[p] = base[p]; ui.current.sound.base[p] = base[p]; }
    ui.dirty = 1;
    morph_sync(&ui.current.sound);
    say("MORPH BAKED");
}

static void handle_morph(const control_events *e)
{
    if (e->encoder) set_param(P_MORPH, clampf(engine_base[P_MORPH] + (float)e->encoder * 0.01f, 0.0f, 1.0f));
    if (e->press[BTN_SAVE] == PRESS_SHORT) { morph_bake(); ui.morphing = 0; }
    else if (e->press[BTN_FREQ] == PRESS_SHORT) ui.morphing = 0;
}

static void draw_morph(void)
{
    draw_title("MORPH");
    char line[32];
    copy_str(line, "TO ", sizeof line);
    value_text(line + 3, P_MORPH_TARGET, engine_base[P_MORPH_TARGET]);
    gfx_text(&font_body, 4, 20, line, INK_SET);
    int pct = (int)(engine_base[P_MORPH] * 100.0f + 0.5f), n = fmt_int(line, pct, 0);
    line[n++] = '%'; line[n] = 0;
    gfx_text(&font_large, 4, 38, line, INK_SET);
    gfx_rect(44, 29, 80, 8, INK_SET);
    gfx_fill(45, 30, (int)(78.0f * engine_base[P_MORPH] + 0.5f), 6, INK_SET);
    gfx_text(&font_small, 2, 50, "DATA AMOUNT  (ROUTABLE: MORPH)", INK_SET);
    gfx_text(&font_small, 2, 58, "SAVE BAKE IN   FREQ EXIT", INK_SET);
}

static const char ren_chars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+.#/";

static void handle_rename(const control_events *e)
{
    char *c = &ui.ren_name[ui.ren_pos];
    if (e->encoder_raw) {
        int n = (int)sizeof ren_chars - 1, i = 0;
        while (i < n && ren_chars[i] != *c) ++i;
        if (i >= n) i = 0;
        i = (i + (e->encoder_raw > 0 ? 1 : n - 1)) % n;
        *c = ren_chars[i];
    }
    if (e->press[BTN_XMOD] == PRESS_SHORT && ui.ren_pos < PATCH_NAME_LEN - 1) ++ui.ren_pos;
    if (e->press[BTN_YMOD] == PRESS_SHORT && ui.ren_pos > 0) --ui.ren_pos;
    if (e->press[BTN_SAVE] == PRESS_SHORT) {
        int end = PATCH_NAME_LEN;
        while (end > 0 && ui.ren_name[end - 1] == ' ') --end;          /* trim */
        for (int i = 0; i <= PATCH_NAME_LEN; ++i) ui.current.name[i] = i < end ? ui.ren_name[i] : 0;
        ui.dirty = 1;
        ui.renaming = 0;
        say("RENAMED - SAVE TO KEEP");
    } else if (e->press[BTN_FREQ] == PRESS_SHORT) {
        ui.renaming = 0;
        say("CANCELLED");
    }
}

static void handle_pick(const control_events *e)
{
    ui.copy_dst = step(ui.copy_dst, e->encoder_raw, 0, PATCH_SLOTS - 1);
    if (e->press[BTN_FREQ] == PRESS_SHORT) { ui.picking = 0; say("CANCELLED"); return; }
    if (e->press[BTN_SAVE] != PRESS_SHORT) return;
    int src = ui.copy_src, dst = ui.copy_dst;
    if (ui.pick == PICK_MORPH) {
        if (!ui.valid[dst]) { say("EMPTY SLOT"); return; }
        ui.picking = 0;
        set_param(P_MORPH_TARGET, param_from_value(P_MORPH_TARGET, (float)(dst + 1)));
        ui.morphing = 1;
        return;
    }
    ui.picking = 0;
    if (ui.pick == PICK_SWAP) { do_swap(src, dst); return; }
    if (ui.pick == PICK_SAVE_AS) src = -1;
    if (src == dst) return;
    if (ui.valid[dst] && !(ui.pick == PICK_SAVE_AS && dst == ui.slot)) {
        char text[24];
        copy_str(text, "OVERWRITE ", sizeof text);
        text[10] = (char)('0' + (dst + 1) / 10); text[11] = (char)('0' + (dst + 1) % 10);
        text[12] = '?'; text[13] = 0;
        ask(ui.pick == PICK_SAVE_AS ? ACT_SAVE_AS : ui.pick == PICK_MOVE ? ACT_MOVE_TO : ACT_COPY_TO, text);
        return;
    }
    if (ui.pick == PICK_SAVE_AS) do_save(dst);
    else if (ui.pick == PICK_MOVE) do_move(src, dst);
    else do_copy(src, dst);
}

static void draw_rename(void)
{
    draw_title("RENAME PATCH");
    char one[2] = {0, 0};
    for (int i = 0; i < PATCH_NAME_LEN; ++i) {
        int x = 4 + i * 10;
        one[0] = ui.ren_name[i] == ' ' ? '_' : ui.ren_name[i];
        gfx_text(&font_large, x, 34, one, INK_SET);
        if (i == ui.ren_pos) gfx_fill(x - 1, 37, 9, 2, INK_SET);
    }
    gfx_text(&font_small, 2, 50, "DATA LETTER  X/Y MOD MOVE", INK_SET);
    gfx_text(&font_small, 2, 58, "SAVE DONE  FREQ CANCEL", INK_SET);
}

static void draw_pick(void)
{
    static const char *const titles[] = {"COPY PATCH", "MOVE PATCH", "SWAP PATCHES", "SAVE AS", "MORPH TO"};
    static const char *const verbs[] = {"TO ", "TO ", "WITH ", "TO ", ""};
    draw_title(titles[ui.pick]);
    char line[32];
    int n;
    if (ui.pick == PICK_SAVE_AS || ui.pick == PICK_MORPH) {
        copy_str(line, ui.pick == PICK_MORPH ? "FROM " : "", sizeof line);
        n = 0;
        while (line[n]) ++n;
        copy_str(line + n, ui.current.name[0] ? ui.current.name : "(UNNAMED)", sizeof line - n);
    } else {
        n = fmt_int(line, ui.copy_src + 1, 0);
        line[n++] = ' ';
        copy_str(line + n, ui.valid[ui.copy_src] ? ui.names[ui.copy_src] : "- EMPTY -", sizeof line - n);
    }
    gfx_text(&font_body, 4, 22, line, INK_SET);
    copy_str(line, verbs[ui.pick], sizeof line);
    n = 0;
    while (line[n]) ++n;
    n += fmt_int(line + n, ui.copy_dst + 1, 0);
    line[n++] = ' ';
    copy_str(line + n, ui.valid[ui.copy_dst] ? ui.names[ui.copy_dst] : "- EMPTY -", sizeof line - n);
    gfx_fill(0, 28, 128, 11, INK_SET);
    gfx_text(&font_body, 4, 37, line, INK_CLEAR);
    gfx_text(&font_small, 2, 58, "DATA SLOT  SAVE OK  FREQ NO", INK_SET);
}

static void draw_learning(void)
{
    char line[32];
    gfx_fill(6, 18, 116, 30, INK_CLEAR);
    gfx_rect(6, 18, 116, 30, INK_SET);
    gfx_text(&font_body, 10, 29, "MOVE A MIDI CC", INK_SET);
    copy_str(line, "FOR ", sizeof line);
    copy_str(line + 4, model_param_name(selected_model(), (param_id)midi_map_learning()), sizeof line - 4);
    gfx_text(&font_small, 10, 38, line, INK_SET);
    gfx_text(&font_small, 10, 45, "FREQ = CANCEL", INK_SET);
}

void ui_midi_program(int program)
{
    if (program < 0 || program > 127) return;
    ui_remote_set_param(P_WAVE_A, param_from_value(P_WAVE_A, (float)program));
}

void ui_midi_learned(int id, unsigned cc)
{
    char text[24];
    copy_str(text, "CC ", sizeof text);
    int n = 3 + fmt_int(text + 3, (int)cc, 0);
    copy_str(text + n, " > ", sizeof text - n);
    copy_str(text + n + 3, model_param_name(selected_model(), (param_id)id), sizeof text - n - 3);
    say(text);
}

/* Change page (X/MOD, Y/MOD, overview): leave sub-views, slide, remember it. */
static void goto_page(int page)
{
    page = (page + PAGE_COUNT) % PAGE_COUNT;
    if (page == (int)ui.page) return;
    int d = page - (int)ui.page;                            /* shortest way round the cycle */
    if (d > PAGE_COUNT / 2) d -= PAGE_COUNT;
    if (d < -PAGE_COUNT / 2) d += PAGE_COUNT;
    ui.slide_dir = d > 0 ? 1 : -1;
    ui.slide_step = settings_slide() ? 3 : 0;      /* SYSTEM > PAGE SLIDE */
    ui.editing = 0;
    ui.route_open = 0;
    ui.steps_open = 0;
    ui.filter = FILTER_NONE;
    ui.page = (page_id)page;
}

static void assign_open(void);
static void open_param_routes(void);

static void run_action(action_id a)
{
    item it;
    char text[24];
    ui.menu = MENU_NONE;
    switch (a) {
    case ACT_SAVE_CURRENT: do_save(ui.slot); break;
    case ACT_SAVE_HERE: {
        int s = ui.focus[PAGE_PATCH];
        if (ui.valid[s] && s != ui.slot) {
            copy_str(text, "OVERWRITE ", sizeof text);
            text[10] = (char)('0' + (s + 1) / 10); text[11] = (char)('0' + (s + 1) % 10); text[12] = '?'; text[13] = 0;
            ask(ACT_SAVE_HERE, text);
            return;
        }
        do_save(s);
        break;
    }
    case ACT_RESET_PARAM:
        if (ui.page == PAGE_PLAY && ui.play_param < 4) set_param(play_cycle[ui.play_param], param_default_norm(play_cycle[ui.play_param]));
        else if (ui.page == PAGE_PLAY) settings_set_master(100);
        else if (focused_item(&it) && it.kind == ITEM_PARAM) set_param((param_id)it.arg, param_default_norm((param_id)it.arg));
        break;
    case ACT_INIT_PATCH: ask(ACT_INIT_PATCH, "INIT PATCH?"); return;
    case ACT_RENAME:
        ui.renaming = 1;
        ui.ren_pos = 0;
        for (int i = 0; i < PATCH_NAME_LEN; ++i) ui.ren_name[i] = ' ';
        for (int i = 0; i < PATCH_NAME_LEN && ui.current.name[i]; ++i) ui.ren_name[i] = ui.current.name[i];
        ui.ren_name[PATCH_NAME_LEN] = 0;
        break;
    case ACT_COPY_TO: start_pick(PICK_COPY, pick_source()); break;
    case ACT_MOVE_TO: start_pick(PICK_MOVE, pick_source()); break;
    case ACT_SWAP_WITH: start_pick(PICK_SWAP, pick_source()); break;
    case ACT_SAVE_AS: start_pick(PICK_SAVE_AS, ui.slot); break;
    case ACT_MORPH_TO: start_pick(PICK_MORPH, ui.slot); break;
    case ACT_COMPARE: {
        static patch saved;
        if (patch_load((unsigned)ui.slot, &saved)) { say("NOTHING SAVED"); break; }
        if (!load_sound_wait(&saved.sound)) { say("BUSY, TRY AGAIN"); break; }
        morph_sync(&saved.sound);
        ui.comparing = 1;
        break;
    }
    case ACT_REVERT: ask(ACT_REVERT, "REVERT TO SAVED?"); return;
    case ACT_DELETE_SLOT:
        copy_str(text, "DELETE SLOT ", sizeof text);
        text[12] = (char)('0' + (ui.focus[PAGE_PATCH] + 1) / 10); text[13] = (char)('0' + (ui.focus[PAGE_PATCH] + 1) % 10);
        text[14] = '?'; text[15] = 0;
        ask(ACT_DELETE_SLOT, text);
        return;
    case ACT_LOAD_SOUND:
        if (ui.dirty) { ask(ACT_LOAD_SOUND, "DISCARD EDITS?"); return; }
        do_load_sound(ui.focus[PAGE_PATCH]);
        break;
    case ACT_MIDI_LEARN:
        midi_map_learn(ui.action_param);
        break;
    case ACT_MIDI_FORGET:
        midi_map_forget(ui.action_param);
        say("CC FORGOTTEN");
        break;
    case ACT_ROUTES_HERE:
        ui.route_list_n = routes_to(ui.action_param, ui.route_list);
        ui.route_list_focus = 0;
        ui.menu_top = 0;
        ui.menu = MENU_ROUTES;
        return;
    case ACT_ADD_ROUTE: {
        unsigned src = ui.page == PAGE_LFO ? (unsigned)(SRC_LFO1 + ui.lfo_sel) : ui.page == PAGE_ENV ? (unsigned)(SRC_ENV1 + ui.env_sel) :
                       ui.filter == FILTER_X ? SRC_JOY_X : ui.filter == FILTER_Y ? SRC_JOY_Y : 0;
        add_route(src);
        break;
    }
    case ACT_DELETE_ROUTE: {
        mod_route empty = {0};
        push_route(ui.route_slot, &empty);
        ui.route_open = 0;
        say("ROUTE DELETED");
        break;
    }
    case ACT_UNDO_ROUTES: undo_routes(); break;
    case ACT_ASSIGN: assign_open(); break;
    case ACT_REMOVE_ROUTE: {
        mod_route empty = {0};
        undo_save();
        if (!push_route(ui.menu_arg[ui.menu_focus], &empty)) { say("BUSY, TRY AGAIN"); break; }
        say("ROUTE REMOVED");
        if (routes_to(ui.action_param, 0)) open_param_routes();      /* stay for the next one */
        break;
    }
    case ACT_DEFAULT_CONTROLS: ask(a, "DEFAULT CONTROLS?"); return;
    case ACT_CLEAR_JOY: case ACT_CLEAR_FMKNOB: case ACT_CLEAR_JACKS: case ACT_CLEAR_LFOS:
    case ACT_CLEAR_ENVS: case ACT_CLEAR_SEQ: case ACT_CLEAR_OFF: case ACT_CLEAR_ALL: case ACT_CLEAR_HERE: {
        int count = tidy_count(a);
        copy_str(text, "CLEAR ", sizeof text);
        int n = 6 + fmt_int(text + 6, count, 0);
        copy_str(text + n, count == 1 ? " ROUTE?" : " ROUTES?", sizeof text - (unsigned)n);
        ask(a, text);
        return;
    }
    case ACT_ROUTE_DETAILS:
        ui.route_open = 1;
        ui.route_focus = ui.route_top = 0;
        break;
    case ACT_TOGGLE_ROUTE: {
        mod_route r = *route(ui.route_slot);
        r.enabled = !r.enabled;
        if (!push_route(ui.route_slot, &r)) say("WOULD LOOP");
        break;
    }
    default: break;
    }
}

static void confirm(void)
{
    ui.menu = MENU_NONE;
    if (ui.confirm_action == ACT_SAVE_HERE) do_save(ui.focus[PAGE_PATCH]);
    else if (ui.confirm_action == ACT_INIT_PATCH) {
        static patch p;
        patch_init_default(&p);
        if (load_sound_wait(&p.sound)) { ui.current = p; ui.dirty = 1; ui.route_open = 0; morph_sync(&p.sound); say("INIT PATCH"); }
    } else if (ui.confirm_action == ACT_LOAD_DISCARD) do_load(ui.focus[PAGE_PATCH]);
    else if (ui.confirm_action == ACT_LOAD_SOUND) do_load_sound(ui.focus[PAGE_PATCH]);
    else if (ui.confirm_action == ACT_COPY_TO) do_copy(ui.copy_src, ui.copy_dst);
    else if (ui.confirm_action == ACT_MOVE_TO) do_move(ui.copy_src, ui.copy_dst);
    else if (ui.confirm_action == ACT_SAVE_AS) do_save(ui.copy_dst);
    else if (ui.confirm_action == ACT_REVERT) do_load(ui.slot);
    else if (ui.confirm_action == ACT_DELETE_SLOT) do_delete(ui.focus[PAGE_PATCH]);
    else if (ui.confirm_action == ACT_MAP_FORGET) { midi_map_forget(ui.map_param); ui.menu = MENU_MIDIMAP; say("CC FORGOTTEN"); }
    else if (ui.confirm_action >= ACT_DEFAULT_CONTROLS) tidy_run(ui.confirm_action);
}

/* ---------- input ---------- */

static int step(int value, int raw, int lo, int hi)
{
    value += (raw > 0) - (raw < 0);
    return value < lo ? lo : (value > hi ? hi : value);
}

static void edit_route_field(int steps)
{
    if (!steps) return;
    mod_route r = *route(ui.route_slot);
    switch ((route_field)ui.route_focus) {
    case RF_SOURCE: {
        int s = (int)r.source;
        do { s = (s + (steps > 0 ? 1 : -1) + SRC_COUNT) % SRC_COUNT; } while (s == SRC_NONE);
        r.source = (uint8_t)s;
        break;
    }
    case RF_DEST: r.dest = (uint8_t)next_modulatable(r.dest, steps > 0 ? 1 : -1); break;
    case RF_DEPTH: r.depth = clampf(r.depth + (float)steps * 0.005f, -1.0f, 1.0f); break;
    case RF_OFFSET: r.offset = clampf(r.offset + (float)steps * 0.005f, -1.0f, 1.0f); break;
    default: r.enabled = !r.enabled; break;
    }
    if (!push_route(ui.route_slot, &r)) say("WOULD LOOP");
}

static void handle_route_editor(const control_events *e)
{
    if (!ui.editing) {
        ui.route_focus = step(ui.route_focus, e->encoder_raw, 0, RF_COUNT - 1);
        if (e->press[BTN_SAVE] == PRESS_SHORT) {
            if (ui.route_focus == RF_ACTIVE) edit_route_field(1);
            else { ui.editing = 1; ui.route_before = *route(ui.route_slot); }
        }
        if (e->press[BTN_FREQ] == PRESS_SHORT) ui.route_open = 0;
        return;
    }
    edit_route_field(e->encoder);
    if (e->press[BTN_SAVE] == PRESS_SHORT) ui.editing = 0;
    if (e->press[BTN_FREQ] == PRESS_SHORT) {
        push_route(ui.route_slot, &ui.route_before);
        ui.editing = 0;
        say("CANCELLED");
    }
}

/* ---------- CALIBRATE X/Y OUT ----------
 * With X (then Y) OUT patched into V/OCT IN: two DAC codes are output in
 * turn and each is measured through the calibrated V/OCT input (128 readings
 * after a short settle); the two points give codes per volt and the code for
 * 0 V. Needs the V/OCT input calibrated first. */
static void outcal_handle(const control_events *e)
{
    static const uint16_t codes[2] = {2400, 3600};
    if (e->press[BTN_FREQ] == PRESS_SHORT) {
        engine_xy_override(0, -1); engine_xy_override(1, -1);
        ui.outcal = 0;
        return;
    }
    if ((ui.outcal == 1 || ui.outcal == 3) && e->press[BTN_SAVE] == PRESS_SHORT && calibration_valid(ui.oc_vin)) {
        ++ui.outcal; ui.oc_phase = 0; ui.oc_wait = 0; ui.cal_error = 0;
    }
    if (ui.outcal != 2 && ui.outcal != 4) return;
    int ch = ui.outcal == 2 ? 0 : 1, which = ui.oc_phase / 2;
    engine_xy_override(ch, codes[which]);
    if (!(ui.oc_phase & 1)) {                          /* settle ~0.3 s */
        if (++ui.oc_wait >= 15) { ++ui.oc_phase; ui.oc_wait = 0; ui.cal_sum = 0; ui.cal_count = 0; ui.cal_min = 65535; ui.cal_max = 0; }
        return;
    }
    uint16_t v = analog_scan_adc2();
    ui.cal_sum += v;
    if (v < ui.cal_min) ui.cal_min = v;
    if (v > ui.cal_max) ui.cal_max = v;
    if (++ui.cal_count < 128) return;
    engine_xy_override(ch, -1);
    float mean = (float)ui.cal_sum / 128.0f;
    if (ui.cal_min < 128u || ui.cal_max > 65407u) { ui.cal_error = "INPUT CLIPPED"; ui.outcal = ch ? 3 : 1; return; }
    ui.oc_v[which] = calibration_semitones(ui.oc_vin, (uint16_t)(mean + 0.5f)) / 12.0f;    /* volts */
    if (++ui.oc_phase < 4) return;
    if (!outcal_solve(&ui.oc, ch, (float)codes[0], ui.oc_v[0], (float)codes[1], ui.oc_v[1])) {
        ui.cal_error = "NO SIGNAL: CHECK PATCH"; ui.outcal = ch ? 3 : 1; return;
    }
    if (!ch) { ui.outcal = 3; return; }
    if (outcal_save(&ui.oc)) { ui.cal_error = "SAVE FAILED"; ui.outcal = 3; return; }
    engine_set_out_calibration(&ui.oc);
    ui.outcal = 5;
}

/* ---------- ASSIGN: hold Y/MOD on a parameter, move a control ----------
 * The control that moves (joystick axis, X / Y / FM IN, FM knob) becomes the
 * source; DATA picks any source instead (LFOs, envelopes, SEQ). Nothing
 * changes until SAVE (add) or X/MOD (replace: the source's other routes go).
 * A diagonal joystick push on a parameter with a partner (X / Y, TIMBRE /
 * COLOR, WAVE A / B, C / D, CUTOFF / RES) assigns both axes. */

static const uint8_t learn_sources[6] = {SRC_JOY_X, SRC_JOY_Y, SRC_X_IN, SRC_Y_IN, SRC_FM_IN, SRC_FM_KNOB};
static const uint8_t assign_pairs[][2] = {
    {P_VEC_X, P_VEC_Y}, {P_TIMBRE, P_COLOR}, {P_WAVE_A, P_WAVE_B}, {P_WAVE_C, P_WAVE_D}, {P_FILTER_CUTOFF, P_FILTER_RES},
};
#define ASSIGN_PAIRS ((int)(sizeof assign_pairs / sizeof assign_pairs[0]))

static int pair_of(int id)
{
    for (int k = 0; k < ASSIGN_PAIRS; ++k) if (assign_pairs[k][0] == id || assign_pairs[k][1] == id) return k;
    return -1;
}

/* The routes ASSIGN would make: sources and destinations; returns 1 or 2. */
static int assign_targets(unsigned *src, int *dst)
{
    int k = ui.as_pair ? pair_of(ui.as_dest) : -1;
    if (k < 0) { src[0] = (unsigned)ui.as_src; dst[0] = ui.as_dest; return 1; }
    src[0] = SRC_JOY_X; dst[0] = assign_pairs[k][0];
    src[1] = SRC_JOY_Y; dst[1] = assign_pairs[k][1];
    return 2;
}

/* Routes REPLACE would remove: from the chosen source(s) to anything else
   (into = 0), or into the destination(s) from any other source (into = 1).
   *first gets one of them (its destination, or its source). */
static int assign_others(int into, int *first)
{
    unsigned src[2]; int dst[2], n = assign_targets(src, dst), count = 0;
    for (int s = 0; s < MOD_ROUTES; ++s) {
        if (!route_used(s)) continue;
        const mod_route *r = route(s);
        int hit = 0;
        for (int k = 0; k < n; ++k) {
            int same_src = r->source == src[k], same_dst = r->dest == dst[k];
            if (into ? same_dst && !same_src : same_src && !same_dst) hit = 1;
            if (r->source == src[k] && r->dest == dst[k]) { hit = 0; break; }   /* the route itself stays */
        }
        if (hit) { if (!count) *first = into ? r->source : r->dest; ++count; }
    }
    return count;
}

static void assign_open(void)
{
    int p = focused_param();
    const param_desc *d = p >= 0 ? param_get((param_id)p) : 0;
    if (!d) { say("NO PARAMETER HERE"); return; }
    if (!d->modulatable) { say("NOT ROUTABLE"); return; }
    ui.editing = 0;                                          /* an edit keeps its value, as on SAVE */
    ui.assigning = 1;
    ui.as_dest = p;
    ui.as_src = ui.as_pair = ui.as_frames = ui.as_busy = 0;
}

/* Hold Y/MOD on a parameter: ASSIGN..., REMOVE <source> for each route into
   it (undoable, no confirm), CLEAR ALL HERE, UNDO ROUTES. With no routes and
   nothing to undo it goes straight to ASSIGN. */
static void open_param_routes(void)
{
    static char title[24];
    int p = focused_param();
    const param_desc *d = p >= 0 ? param_get((param_id)p) : 0;
    if (!d) { say("NO PARAMETER HERE"); return; }
    if (!d->modulatable) { say("NOT ROUTABLE"); return; }
    int list[MOD_ROUTES], n = routes_to(p, list);
    if (!n && !ui.undo_ok) { assign_open(); return; }
    ui.editing = 0;
    ui.action_param = p;
    copy_str(title, "ROUTES: ", sizeof title);
    copy_str(title + 8, model_param_name(selected_model(), (param_id)p), sizeof title - 8);
    ui.menu = MENU_ACTIONS;
    ui.menu_title = title;
    ui.menu_count = 0;
    ui.menu_focus = ui.menu_top = 0;
    add_action(ACT_ASSIGN);
    for (int k = 0; k < n && ui.menu_count < MENU_MAX; ++k) { ui.menu_arg[ui.menu_count] = (uint8_t)list[k]; ui.menu_items[ui.menu_count++] = ACT_REMOVE_ROUTE; }
    if (n > 1) add_action(ACT_CLEAR_HERE);
    if (ui.undo_ok) add_action(ACT_UNDO_ROUTES);
}

static void assign_commit(int replace)
{
    unsigned src[2]; int dst[2], n = assign_targets(src, dst), slot = -1;
    undo_save();
    ui.assigning = 0;
    for (int k = 0; k < n; ++k) {
        mod_route empty = {0};
        /* REPLACE: afterwards the control drives only this parameter and the
           parameter follows only this control. */
        if (replace)
            for (int s = 0; s < MOD_ROUTES; ++s) {
                const mod_route *r = route(s);
                if (!route_used(s) || (r->source == src[k]) == (r->dest == (unsigned)dst[k])) continue;
                if (n == 2 && (r->source == src[k ^ 1] && r->dest == (unsigned)dst[k ^ 1])) continue;   /* the other axis */
                if (!push_route(s, &empty)) { say("BUSY, TRY AGAIN"); return; }
            }
        slot = find_route(src[k], (unsigned)dst[k]);
        mod_route r = {1, (uint8_t)src[k], (uint8_t)dst[k], 0.5f, 0.0f};
        if (slot >= 0) { r = *route(slot); r.enabled = 1; }
        else if ((slot = free_route()) < 0) { say("ALL 16 ROUTES USED"); return; }
        if (!push_route(slot, &r)) { say("WOULD LOOP"); return; }
    }
    if (n == 2) { say("JOYSTICK ASSIGNED"); return; }
    ui.route_open = 1;                                       /* straight to its depth */
    ui.route_slot = slot;
    ui.route_focus = RF_DEPTH;
    ui.route_top = 0;
    ui.editing = 1;
    ui.route_before = *route(slot);
}

static void handle_assign(const control_events *e)
{
    static engine_status st;
    engine_get_status(&st);
    float v[6], jx, jy;
    engine_joystick_raw(&jx, &jy);
    for (int k = 0; k < 6; ++k) v[k] = k == 0 ? jx : k == 1 ? jy : st.source[learn_sources[k]];
    if (ui.as_frames < 15) {
        /* First 0.3 s: sources already moving (an LFO into a jack) are left
           to DATA; the rest are measured from where they rest. */
        for (int k = 0; k < 6; ++k) {
            if (!ui.as_frames || v[k] < ui.as_lo[k]) ui.as_lo[k] = v[k];
            if (!ui.as_frames || v[k] > ui.as_hi[k]) ui.as_hi[k] = v[k];
        }
        if (++ui.as_frames == 15)
            for (int k = 0; k < 6; ++k) {
                if (ui.as_hi[k] - ui.as_lo[k] > 0.1f) ui.as_busy |= 1 << k;
                ui.as_lo[k] = v[k];
            }
    } else {
        int pick = -1;
        float best = 0.3f, d[6];
        for (int k = 0; k < 6; ++k) {
            d[k] = fabsf_fast(v[k] - ui.as_lo[k]) * (k == 5 ? 2.0f : 1.0f);   /* FM knob is 0..1 */
            if (!(ui.as_busy & (1 << k)) && d[k] > best) { best = d[k]; pick = k; }
        }
        if (pick >= 0) {
            ui.as_pair = pick < 2 && d[0] > 0.3f && d[1] > 0.3f && pair_of(ui.as_dest) >= 0;
            ui.as_src = ui.as_pair ? SRC_JOY_X : learn_sources[pick];
        }
    }
    if (e->encoder_raw) {                                    /* DATA: any source, in grid order */
        int i = 0;
        while (i < GRID_SOURCES && grid_sources[i] != ui.as_src) ++i;
        i = i < GRID_SOURCES ? step(i, e->encoder_raw, 0, GRID_SOURCES - 1) : 0;
        ui.as_src = grid_sources[i];
        ui.as_pair = 0;
        for (int k = 0; k < 6; ++k) ui.as_lo[k] = v[k];      /* a control has to move again to take over */
    }
    int first;
    if (e->press[BTN_SAVE] == PRESS_SHORT && ui.as_src) assign_commit(0);
    else if (e->press[BTN_XMOD] == PRESS_SHORT && ui.as_src && (assign_others(0, &first) || assign_others(1, &first))) assign_commit(1);
    else if (e->press[BTN_FREQ] == PRESS_SHORT) { ui.assigning = 0; say("CANCELLED"); }
}

/* ASSIGN as an overlay box over the page, in the actions menu's shape: title
   (small), the source as the focused row, then what SAVE / X/MOD do. */
static void draw_assign(void)
{
    char line[40];
    int sel = selected_model(), first = 0;
    unsigned src[2]; int dst[2], n = assign_targets(src, dst);
    const int x0 = 10, y0 = 1, w = 108, h = 62;
    gfx_fill(x0, y0, w, h, INK_CLEAR);
    gfx_rect(x0, y0, w, h, INK_SET);
    copy_str(line, "ASSIGN TO ", sizeof line);
    copy_str(line + 10, model_param_name(sel, (param_id)dst[0]), sizeof line - 10);
    if (n == 2) {                                            /* TO VECTOR X+VECTOR Y */
        copy_str(line, "TO ", sizeof line);
        copy_str(line + 3, model_param_name(sel, (param_id)dst[0]), sizeof line - 3);
        int k = 0;
        while (line[k]) ++k;
        line[k++] = '+';
        copy_str(line + k, model_param_name(sel, (param_id)dst[1]), sizeof line - (unsigned)k);
    }
    gfx_text(&font_small, x0 + 4, y0 + 7, line, INK_SET);
    gfx_fill(x0 + 2, y0 + 10, w - 4, 9, INK_SET);            /* the source, as the focused row */
    gfx_text(&font_body, x0 + 5, y0 + 18, !ui.as_src ? "MOVE A CONTROL" : n == 2 ? "JOY X + Y" : mod_source_name((mod_source)ui.as_src), INK_CLEAR);
    int y = y0 + 27;
    if (!ui.as_src) {
        gfx_text(&font_small, x0 + 4, y, "JOYSTICK, KNOB OR CV", INK_SET);
        gfx_text(&font_small, x0 + 4, y + 8, "OR TURN DATA", INK_SET);
        gfx_text(&font_small, x0 + 4, y0 + h - 4, "FREQ = CANCEL", INK_SET);
        return;
    }
    /* What REPLACE would remove: the control's other routes, then other
       sources into this parameter. */
    int any = 0;
    for (int into = 0; into < 2; ++into) {
        int count = assign_others(into, &first);
        if (!count) continue;
        any = 1;
        copy_str(line, into ? "FROM " : "DRIVES ", sizeof line);
        int k = into ? 5 : 7;
        copy_str(line + k, into ? mod_source_name((mod_source)first) : model_param_name(sel, (param_id)first), sizeof line - (unsigned)k);
        if (count > 1) {
            while (line[k]) ++k;
            line[k++] = ' '; line[k++] = '+'; k += fmt_int(line + k, count - 1, 0); line[k] = 0;
        }
        gfx_text(&font_small, x0 + 4, y, line, INK_SET);
        y += 8;
    }
    int exists = n == 1 && find_route(src[0], (unsigned)dst[0]) >= 0;
    if (any) {
        gfx_text(&font_small, x0 + 4, y, "SAVE = ADD", INK_SET);
        gfx_text(&font_small, x0 + 4, y + 8, "X/MOD = REPLACE", INK_SET);
    } else {
        gfx_text(&font_small, x0 + 4, y, exists ? "SAVE = DEPTH" : free_route() < 0 ? "ALL 16 ROUTES USED"
                                         : n == 2 ? "SAVE = BOTH AXES" : "SAVE = ASSIGN", INK_SET);
    }
    gfx_text(&font_small, x0 + 4, y0 + h - 4, "FREQ = CANCEL", INK_SET);
}

void ui_app_handle(const control_events *e)
{
    if (ui.message_frames) --ui.message_frames;
    /* The joystick drives the MOD grid cursor while X/MOD + Y/MOD are held
       there; the engine then holds the sound's joystick and takes it back
       softly afterwards. */
    engine_joystick_hold(ui.assigning || (ui.page == PAGE_MOD && !ui.route_open && ui.menu == MENU_NONE &&
                                          e->held[BTN_XMOD] && e->held[BTN_YMOD]));

    if (ui.outcal) { outcal_handle(e); return; }
    if (ui.calibrating) {
        if (e->press[BTN_FREQ] == PRESS_SHORT) { ui.calibrating = 0; return; }
        if (!ui.cal_sampling && e->press[BTN_SAVE] == PRESS_SHORT && ui.calibrating < 3) {
            ui.cal_sampling = 1; ui.cal_count = 0; ui.cal_sum = 0;
            ui.cal_min = 65535; ui.cal_max = 0; ui.cal_error = 0;
        }
        if (ui.cal_sampling) {
            /* 256 readings: the mean is the result. Raw ADC noise is several
               hundred counts peak to peak, so steadiness is judged by the two
               half means agreeing (a moving input fails that), plus a loose
               peak-to-peak limit. */
            uint16_t v = analog_scan_adc2();
            ui.cal_sum += v;
            if (v < ui.cal_min) ui.cal_min = v;
            if (v > ui.cal_max) ui.cal_max = v;
            if (++ui.cal_count == 128) ui.cal_half = ui.cal_sum;
            if (ui.cal_count == 256) {
                ui.cal_sampling = 0;
                int drift = (int)(ui.cal_sum - ui.cal_half) - (int)ui.cal_half;   /* x128 */
                uint16_t mean = (uint16_t)((ui.cal_sum + 128u) / 256u);
                if (ui.cal_min < 128u || ui.cal_max > 65407u) ui.cal_error = "INPUT CLIPPED";
                else if (drift > 128 * 64 || drift < -128 * 64 || (unsigned)(ui.cal_max - ui.cal_min) > 8192u)
                    ui.cal_error = "UNSTABLE - RETRY";
                else if (ui.calibrating == 1) { ui.cal.one = mean; ui.calibrating = 2; }
                else {
                    ui.cal.three = mean;
                    if (!calibration_valid(ui.cal)) ui.cal_error = "SPAN TOO SMALL";
                    else if ((ui.cal_save_err = calibration_save(ui.cal)) != 0) {
                        static char msg[20] = "SAVE FAILED E";
                        msg[13] = "0123456789ABCDEF"[(ui.cal_save_err >> 4) & 15];
                        msg[14] = "0123456789ABCDEF"[ui.cal_save_err & 15];
                        msg[15] = 0;
                        ui.cal_error = msg;
                    }
                    else if (!engine_set_calibration(ui.cal)) ui.cal_error = "RESTART TO APPLY";
                    else ui.calibrating = 3;
                }
            }
        }
        return;
    }

    ++ui.frame;
    /* Y/MOD held on its own for 0.6 s (no DATA, no X/MOD yet): on the MOD
       page that opens TIDY ROUTES while still held. Y/MOD +
       DATA moves the grid rows only when DATA turns within that time. */
    int ymod_tidy = 0;
    if (e->held[BTN_YMOD]) {
        if (e->encoder_raw || e->held[BTN_XMOD]) ui.ymod_chord = 1;
        ymod_tidy = ++ui.ymod_frames == 30 && !ui.ymod_chord;
    } else {
        ui.ymod_frames = ui.ymod_chord = 0;
    }
    if (ui.popup_frames) --ui.popup_frames;
    if (!ui.editing) ui.popup_frames = 0;
    settings_set_last_slot(ui.slot);                 /* start here next time (saved when changed) */
    settings_set_last_page((int)ui.page);
    {
        /* Idle: dim after 2 min, screen saver after 10 (SYSTEM > SCREEN
           SAVER); any control wakes it, and the one that wakes the saver is
           not applied. */
        int any = e->encoder_raw != 0;
        for (int b = 0; b < BTN_COUNT; ++b) any |= e->press[b] != PRESS_NONE || e->held[b];
        unsigned saver_frames = settings_saver_seconds() * 50u;          /* UI frames are 20 ms */
        int was_saver = saver_frames && ui.idle_frames >= saver_frames;
        ui.idle_frames = any ? 0u : ui.idle_frames + 1u;
        if (any && was_saver) return;
    }
    if (ui.comparing) {                  /* any control goes back to the edited sound */
        int any = e->encoder_raw != 0;
        for (int b = 0; b < BTN_COUNT; ++b) any |= e->press[b] != PRESS_NONE;
        if (any) { compare_exit(); say("BACK TO EDITED"); }
        return;
    }
    if (ui.recording) { handle_recording(e); return; }
    if (ui.renaming) { handle_rename(e); return; }
    if (ui.picking) { handle_pick(e); return; }
    if (ui.morphing) { handle_morph(e); return; }
    if (ui.assigning) { handle_assign(e); return; }
    if (ui.steps_open && ui.menu == MENU_NONE && e->press[BTN_SAVE] != PRESS_LONG) { handle_steps(e); return; }
    if (midi_map_learning() >= 0 && e->press[BTN_FREQ] == PRESS_SHORT) { midi_map_learn(-1); say("CANCELLED"); return; }
    if (ui.menu == MENU_ROUTES) {
        ui.route_list_focus = step(ui.route_list_focus, e->encoder_raw, 0, ui.route_list_n - 1);
        if (e->press[BTN_SAVE] == PRESS_SHORT && ui.route_list_n > 0) {
            ui.menu = MENU_NONE;
            ui.route_open = 1;
            ui.route_slot = ui.route_list[ui.route_list_focus];
            ui.route_focus = ui.route_top = 0;
        } else if (e->press[BTN_FREQ] == PRESS_SHORT) ui.menu = MENU_NONE;
        return;
    }
    if (ui.menu == MENU_MIDIMAP) {
        unsigned cc; int prm, count = 0;
        while (midi_map_entry((unsigned)count, &cc, &prm)) ++count;
        ui.map_focus = step(ui.map_focus, e->encoder_raw, 0, count ? count - 1 : 0);
        if (e->press[BTN_SAVE] == PRESS_SHORT && midi_map_entry((unsigned)ui.map_focus, &cc, &prm)) {
            char text[24];
            copy_str(text, "FORGET CC ", sizeof text);
            int n = 10 + fmt_int(text + 10, (int)cc, 0);
            text[n++] = '?'; text[n] = 0;
            ui.map_param = prm;
            ask(ACT_MAP_FORGET, text);
        } else if (e->press[BTN_FREQ] == PRESS_SHORT) ui.menu = MENU_NONE;
        return;
    }
    if (ui.menu == MENU_CONFIRM) {
        if (e->press[BTN_SAVE] == PRESS_SHORT) confirm();
        else if (e->press[BTN_FREQ] == PRESS_SHORT) { ui.menu = ui.confirm_action == ACT_MAP_FORGET ? MENU_MIDIMAP : MENU_NONE; say("CANCELLED"); }
        return;
    }
    if (ui.menu == MENU_ACTIONS) {
        ui.menu_focus = step(ui.menu_focus, e->encoder_raw, 0, ui.menu_count - 1);
        if (e->press[BTN_SAVE] == PRESS_SHORT) run_action(ui.menu_items[ui.menu_focus]);
        else if (e->press[BTN_FREQ] == PRESS_SHORT) ui.menu = MENU_NONE;
        return;
    }
    /* Page overview: hold FREQ (or hold it and turn DATA); DATA picks,
       letting go of FREQ goes there. */
    if (ui.overview) {
        if (e->encoder_raw) ui.ov_cursor = step(ui.ov_cursor, e->encoder_raw, 0, PAGE_COUNT - 1);
        if (!e->held[BTN_FREQ]) { ui.overview = 0; goto_page(ui.ov_cursor); }
        return;
    }
    if (!ui.editing && e->held[BTN_FREQ] && (e->press[BTN_FREQ] == PRESS_LONG || e->encoder_raw)) {
        ui.overview = 1;
        ui.ov_cursor = step((int)ui.page, e->encoder_raw, 0, PAGE_COUNT - 1);
        return;
    }
    if (e->press[BTN_SAVE] == PRESS_LONG) {
        ui.editing = 0;
        open_actions();
        return;
    }
    {
        /* X/MOD / Y/MOD: next / previous page, also from inside an edit (the
           value stays as edited, like SAVE; an uncommitted MODEL choice is
           dropped, as it only applies on SAVE). */
        int next = e->press[BTN_XMOD] == PRESS_SHORT, prev = e->press[BTN_YMOD] == PRESS_SHORT;
        if (next || prev) { goto_page((int)ui.page + (next ? 1 : -1)); return; }
    }
    /* Not on the MOD page itself: there X/MOD and Y/MOD are held as
       modifiers (+ DATA, or both for the joystick), and a pause before turning
       DATA would count as a long press. Elsewhere: hold X/MOD = the MOD grid
       at the focused parameter's column, hold Y/MOD = ASSIGN to it. */
    if (ui.page != PAGE_MOD && !ui.route_open) {
        if (e->press[BTN_YMOD] == PRESS_LONG) { open_param_routes(); return; }
        if (!ui.editing && e->press[BTN_XMOD] == PRESS_LONG) {
            int p = focused_param();
            for (int c = 0; c < grid_dest_count; ++c) if (grid_dests[c] == p) ui.grid_col = c;
            ui.page = PAGE_MOD;
            return;
        }
    }
    if (ui.page == PAGE_MOD && ymod_tidy && !ui.route_open && !ui.editing) { open_tidy(); return; }
    if (ui.route_open) { handle_route_editor(e); return; }

    item items[40];
    int count = build_items(ui.page, items);
    switch (ui.page) {
    case PAGE_PLAY:
        /* SAVE: DATA's target: TIMBRE, COLOR, LEVEL, COARSE, MASTER (global). */
        if (e->press[BTN_SAVE] == PRESS_SHORT) ui.play_param = (ui.play_param + 1) % 5;
        if (ui.play_param < 4) edit_value(play_cycle[ui.play_param], e->encoder);
        else if (e->encoder) settings_set_master(settings_master() + e->encoder);
        break;
    case PAGE_MOD:
        handle_grid(e);
        break;
    case PAGE_SCOPE:
        /* SAVE: next view (WAV, SPC, VEC); DATA: zoom / speed. */
        ui.scope_zoom = step(ui.scope_zoom, e->encoder_raw, 0, 3);
        if (e->press[BTN_SAVE] == PRESS_SHORT) ui.scope_view = (ui.scope_view + 1) % 3;
        if (e->press[BTN_FREQ] == PRESS_SHORT) ui.page = PAGE_PLAY;
        break;
    case PAGE_PATCH:
        ui.focus[PAGE_PATCH] = step(ui.focus[PAGE_PATCH], e->encoder_raw, 0, PATCH_SLOTS - 1);
        if (e->press[BTN_SAVE] == PRESS_SHORT) {
            int s = ui.focus[PAGE_PATCH];
            if (!ui.valid[s]) say("EMPTY SLOT");
            else if (ui.dirty) ask(ACT_LOAD_DISCARD, "DISCARD EDITS?");
            else do_load(s);
        }
        if (e->press[BTN_FREQ] == PRESS_SHORT) ui.page = PAGE_PLAY;
        break;
    default: {
        if (!count) { if (e->press[BTN_FREQ] == PRESS_SHORT) ui.page = PAGE_PLAY; break; }
        int *focus = &ui.focus[ui.page];
        if (*focus >= count) *focus = count - 1;
        item it = items[*focus];
        if (!ui.editing) {
            *focus = step(*focus, e->encoder_raw, 0, count - 1);
            if (e->press[BTN_SAVE] == PRESS_SHORT) {
                if (it.kind == ITEM_ROUTE) { ui.route_open = 1; ui.route_slot = it.arg; ui.route_focus = ui.route_top = 0; }
                else if (it.kind == ITEM_ADD) add_route(it.arg);
                else if (it.kind == ITEM_RECORD) start_recording(it.arg);
                else if (it.kind == ITEM_SELECT || it.kind == ITEM_INPUT) ui.editing = 1;
                else if (it.kind == ITEM_CALIBRATE && it.arg) {
                    ui.outcal = 1; ui.cal_error = 0;
                    outcal_load(&ui.oc);
                    if (!calibration_load(&ui.oc_vin)) ui.cal_error = "CALIBRATE V/OCT FIRST";
                }
                else if (it.kind == ITEM_CALIBRATE) { ui.calibrating = 1; ui.cal_sampling = 0; ui.cal_error = 0; }
                else if (it.kind == ITEM_USB || it.kind == ITEM_INFO) { }
                else if (it.kind == ITEM_SETTING) ui.editing = 1;
                else if (it.kind == ITEM_STEPS) { ui.steps_open = 1; ui.step_editing = 0; }
                else if (it.kind == ITEM_MIDIMAP) { ui.menu = MENU_MIDIMAP; ui.map_focus = ui.menu_top = 0; }
                else { ui.editing = 1; ui.edit_before = engine_base[it.arg]; ui.model_candidate = engine_base[P_MODEL]; }
            }
            if (e->press[BTN_FREQ] == PRESS_SHORT) { ui.filter = FILTER_NONE; ui.page = PAGE_PLAY; }
        } else if (it.kind == ITEM_SETTING) {
            if (e->encoder_raw) {
                if (it.arg == SETTING_CHANNEL) settings_set_midi_channel(step(settings_midi_channel(), e->encoder_raw, 0, 16));
                else if (it.arg == SETTING_CLOCK_OUT) settings_set_clock_out(e->encoder_raw > 0);
                else if (it.arg == SETTING_OUTPUT) settings_set_output_mode(step(settings_output_mode(), e->encoder_raw, 0, OUTPUT_MODE_COUNT - 1));
                else if (it.arg == SETTING_BRIGHTNESS) settings_set_brightness(settings_brightness() + e->encoder);   /* 1 % steps, accelerated */
                else if (it.arg == SETTING_SAVER) settings_set_saver(settings_saver() + e->encoder);   /* accelerated */
                else if (it.arg == SETTING_POPUP) settings_set_popup(e->encoder_raw > 0);
                else if (it.arg == SETTING_GATE) settings_set_level_env(step(settings_level_env(), e->encoder_raw, 0, LEVEL_ENV_MODES - 1));
                else if (it.arg == SETTING_GATE_IN) settings_set_gate_mode(step(settings_gate_mode(), e->encoder_raw, 0, GATE_MODES - 1));
                else settings_set_slide(e->encoder_raw > 0);
            }
            if (e->press[BTN_SAVE] == PRESS_SHORT || e->press[BTN_FREQ] == PRESS_SHORT) ui.editing = 0;
        } else if (it.kind == ITEM_INPUT) {
            ui.input_sel = step(ui.input_sel, e->encoder_raw, 0, INPUT_COUNT - 1);
            if (e->press[BTN_SAVE] == PRESS_SHORT || e->press[BTN_FREQ] == PRESS_SHORT) ui.editing = 0;
        } else if (it.kind == ITEM_SELECT) {
            int *sel = ui.page == PAGE_LFO ? &ui.lfo_sel : &ui.env_sel;
            *sel = step(*sel, e->encoder_raw, 0, 3);
            if (e->press[BTN_SAVE] == PRESS_SHORT || e->press[BTN_FREQ] == PRESS_SHORT) ui.editing = 0;
        } else if (it.kind == ITEM_PARAM && it.arg == P_MODEL) {
            /* Model changes are committed deliberately with SAVE. */
            /* DATA steps through models in group order; SAVE held + DATA
               jumps to the first model of the next / previous group. */
            if (e->encoder_raw) {
                int m = (int)param_to_value(P_MODEL, ui.model_candidate), dir = e->encoder_raw > 0 ? 1 : -1;
                if (e->held[BTN_SAVE]) {
                    int g = model_group(m) + dir;
                    m = model_group_first(g < 0 ? 0 : (g >= MODEL_GROUPS ? MODEL_GROUPS - 1 : g));
                } else {
                    m = model_at(model_position(m) + dir);
                }
                ui.model_candidate = param_from_value(P_MODEL, (float)m);
                ui.popup_param = P_MODEL;
                ui.popup_frames = 60;
            }
            if (e->press[BTN_SAVE] == PRESS_SHORT) {
                set_param(P_MODEL, ui.model_candidate);
                ui.editing = 0;
            }
            if (e->press[BTN_FREQ] == PRESS_SHORT) ui.editing = 0;
        } else {
            edit_value((param_id)it.arg, e->encoder);
            if (e->encoder) { ui.popup_param = it.arg; ui.popup_frames = 60; }
            if (e->press[BTN_SAVE] == PRESS_SHORT) ui.editing = 0;
            if (e->press[BTN_FREQ] == PRESS_SHORT) {
                engine_base[it.arg] = ui.edit_before;
                ui.current.sound.base[it.arg] = ui.edit_before;
                ui.editing = 0;
                say("CANCELLED");
            }
        }
        break;
    }
    }
}

/* ---------- drawing ---------- */

static void draw_play(void)
{
    static engine_status st;
    static ui_view view;
    engine_get_status(&st);
    view.patch_number = ui.slot + 1;
    view.patch_name = ui.current.name;
    view.dirty = ui.dirty;
    view.base = (const float *)engine_base;
    view.mod = st.dest;
    view.source = st.source;
    view.routes = st.routes;
    view.encoder_param = ui.play_param < 4 ? play_cycle[ui.play_param] : P_COUNT;   /* P_COUNT: MASTER */
    view.master = settings_master();
    engine_preview_wave(view.wave, UI_WAVE_POINTS);
    ui_draw_play(&view);
}

static void draw_generator_graph(void)
{
    static engine_status st;
    engine_get_status(&st);
    item items[40];
    int count = build_items(ui.page, items), f = ui.focus[ui.page];
    param_id focused = (f < count && items[f].kind == ITEM_PARAM) ? (param_id)items[f].arg : P_COUNT;
    if (ui.page == PAGE_LFO) {
        int n = ui.lfo_sel;
        graph_lfo g = {
            .shape = (lfo_shape)param_to_value(LFO_PARAM(n, P_LFO1_SHAPE), engine_base[LFO_PARAM(n, P_LFO1_SHAPE)]),
            .width = param_to_value(LFO_PARAM(n, P_LFO1_WIDTH), engine_base[LFO_PARAM(n, P_LFO1_WIDTH)]) * 0.01f,
            .phase_offset = param_to_value(LFO_PARAM(n, P_LFO1_PHASE), engine_base[LFO_PARAM(n, P_LFO1_PHASE)]) / 360.0f,
            .motion = &ui.current.sound.motion[n],
            .axis = (int)param_to_value(LFO_PARAM(n, P_LFO1_AXIS), engine_base[LFO_PARAM(n, P_LFO1_AXIS)]),
            .live_phase = st.lfo_phase[n],
        };
        graph_lfo_draw(0, 10, 128, 18, &g);
    } else {
        int n = ui.env_sel;
        param_id a = ENV_PARAM(n, P_ENV1_ATTACK), d = ENV_PARAM(n, P_ENV1_DECAY);
        param_id s = ENV_PARAM(n, P_ENV1_SUSTAIN), r = ENV_PARAM(n, P_ENV1_RELEASE);
        graph_env g = {
            .mode = (env_mode)param_to_value(ENV_PARAM(n, P_ENV1_MODE), engine_base[ENV_PARAM(n, P_ENV1_MODE)]),
            .attack = param_to_value(a, engine_base[a]), .decay = param_to_value(d, engine_base[d]),
            .sustain = param_to_value(s, engine_base[s]) * 0.01f, .release = param_to_value(r, engine_base[r]),
            .curve = param_to_value(ENV_PARAM(n, P_ENV1_CURVE), engine_base[ENV_PARAM(n, P_ENV1_CURVE)]) * 0.01f,
            .attack_norm = engine_base[a], .decay_norm = engine_base[d], .release_norm = engine_base[r],
            .motion = &ui.current.sound.motion[4 + n],
            .axis = (int)param_to_value(ENV_PARAM(n, P_ENV1_AXIS), engine_base[ENV_PARAM(n, P_ENV1_AXIS)]),
            .highlight = focused == a ? 0 : focused == d ? 1 : focused == s ? 2 : focused == r ? 3 : -1,
            .stage = (env_stage)st.env_stage[n], .t = st.env_t[n],
            .level = st.source[SRC_ENV1 + n], .active = st.env_motion_active[n],
        };
        graph_env_draw(0, 10, 128, 18, &g);
    }
}

/* Page overview: one column per LED group, its pages below; the selected
   page inverted, its full name at the bottom. */
static void draw_overview(void)
{
    draw_title("GO TO PAGE");
    int member[6] = {0};
    for (int pg = 0; pg < PAGE_COUNT; ++pg) {
        int g = page_led[pg][0], m = member[g]++, x = g * 21 + 1, y = 11 + m * 11;
        if (pg == ui.ov_cursor) { gfx_fill(x, y, 20, 10, INK_SET); page_icon(x + 7, y + 2, pg, INK_CLEAR); }
        else { gfx_rect(x, y, 20, 10, INK_SET); page_icon(x + 7, y + 2, pg, INK_SET); }
    }
    const char *name = page_names[ui.ov_cursor];
    gfx_text(&font_small, 64 - gfx_text_width(&font_small, name) / 2, 63, name, INK_SET);
}

/* Big value popup while DATA turns an edited parameter: name (and the
   first route's source), the value large with its unit small, a bar with
   the modulated position; MORPH shows the two sounds under the bar. */
static void draw_popup(void)
{
    static engine_status st;
    engine_get_status(&st);
    param_id id = (param_id)ui.popup_param;
    float norm = id == P_MODEL && ui.editing ? ui.model_candidate : engine_base[id];
    gfx_fill(10, 12, 108, 47, INK_CLEAR);
    gfx_rect(10, 12, 108, 47, INK_SET);
    gfx_rect(12, 14, 104, 43, INK_SET);
    gfx_text(&font_small, 16, 21, shown_name(id), INK_SET);
    char value[FMT_MAX + 8], num[FMT_MAX + 8], unit[8];
    if (id == P_MODEL) {
        int m = (int)param_to_value(P_MODEL, norm);
        gfx_text_right(&font_small, 112, 21, model_group_short(model_group(m)), INK_SET);
        fmt_param(value, P_MODEL, norm);
        gfx_text(&font_body, 16, 38, value, INK_SET);
        return;
    }
    for (int r = 0; r < MOD_ROUTES; ++r)
        if (route(r)->enabled && route_used(r) && route(r)->dest == id) {
            char src[16];
            copy_str(src, mod_source_name((mod_source)route(r)->source), sizeof src - 2);
            int n = 0;
            while (src[n]) ++n;
            src[n++] = ' '; src[n++] = '~'; src[n] = 0;
            int nw = gfx_text_width(&font_small, shown_name(id));
            if (112 - gfx_text_width(&font_small, src) > 16 + nw + 4) gfx_text_right(&font_small, 112, 21, src, INK_SET);
            break;
        }
    value_text(value, id, norm);
    split_unit(value, num, unit);
    const font *big = gfx_text_width(&font_large, num) <= 80 ? &font_large : &font_body;
    int w = gfx_text(big, 16, 37, num, INK_SET);
    if (unit[0]) gfx_text(&font_small, 16 + w + 3, 37, unit, INK_SET);
    if (bar_wanted(id)) {
        gfx_rect(16, 41, 96, 7, INK_SET);
        float n2 = clampf(norm, 0.0f, 1.0f);
        int fw = (int)(n2 * 92.0f + 0.5f);
        if (fw > 0) gfx_fill(18, 43, fw, 3, INK_SET);
        if (has_route(id)) {
            int mx = 18 + (int)(clampf(norm + st.dest[id], 0.0f, 1.0f) * 91.0f + 0.5f);
            for (int y = 43; y < 46; ++y) gfx_pixel(mx, y, INK_INVERT);
        }
    }
    if (id == P_MORPH) {
        int t = (int)param_to_value(P_MORPH_TARGET, engine_base[P_MORPH_TARGET]);
        gfx_text(&font_small, 16, 55, ui.current.name[0] ? ui.current.name : "THIS", INK_SET);
        if (t > 0) gfx_text_right(&font_small, 112, 55, ui.names[t - 1], INK_SET);
    }
}

/* Screen saver: a small wave and the name, moving every 8 s. */
static void draw_saver(void)
{
    unsigned k = ui.idle_frames / 400u;
    int x = 4 + (int)((k * 37u) % 72u), y = 10 + (int)((k * 23u) % 36u);
    for (int i = 0; i < 40; ++i) gfx_pixel(x + i, y + (int)(sin2pi((float)i / 40.0f) * 4.0f), INK_SET);
    gfx_text(&font_small, x + 2, y + 14, "ROMULUS", INK_SET);
}

/* Page slide: the old page leaves as the new one enters (3 frames). */
static void slide_compose(void)
{
    static uint8_t shown[1024];
    if (ui.slide_step <= 0) { for (int i = 0; i < 1024; ++i) shown[i] = gfx_fb[i]; return; }
    static uint8_t fresh[1024];
    for (int i = 0; i < 1024; ++i) fresh[i] = gfx_fb[i];
    int off = 128 * ui.slide_step / 4;
    for (int row = 0; row < 8; ++row) {
        uint8_t *out = &gfx_fb[row * 128];
        const uint8_t *o = &shown[row * 128], *n = &fresh[row * 128];
        for (int x = 0; x < 128; ++x)
            if (ui.slide_dir > 0) out[x] = x < off ? o[x + 128 - off] : n[x - off];
            else out[x] = x < 128 - off ? n[x + off] : o[x - (128 - off)];
    }
    if (--ui.slide_step == 0) for (int i = 0; i < 1024; ++i) shown[i] = fresh[i];
}

/* Display brightness (SYSTEM > BRIGHTNESS), dimmed when idle. */
static void apply_contrast(void)
{
    static int last = -1;
    int c = (settings_brightness() * 255 + 50) / 100;                /* 0..100 % -> contrast 0..255 */
    unsigned saver_frames = settings_saver_seconds() * 50u;
    if (saver_frames && ui.idle_frames >= saver_frames / 2u) c /= 4;  /* idle: a quarter, at half the saver time */
    if (c != last) { display_set_contrast((uint8_t)c); last = c; }
}

void ui_app_draw(void)
{
    list_rows = 6;
    list_y0 = 10;
    gfx_clear();
    apply_contrast();
    if (settings_saver_seconds() && ui.idle_frames >= settings_saver_seconds() * 50u) { draw_saver(); return; }
    if (ui.overview) { draw_overview(); return; }
    if (ui.outcal) {
        gfx_text(&font_body, 3, 9, "X/Y OUT CALIBRATION", INK_SET);
        if (ui.outcal == 5) {
            gfx_text(&font_body, 3, 30, "SAVED", INK_SET);
            gfx_text(&font_body, 3, 51, "FREQ: EXIT", INK_SET);
        } else if (ui.outcal == 1 || ui.outcal == 3) {
            gfx_text(&font_body, 3, 24, ui.outcal == 1 ? "PATCH X OUT>V/OCT IN" : "PATCH Y OUT>V/OCT IN", INK_SET);
            gfx_text(&font_body, 3, 37, "SAVE: MEASURE", INK_SET);
            gfx_text(&font_body, 3, 50, ui.cal_error ? ui.cal_error : "FREQ: CANCEL", INK_SET);
        } else {
            gfx_text(&font_body, 3, 24, ui.outcal == 2 ? "MEASURING X OUT" : "MEASURING Y OUT", INK_SET);
            char t[8] = "1/4";
            t[0] = (char)('1' + ui.oc_phase);
            gfx_text(&font_body, 3, 37, t, INK_SET);
        }
        return;
    }
    if (ui.calibrating) {
        gfx_text(&font_body, 3, 9, "V/OCT CALIBRATION", INK_SET);
        if (ui.calibrating == 3) {
            gfx_text(&font_body, 3, 30, "SAVED", INK_SET);
            gfx_text(&font_body, 3, 51, "FREQ: EXIT", INK_SET);
        } else {
            gfx_text(&font_body, 3, 24, ui.calibrating == 1 ? "APPLY 1.000 V" : "APPLY 3.000 V", INK_SET);
            gfx_text(&font_body, 3, 37, ui.cal_sampling ? "SAMPLING..." : "SAVE: CAPTURE", INK_SET);
            gfx_text(&font_body, 3, 50, ui.cal_error ? ui.cal_error : "FREQ: CANCEL", INK_SET);
            char t[24] = "IN ", *q = t + 3;
            q = put_u5(q, analog_scan_adc2());
            if (ui.cal_count >= 256) { q[0] = ' '; q[1] = 'P'; q[2] = '-'; q[3] = 'P'; q[4] = ' '; q = put_u5(q + 5, (unsigned)(ui.cal_max - ui.cal_min)); }
            *q = 0;
            gfx_text(&font_body, 3, 62, t, INK_SET);
        }
        return;
    }
    if (ui.recording) draw_recording();
    else if (ui.renaming) draw_rename();
    else if (ui.picking) draw_pick();
    else if (ui.morphing) draw_morph();
    else if (ui.route_open) draw_route_editor();
    else if (ui.steps_open && ui.page == PAGE_SEQ) draw_steps();
    else if (ui.page == PAGE_PLAY) draw_play();
    else if (ui.page == PAGE_SCOPE) draw_scope();
    else if (ui.page == PAGE_PATCH) draw_patch_page();
    else if (ui.page == PAGE_MOD) draw_grid();
    else draw_list();
    slide_compose();
    if (ui.popup_frames && ui.menu == MENU_NONE && !ui.assigning && settings_popup()) draw_popup();   /* SYSTEM > VALUE POPUP */
    draw_menu();
    if (ui.assigning) draw_assign();
    if (midi_map_learning() >= 0) draw_learning();
    if (ui.comparing) {
        gfx_fill(14, 54, 100, 10, INK_SET);
        gfx_text(&font_body, 18, 63, "COMPARE: SAVED", INK_CLEAR);
    }
    if (ui.message_frames) {
        int w = gfx_text_width(&font_body, ui.message) + 8;
        gfx_fill(64 - w / 2, 54, w, 10, INK_SET);
        gfx_text(&font_body, 64 - w / 2 + 4, 63, ui.message, INK_CLEAR);
    }
}

/* ---------- front-panel LEDs ----------
 * Bit map (confirmed on hardware, active high):
 *   byte 0: b0/b1 page 5 red/green, b2/b3 page 6 red/green, b4 SAVE, b5 FREQ,
 *           b6 Y/MOD, b7 X/MOD
 *   byte 1: b0/b1 page 1, b2/b3 page 2, b4/b5 page 3, b6/b7 page 4 (red/green)
 * LEDs 1-6: PLAY/TUNE, MODEL/I-O, MOD, LFO, ENV, PATCH (green/red). */
/* LED outputs (leds_set_levels index): LED l < 4 is byte 1 bits 2l (red)
   and 2l+1 (green); LEDs 4-5 are byte 0 bits 2(l-4), +1; buttons byte 0 4-7. */
static int led_bit(int l, int green) { return l < 4 ? 8 + 2 * l + green : 2 * (l - 4) + green; }

/* LFO / ENV LEDs follow their generator live (ui_app_leds_live); these say
   whether they currently may (not showing the page or a recording). */
static uint8_t live_lfo, live_env;

void ui_app_leds(const control_events *e, uint8_t level[16])
{
    /* Page LEDs: the current page lights its LED green (first page of that
       LED) or red (second page). Amber (red + green) on another LED shows
       state: gate on (PLAY LED), the selected LFO (green) and envelope
       (red) as brightness on the shared LFO/ENV LED, unsaved edits (PATCH
       LED), and the generator being recorded (full amber). */
    static engine_status st;
    engine_get_status(&st);
    float red[6] = {0}, green[6] = {0}, amber[6] = {0};
    amber[0] = st.gate;
    /* Unsaved edits breathe (2.5 s); COMPARE blinks. */
    amber[5] = ui.comparing ? (float)((ui.frame / 8u) & 1u)
                            : ui.dirty ? 0.35f + 0.65f * (0.5f + 0.5f * sin2pi((float)(ui.frame % 125u) / 125.0f)) : 0.0f;
    if (ui.recording) amber[4] = 1;
    for (int l = 0; l < 6; ++l) if (amber[l] > 0.0f) red[l] = green[l] = amber[l];
    int led = page_led[ui.page][0];
    red[led] = (float)page_led[ui.page][1];   /* the current page wins on its LED */
    green[led] = (float)!page_led[ui.page][1];
    live_lfo = live_env = led != 4 && amber[4] <= 0.0f;
    /* Fades: each LED moves 45% of the way per frame (about 60 ms); the gate
       follows faster. */
    static float cur[16];
    for (int l = 0; l < 6; ++l) {
        float k = l == 0 ? 0.8f : 0.45f;
        int br = led_bit(l, 0), bg = led_bit(l, 1);
        cur[br] += k * (red[l] * 255.0f - cur[br]);
        cur[bg] += k * (green[l] * 255.0f - cur[bg]);
        level[br] = (uint8_t)(cur[br] + 0.5f);
        level[bg] = (uint8_t)(cur[bg] + 0.5f);
    }
    level[4] = (e->held[BTN_SAVE] || ui.editing) ? 255u : 0u;
    level[5] = e->held[BTN_FREQ] ? 255u : 0u;
    level[6] = e->held[BTN_YMOD] ? 255u : 0u;
    level[7] = e->held[BTN_XMOD] ? 255u : 0u;
    ui_app_leds_live(level);
}

/* Brightness (perceptual: squared) of the LFO / ENV LEDs from the selected
   generator's current output. Called from the main loop's wait, every
   ~250 us, so fast LFOs are followed between UI frames. */
void ui_app_leds_live(uint8_t level[16])
{
    static engine_status st;
    engine_get_status(&st);
    if (live_lfo) {
        float v = st.source[SRC_LFO1 + ui.lfo_sel];
        int uni = (int)param_to_value(LFO_PARAM(ui.lfo_sel, P_LFO1_POLARITY),
                                      engine_base[LFO_PARAM(ui.lfo_sel, P_LFO1_POLARITY)]);
        float b = clampf(uni ? v : 0.5f * (v + 1.0f), 0.0f, 1.0f);
        level[led_bit(4, 1)] = (uint8_t)(b * b * 255.0f);          /* green */
    }
    if (live_env) {
        float b = clampf(st.source[SRC_ENV1 + ui.env_sel], 0.0f, 1.0f);
        level[led_bit(4, 0)] = (uint8_t)(b * b * 255.0f);          /* red */
    }
}

/* ---------- remote control (USB editor, remote.c) ----------
 * The editor goes through the same paths as the panel, so the screen,
 * dirty state and engine stay consistent. Main loop only. */
const patch *ui_remote_current(void)
{
    compare_exit();
    return &ui.current;
}

int ui_remote_slot(void) { return ui.slot; }
int ui_remote_dirty(void) { return ui.dirty; }

int ui_remote_set_param(param_id id, float norm)
{
    compare_exit();
    if (!param_get(id)) return 0;
    set_param(id, norm);
    return 1;
}

int ui_remote_set_route(int slot, const mod_route *r)
{
    compare_exit();
    if (slot < 0 || slot >= MOD_ROUTES) return 0;
    return push_route(slot, r);
}

int ui_remote_load_sound(const patch *p)
{
    compare_exit();
    if (!load_sound_wait(&p->sound)) return 0;
    ui.current = *p;
    morph_sync(&ui.current.sound);
    ui.dirty = 1;
    ui.route_open = 0;
    say("FROM EDITOR");
    return 1;
}

void ui_remote_load_slot(int slot)
{
    if (slot >= 0 && slot < PATCH_SLOTS) do_load(slot);
}

int ui_remote_save_slot(int slot)
{
    if (slot < 0 || slot >= PATCH_SLOTS) return 0;
    do_save(slot);
    return !ui.dirty && ui.slot == slot;
}

void ui_remote_rename(const char *name)
{
    unsigned i = 0;
    for (; name[i] && i < PATCH_NAME_LEN; ++i) ui.current.name[i] = name[i];
    for (; i <= PATCH_NAME_LEN; ++i) ui.current.name[i] = 0;
    ui.dirty = 1;
}

const char *ui_remote_slot_name(int slot, int *valid)
{
    *valid = ui.valid[slot];
    return ui.names[slot];
}

void ui_remote_saved_elsewhere(int slot, const char *name)
{
    ui.valid[slot] = 1;
    copy_str(ui.names[slot], name, PATCH_NAME_LEN + 1);
}
