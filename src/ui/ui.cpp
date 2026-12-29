#include "ui.h"

#include <Arduino.h>
#include <Preferences.h>
#include <math.h>
#include <lvgl.h>

#include <algorithm>
#include <vector>

#include "hw/battery.h"
#include "hw/display.h"
#include "hw/haptics.h"
#include "hw/knob.h"
#include "ui/knob_step.h"
#include "ui/mode_amount.h"
#include "ui/power_save.h"
#include "ui/set_count.h"
#include "ui/start_screen.h"
#include "ui/units.h"
#include "ui/workout_mode.h"
#include "voltra/voltra_client.h"

// Arduino.h defines a global `class Client` (the network stream base), so the
// Voltra client gets an alias rather than a plain using-declaration.
using VClient = voltra::Client;
using voltra::ConnState;
using voltra::DeviceState;
using voltra::FoundDevice;

namespace {

// ---------------------------------------------------------------------------
// Palette
// ---------------------------------------------------------------------------
#define C_BG       lv_color_hex(0x000000)
#define C_CARD     lv_color_hex(0x111827)
#define C_TRACK    lv_color_hex(0x1f2937)
#define C_TEXT     lv_color_hex(0xf8fafc)
#define C_MUTED    lv_color_hex(0x94a3b8)
#define C_UNLOADED lv_color_hex(0x3b82f6)
#define C_LOADED   lv_color_hex(0xc6fe28)
// Unloaded, as on the Voltra: the weight in a muted green.
#define C_IDLE_NUM  lv_color_hex(0x29320d)
#define C_HOLD_DOT lv_color_hex(0x1f4e5f)   // dot of the hold ring not reached yet
#define C_CHAINS   lv_color_hex(0xa78bfa)
#define C_ECC      lv_color_hex(0xf472b6)
#define C_WARN     lv_color_hex(0xf59e0b)
#define C_DANGER   lv_color_hex(0xef4444)
#define C_BT       lv_color_hex(0x3b82f6)
// Knob battery icon: 75 % and up, 25 % and up, below.
#define C_BAT_HIGH lv_color_hex(0x22c55e)
#define C_BAT_MID  lv_color_hex(0xfacc15)
#define C_BAT_LOW  C_DANGER
#define C_LINK     lv_color_hex(0x8be09a)   // "Connected" and the Voltra's battery ring, as in the app

// Accessory icons in font_icons_26 (drawn by tools/gen_icons.py after the Voltra's own).
#define ICON_ECCENTRIC "\xEE\x80\x80"   // U+E000
#define ICON_CHAINS    "\xEE\x80\x81"   // U+E001
#define ICON_INVERSE   "\xEE\x80\x82"   // U+E002
#define ICON_MOUNTAIN  "\xEE\x80\x83"   // U+E003
#define ICON_POWER_LAW "\xEE\x80\x8E"   // U+E00E
#define ICON_LOGARITHM "\xEE\x80\x8F"   // U+E00F
#define ICON_ISO_RETURN "\xEE\x80\x90"  // U+E010
#define ICON_CONSTANT "\xEE\x80\x91"    // U+E011
#define ICON_MAX_LOAD "\xEE\x80\x92"    // U+E012
#define ICON_HOLD "\xEE\x80\x93"        // U+E013
#define ICON_METRICS "\xEE\x80\x94"     // U+E014
#define ICON_STANDARD "\xEE\x80\x95"    // U+E015
#define ICON_UNLOAD "\xEE\x80\x9D"      // U+E01D
#define ICON_HOLDING "\xEE\x80\x9E"     // U+E01E
#define ICON_INTENSE "\xEE\x80\x96"     // U+E016

#define ICON_BODY_WEIGHT "\xEE\x80\x97" // U+E017
#define ICON_WEIGHT "\xEE\x80\x98"      // U+E018
#define ICON_MENU "\xEE\x80\x99"        // U+E019
#define ICON_COG "\xEE\x80\x9A"         // U+E01A

// Knob stepping (fine/coarse selection and snapping) lives in ui/knob_step.h.
using knobstep::apply_step;

constexpr int MODE_PCT_DEFAULT = 25;
constexpr uint32_t MODE_HOLD_MS = 1000;     // hold a mode button this long to set its percentage
constexpr uint32_t MODE_ADJUST_MS = 5000;   // done after this long without a turn
constexpr int BAT_FILL_W = 20;   // battery icon fill at 100 %, px
constexpr uint32_t SEND_DEBOUNCE_MS = 150;
constexpr uint32_t EDIT_HOLD_MS = 900;
constexpr uint32_t BAND_HOLD_MS = 2000;   // a band setting, until it has been read back
// Long enough to cover the client re-issuing the command while the Voltra steps
// through its intermediate state, so the screen says "Loading..." rather than
// flicking back to unloaded mid-sequence.
constexpr uint32_t TOGGLE_PENDING_MS = 5000;
constexpr uint32_t AUTO_LOAD_PENDING_MS = 4000;
// Holding the weight for auto load, timed like the Voltra: a ring of dots fills, one every
// 100 ms, and auto load starts a moment after it is full.
constexpr int HOLD_DOTS = 10;
constexpr uint32_t HOLD_DOT_MS = 100;
constexpr uint32_t HOLD_FILL_MS = 1200;
constexpr int HOLD_BAR_DEG = 32;          // the holding time's bar, from the middle up and down
constexpr uint32_t PICK_MS = 8000;        // choosing a mode, until left alone this long
constexpr uint32_t OPENING_MS = 5000;     // for the Voltra to open it (captured: about 1 s)
constexpr uint32_t CHECK_MS = 500;   // the tick after the countdown, as long as on the Voltra

enum class Screen { Main, Settings, Band, Iso, Damper, Isometric, Row, Distance, Knob, Start };

/**
 * Chains, inverse chains and mountain are one accessory in three styles: the Voltra
 * keeps a single amount (the chains percentage) and two flags pick the style, so only
 * one of them can be on at a time.
 */
enum class ChainStyle { Chains, Inverse, Mountain };

/** Rows of the settings menu, stored in each row's user data. */
enum SettingsRow : intptr_t {
    ROW_CHAINS = 1,
    ROW_INVERSE,
    ROW_ECCENTRIC,
    ROW_MOUNTAIN,
    ROW_CLOSE,
    // After ROW_CLOSE: they have no percentage, and the stored ones keep their size.
    ROW_UNLOAD,                              // + voltra::AutoUnload
    ROW_HOLDING = ROW_UNLOAD + voltra::UNLOAD_HOLD,
};

struct Ui {
    // main
    lv_obj_t *scr_main = nullptr;
    lv_obj_t *btn_top = nullptr;
    lv_obj_t *lbl_bt = nullptr;
    lv_obj_t *bat = nullptr;        // knob battery icon: outline, fill and tip
    lv_obj_t *bat_body = nullptr;
    lv_obj_t *bat_fill = nullptr;
    lv_obj_t *bat_tip = nullptr;
    lv_obj_t *lbl_bat = nullptr;    // its percentage, or the USB symbol
    bool bat_blinking = false;
    lv_obj_t *lbl_reps = nullptr;
    // big set / rep counters, shown instead of the bubbles while a set is under way
    lv_obj_t *lbl_set_cap = nullptr, *lbl_set_num = nullptr;
    lv_obj_t *lbl_rep_cap = nullptr, *lbl_rep_num = nullptr;
    // before the first rep: three dots pulsing left to right, as on the Voltra
    lv_obj_t *rep_dots = nullptr;
    lv_obj_t *rep_dot[3] = {};
    bool rep_dots_running = false;
    lv_obj_t *hold_ring = nullptr;     // dots around the weight while it is held
    lv_obj_t *hold_dot[HOLD_DOTS] = {};
    lv_obj_t *lbl_hold = nullptr;      // in place of the top bar meanwhile
    bool holding = false;
    uint32_t hold_ring_since = 0;
    // The steps of the Voltra's auto load: waiting for the pull, countdown, weight coming on.
    lv_obj_t *step_dots = nullptr;
    lv_obj_t *step_dot[3] = {};
    lv_obj_t *lbl_count = nullptr;     // 3, 2, 1 over the weight
    lv_obj_t *lbl_check = nullptr;     // tick when the countdown is done
    bool step_title = false;
    bool step_dots_running = false;
    bool auto_load_run = false;        // an auto load has been seen counting down
    uint32_t check_until = 0;
    bool load_pulse_running = false;   // "Tap to Load" fading in and out
    lv_obj_t *btn_center = nullptr;
    lv_obj_t *lbl_weight = nullptr;
    lv_obj_t *lbl_weight_frac = nullptr;   // ".5" in kg mode
    lv_obj_t *lbl_unit = nullptr;
    lv_obj_t *row_weight = nullptr;      // the weight number and its unit
    lv_obj_t *lbl_link = nullptr;        // "Not Connected" / "Connecting..." in place of the weight
    lv_obj_t *lbl_state = nullptr;
    lv_obj_t *load_dot = nullptr;   // glowing dot above "Tap to Load", on the weight
    lv_obj_t *btn_gear = nullptr;
    // The button under the weight shows the active mode in place of the settings icon.
    lv_obj_t *lbl_mode_ecc = nullptr;     // eccentric icon
    lv_obj_t *lbl_mode_chain = nullptr;   // chains / inverse / mountain icon
    lv_obj_t *lbl_mode_pct = nullptr;
    lv_obj_t *lbl_mode_kg = nullptr;
    lv_obj_t *lbl_mode_icon = nullptr;
    lv_obj_t *lbl_mode_name = nullptr;    // workout mode, when it is not weight training

    // -0.5 / +0.5 kg (or -1 / +1 lb) buttons either side of the weight.
    struct Nudge {
        lv_obj_t *btn = nullptr;
        lv_obj_t *value = nullptr;
        lv_obj_t *unit = nullptr;
        lv_obj_t *icon = nullptr;   // cardio: row or ski
    };
    Nudge nudges[2];
    int kbat = -2;   // knob battery %: -1 on USB power, -2 not read yet

    // settings menu: one bubble per accessory
    lv_obj_t *scr_settings = nullptr;
    struct Bubble {
        lv_obj_t *btn = nullptr;
        lv_obj_t *icon = nullptr;
        lv_obj_t *title = nullptr;
        lv_obj_t *value = nullptr;
        lv_obj_t *sub = nullptr;     // the amount in kg / lb while on
    };
    Bubble bub_ecc, bub_chains, bub_mountain, bub_inverse;
    lv_obj_t *btn_settings_done = nullptr;

    // resistance band settings
    lv_obj_t *scr_band = nullptr;
    struct BandButton {
        lv_obj_t *btn = nullptr;
        lv_obj_t *icon = nullptr;
        lv_obj_t *title = nullptr;
        lv_obj_t *value = nullptr;
    };
    BandButton band_len, band_rom, band_inv, band_curve;
    // Auto unload after so many reps or seconds held, in the weight's and the band's settings
    BandButton unload_btn[2][voltra::UNLOAD_KINDS];
    int unload[voltra::UNLOAD_KINDS] = {-1, -1};      // as DeviceState::unload
    int unload_goal[voltra::UNLOAD_KINDS] = {10, 3};  // what each switches on at; set by holding its button, kept in NVS
    bool unload_dirty[voltra::UNLOAD_KINDS] = {};
    uint32_t unload_changed = 0;
    lv_obj_t *lbl_unload_icon = nullptr;   // main screen: what is on
    lv_obj_t *lbl_unload = nullptr;
    lv_obj_t *lbl_rep_goal = nullptr;      // "/10" beside the reps
    lv_obj_t *arc_hold = nullptr;          // the holding time running out, at the right edge
    uint32_t hold_started = 0;             // when it began, 0 = not running
    int len_cm = -1, by_rom = -1, inverse = -1, log_curve = -1;   // as shown; -1 not read yet
    // isokinetic settings: the return phase, and what the big number shows
    lv_obj_t *scr_iso = nullptr;
    BandButton iso_btn[voltra::ISO_SETTINGS];       // by IsoSetting; ISO_MODE has none
    int iso[voltra::ISO_SETTINGS] = {-1, -1, -1, -1, -1, -1};
    int iso_sel = voltra::ISO_SPEED;                // what the knob sets
    bool iso_dirty = false;
    // damper settings
    lv_obj_t *scr_damper = nullptr;
    BandButton damper_exp;
    int experience = -1;   // as DeviceState::experience
    uint32_t iso_changed = 0;
    // isometric test settings, as DeviceState::body_100g and isom_metric
    lv_obj_t *scr_isom = nullptr;
    BandButton isom_body, isom_metric_btn;
    int body = -1, isom_metric = -1;
    bool body_dirty = false;
    uint32_t body_changed = 0;
    bool isom_result = false;   // the last test's result is on screen, until the knob is turned

    // rowing settings: the simulated wear level, as DeviceState::row_wear
    lv_obj_t *scr_row = nullptr;
    BandButton row_wear_btn;
    int wear = -1;
    bool wear_dirty = false;
    uint32_t wear_changed = 0;
    int ski = -1;               // as DeviceState::cardio_ski
    // the distances of cardio and sled pull, opened by holding the number
    lv_obj_t *scr_dist = nullptr;
    lv_obj_t *lbl_dist = nullptr, *lbl_dist_frac = nullptr, *lbl_dist_unit = nullptr, *row_dist = nullptr;
    lv_obj_t *lbl_dist_tap = nullptr, *lbl_dist_name = nullptr, *lbl_dist_icon = nullptr;
    lv_obj_t *dist_dot[workout_mode::CARDIO_DISTANCE_COUNT] = {};
    lv_obj_t *range_dot[workout_mode::ISOMETRIC_RANGE_COUNT] = {};   // isometric test, on the main screen
    int dist = 0;
    bool caps_below = false;      // the counters are laid out for cardio
    bool cardio_result = false;   // also of sled pull: the last session's result is on screen, until the knob is turned

    bool len_dirty = false;
    uint32_t len_changed = 0;

    // start: the Voltra's battery, name and link, or the list of Voltras to choose from
    lv_obj_t *scr_start = nullptr;
    lv_obj_t *grp_link = nullptr;
    lv_obj_t *spinner = nullptr;         // while connecting; then the battery ring
    lv_obj_t *arc_vbat = nullptr;
    lv_obj_t *lbl_vbat = nullptr;
    lv_obj_t *lbl_link_bt = nullptr;
    lv_obj_t *lbl_name = nullptr;
    lv_obj_t *lbl_link_state = nullptr;
    lv_obj_t *lbl_hint = nullptr;
    lv_obj_t *turn_arrow[2] = {};        // left and right: the ring can be turned
    float turn_arrow_deg = 0;
    uint32_t turn_arrow_since = 0;       // start of their swing, 0 = not shown
    lv_obj_t *btn_modes = nullptr;       // over the battery ring: opens the ring of modes
    lv_obj_t *btn_disconnect = nullptr;
    lv_obj_t *grp_list = nullptr;
    lv_obj_t *list = nullptr;
    bool choosing = false;               // showing the list
    bool start_pinned = false;           // opened from the top bar during an exercise
    // the ring of modes, over the link once the knob is turned
    lv_obj_t *grp_pick = nullptr;
    lv_obj_t *btn_pick[start_screen::PICK_MAX] = {};
    lv_obj_t *lbl_pick_icon = nullptr, *lbl_pick_name = nullptr, *lbl_pick_hint = nullptr;
    int pick = -1;                       // index in start_screen::PICKS, -1 = not choosing
    int opening = -1;                    // the mode asked for, until the Voltra shows it
    uint32_t pick_since = 0;             // last touched, or asked for
    bool pick_pressed = false;           // the middle is pressed, and not turned since

    Screen screen = Screen::Start;

    // local (dial-edited) values
    int weight = 45;
    // Workout mode open on the Voltra and, outside weight training, its main setting.
    int mode = -1;
    int mode_val = -1;
    bool mv_dirty = false;
    uint32_t mv_changed = 0;
    // Accessory amounts in the unit the Voltra is set to (see lb_mode()): percent of the
    // base weight, or pounds.
    int chains = 0;            // shared by chains, inverse chains and mountain
    int ecc = 0;
    int last_display = -2;     // Voltra lb/% setting the values above were taken in
    ChainStyle style = ChainStyle::Chains;       // what the amount currently drives
    bool w_dirty = false, c_dirty = false, e_dirty = false;
    bool style_dirty = false;  // send the style flags along with the next amount
    uint32_t w_changed = 0, c_changed = 0, e_changed = 0;
    uint32_t editing_until = 0;
    uint32_t toggle_pending_until = 0;
    bool toggle_target_loaded = false;
    // Auto load was just requested: show it until the Voltra reports its own progress.
    uint32_t auto_load_pending_until = 0;
    // A set is under way: loaded and the cable has moved since the last rest.
    set_count::LastSet last_set;
    bool set_active = false;

    knobstep::RateTracker knob_rate;
    knobstep::DetentGate knob_gate;
    // the knob's own settings, kept in flash
    int clicks = (int)knobstep::Clicks::Second;
    int brightness = power_save::BRIGHTNESS_DEFAULT;   // index in power_save::BRIGHTNESS_PCT
    lv_obj_t *scr_knob = nullptr;
    lv_obj_t *btn_clicks[knobstep::CLICKS_COUNT] = {};
    lv_obj_t *btn_bright[power_save::BRIGHTNESS_COUNT] = {};
    lv_obj_t *lbl_clicks = nullptr;
    // Percentage each mode switches on at, by ROW_*; set by holding its button, kept in NVS.
    uint8_t mode_pct[ROW_CLOSE] = {MODE_PCT_DEFAULT, MODE_PCT_DEFAULT, MODE_PCT_DEFAULT, MODE_PCT_DEFAULT,
                                   MODE_PCT_DEFAULT};
    intptr_t adjust_row = 0;        // mode whose percentage the knob is setting, 0 = none
    uint32_t adjust_until = 0;
    uint32_t hold_since = 0;
    bool hold_done = false;         // this press already opened the adjustment
    mode_amount::Keeper c_keep, e_keep;   // chains / eccentric cut by the Voltra, see mode_amount.h

    uint32_t last_state_version = 0xFFFFFFFF;
    uint32_t last_dev_version = 0xFFFFFFFF;
    uint32_t last_kbat_ms = 0;
    uint8_t backlight = power_save::FULL;
    int awake_position_cm = 0;      // cable position when it last counted as moving
    DeviceState st;
    std::vector<FoundDevice> devs;
} ui;

int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }


/** Weight ceiling: the Voltra's own max-weight setting (230 lb until it is read). */
int weight_max()
{
    return ui.st.max_weight > voltra::MIN_TARGET_LB ? ui.st.max_weight : voltra::DEFAULT_MAX_TARGET_LB;
}

/**
 * The Voltra's own lb/% setting decides the unit accessories are dialled and stored in:
 * it keeps the chosen unit authoritative and derives the other, so the knob works in the
 * same unit and shows the other alongside.
 */
bool lb_mode() { return ui.st.accessory_lb(); }

/**
 * The Voltra's own lb/kg setting decides how weights are shown and how far the knob
 * moves them (ui/units.h). Everything stays in whole pounds internally, as on the Voltra.
 */
bool kg() { return ui.st.weight_kg(); }
const char *wunit() { return units::name(kg()); }

/** A pound value as text in the display unit, e.g. "22.5 kg", "+3 lb". */
void format_lb(char *buf, size_t n, int lb, bool with_sign)
{
    char v[16];
    units::format(v, sizeof(v), units::from_lb(lb, kg()), with_sign, kg());
    snprintf(buf, n, "%s %s", v, wunit());
}

/** The base weight as text: as format_lb(), but 5 lb is "2.0 kg", as on the Voltra. */
void format_weight(char *buf, size_t n, int lb)
{
    char v[16];
    units::format(v, sizeof(v), units::weight_from_lb(lb, kg()), false, kg());
    snprintf(buf, n, "%s %s", v, wunit());
}

/** Move the base weight by knob detents in the display unit (2.5 / 5 kg or 1 / 5 lb). */
int step_weight(int lb, int detents, int step)
{
    return units::step_weight_lb(lb, detents, step == knobstep::STEP_COARSE_LB, kg());
}

/**
 * Big number (tenths of the display unit) into its whole and decimal labels. `decimal`
 * keeps the decimal on screen even at ".0" (kg weights), so it does not come and go.
 * The decimal takes the whole number's colour (dim green unloaded, bright green loaded).
 */
void set_big_value(lv_obj_t *whole, lv_obj_t *frac, int x10, bool with_sign, bool decimal)
{
    char w[12], f[4];
    units::split(x10, with_sign, decimal, w, sizeof(w), f, sizeof(f));
    lv_label_set_text(whole, w);
    lv_label_set_text(frac, f);
    if (f[0]) lv_obj_clear_flag(frac, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(frac, LV_OBJ_FLAG_HIDDEN);
}

/** Give the decimal label the whole number's current colour. */
void match_frac_colour(lv_obj_t *whole, lv_obj_t *frac)
{
    lv_obj_set_style_text_color(frac, lv_obj_get_style_text_color(whole, LV_PART_MAIN), 0);
}

/** Weight training, where the knob turns the weight and Chains, Eccentric etc. apply. */
bool weight_mode() { return workout_mode::is_weight(ui.mode); }

/** There is a value on screen for the knob and the - / + buttons to change. */
bool can_adjust()
{
    if (ui.st.conn != ConnState::Ready) return false;
    return weight_mode() ? ui.st.weight >= voltra::MIN_TARGET_LB
                         : workout_mode::has_value(ui.mode) && ui.mode_val >= 0;
}

/** Pound equivalent of a percentage of the current base weight, for display only. */
int pct_to_lb(int pct) { return (ui.weight * pct) / 100; }

/**
 * What an accessory amount (in the Voltra's unit) really comes to, given the other one that
 * is on: base and accessories together stay under the Voltra's max weight (mode_amount.h).
 */
struct Applied { int pct; int lb; };
Applied applied(int v, int other)
{
    const int max = weight_max();
    if (!lb_mode()) {
        return {mode_amount::shown_pct(ui.weight, max, v, other), mode_amount::applied_lb(ui.weight, max, v, other)};
    }
    const int lb = mode_amount::fit_lb(v, other, mode_amount::room_lb(ui.weight, max));
    if (ui.weight <= 0) return {0, lb};
    return {(lb * 100 + (lb >= 0 ? ui.weight / 2 : -ui.weight / 2)) / ui.weight, lb};
}
Applied chains_applied() { return applied(ui.chains, ui.ecc); }
Applied ecc_applied() { return applied(ui.ecc, ui.chains); }

// Limits are percentages on the device; in pound mode they apply to the current base weight.
int chains_max() { return lb_mode() ? pct_to_lb(ui.st.max_chains_pct) : ui.st.max_chains_pct; }
int ecc_max() { return lb_mode() ? pct_to_lb(ui.st.max_ecc_pct) : ui.st.max_ecc_pct; }

intptr_t style_row(ChainStyle s)
{
    return s == ChainStyle::Inverse ? ROW_INVERSE : s == ChainStyle::Mountain ? ROW_MOUNTAIN : ROW_CHAINS;
}

/**
 * The amount a mode switches on at, in the Voltra's unit: its percentage (25 unless changed
 * by holding its button), or in the Voltra's pound mode that much of the current weight in
 * pounds (kept in step when the weight changes, see set_weight()).
 */
int mode_setting(intptr_t row)
{
    const int pct = std::min<int>(ui.mode_pct[row], row == ROW_ECCENTRIC ? ui.st.max_ecc_pct : ui.st.max_chains_pct);
    return lb_mode() ? std::max(1, mode_amount::nominal_lb(ui.weight, pct)) : pct;
}

/** Amount a given chain style is set to: the shared amount if it is the live style, else 0. */
int style_amount(ChainStyle s) { return ui.style == s ? ui.chains : 0; }

lv_color_t style_colour(ChainStyle s) { return s == ChainStyle::Mountain ? C_WARN : C_CHAINS; }

/** Style the device flags describe. Both flags set is not a state the Voltra's UI makes. */
ChainStyle device_style(const DeviceState &st)
{
    if (st.mountain == 1) return ChainStyle::Mountain;
    if (st.inverse_chains == 1) return ChainStyle::Inverse;
    return ChainStyle::Chains;
}

void show(Screen s)
{
    ui.screen = s;
    lv_obj_t *scr = ui.scr_main;
    if (s == Screen::Settings) scr = ui.scr_settings;
    if (s == Screen::Band) scr = ui.scr_band;
    if (s == Screen::Iso) scr = ui.scr_iso;
    if (s == Screen::Damper) scr = ui.scr_damper;
    if (s == Screen::Isometric) scr = ui.scr_isom;
    if (s == Screen::Row) scr = ui.scr_row;
    if (s == Screen::Distance) scr = ui.scr_dist;
    if (s == Screen::Knob) scr = ui.scr_knob;
    if (s == Screen::Start) scr = ui.scr_start;
    // One top bar, moved to the screen that shows it.
    if (s == Screen::Main || s == Screen::Start) lv_obj_set_parent(ui.btn_top, scr);
    lv_scr_load_anim(scr, LV_SCR_LOAD_ANIM_FADE_IN, 120, 0, false);
}

// ---------------------------------------------------------------------------
// Widget helpers
// ---------------------------------------------------------------------------
lv_obj_t *make_screen()
{
    lv_obj_t *scr = lv_obj_create(nullptr);
    lv_obj_remove_style_all(scr);
    lv_obj_set_size(scr, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(scr, C_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    return scr;
}

lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text);
    return l;
}

lv_obj_t *make_flat_button(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_white(), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_10, LV_STATE_PRESSED);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    return b;
}

lv_obj_t *make_pill_button(lv_obj_t *parent, int w, int h, lv_color_t border, const char *text, lv_obj_t **out_label)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, C_CARD, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(b, border, 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_bg_color(b, border, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *l = make_label(b, &font_poppins_14, C_TEXT, text);
    lv_obj_center(l);
    if (out_label) *out_label = l;
    return b;
}

/** Big number with a small unit tucked against its baseline, as one auto-sized row. */
lv_obj_t *make_value_row(lv_obj_t *parent, const lv_font_t *big, lv_obj_t **num, lv_obj_t **frac,
                         lv_obj_t **unit)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    // Pull the decimal in so the point sits as close to the number as to the digit after it
    // (~5 px of ink either side, as on the Voltra); the unit adds the 6 px gap back.
    lv_obj_set_style_pad_column(row, -2, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    *num = make_label(row, big, C_TEXT, "--");
    // The decimal part (".5" in kg) in a smaller size, on the big number's baseline.
    *frac = make_label(row, &font_poppins_bold_53, C_TEXT, "");
    lv_obj_set_style_pad_bottom(*frac, big->base_line - font_poppins_bold_53.base_line, 0);
    lv_obj_add_flag(*frac, LV_OBJ_FLAG_HIDDEN);
    *unit = make_label(row, &font_poppins_26, C_MUTED, "lb");
    lv_obj_set_style_pad_left(*unit, 8, 0);
    // Lift the unit so it sits on the number's baseline: the row aligns label bottoms,
    // and the big number's box extends base_line px below its baseline.
    lv_obj_set_style_pad_bottom(*unit, big->base_line - 1, 0);
    return row;
}

// ---------------------------------------------------------------------------
// Sending edits to the device
// ---------------------------------------------------------------------------
void mark_weight_changed()
{
    uint32_t now = millis();
    ui.w_dirty = true;
    ui.w_changed = now;
    ui.editing_until = now + EDIT_HOLD_MS;
}

void mark_chains_changed();
void mark_ecc_changed();

/** After the weight came down: write again the modes that had been cut to fit. */
void restore_modes()
{
    if (ui.c_keep.active()) mark_chains_changed();
    if (ui.e_keep.active()) mark_ecc_changed();
}

/**
 * After the weight went up: how the Voltra splits the room between two different
 * percentages is not known (equal ones it splits equally), so write the shares.
 * Not before both have been read: they may have been changed while out of reach.
 */
void reshare_unequal()
{
    if (ui.st.chains < 0 || !ui.st.eccentric_known) return;
    if (lb_mode() || ui.chains <= 0 || ui.ecc <= 0 || ui.chains == ui.ecc) return;
    if (chains_applied().pct < ui.chains || ecc_applied().pct < ui.ecc) {
        mark_chains_changed();
        mark_ecc_changed();
    }
}

/**
 * After a mode was switched on or off: write the other one again too if its share of the
 * room under the maximum has changed.
 */
void reshare_modes()
{
    if (lb_mode()) return;
    if (ui.chains > 0 && (ui.c_keep.active() || chains_applied().pct < ui.chains)) mark_chains_changed();
    if (ui.ecc > 0 && (ui.e_keep.active() || ecc_applied().pct < ui.ecc)) mark_ecc_changed();
}

/**
 * Set the target weight from the knob side (dial or the -/+ buttons). It is sent after the usual
 * debounce, and chains / eccentric are pulled inside the limits the new weight allows.
 * @return false if the weight did not change.
 */
bool set_weight(int lb)
{
    const int v = clampi(lb, voltra::MIN_TARGET_LB, weight_max());
    if (v == ui.weight) return false;
    const bool lighter = v < ui.weight;
    // In pounds, an amount switched on here follows its percentage; one set on the Voltra stays.
    const bool follow_c = lb_mode() && ui.chains > 0 && ui.chains == mode_setting(style_row(ui.style));
    const bool follow_e = lb_mode() && ui.ecc > 0 && ui.ecc == mode_setting(ROW_ECCENTRIC);
    ui.weight = v;
    mark_weight_changed();
    if (lighter) restore_modes();
    else reshare_unequal();
    if (lb_mode()) {
        const int ct = mode_setting(style_row(ui.style)), et = mode_setting(ROW_ECCENTRIC);
        if (follow_c && ui.chains != ct) { ui.chains = ct; mark_chains_changed(); }
        if (follow_e && ui.ecc != et) { ui.ecc = et; mark_ecc_changed(); }
    }
    int cm = chains_max();
    if (ui.chains > cm) { ui.chains = cm; mark_chains_changed(); }
    int em = ecc_max();
    if (ui.ecc > em) { ui.ecc = em; mark_ecc_changed(); }
    if (ui.ecc < -em) { ui.ecc = -em; mark_ecc_changed(); }
    return true;
}

void mark_chains_changed()
{
    uint32_t now = millis();
    ui.c_dirty = true;
    ui.c_changed = now;
    ui.editing_until = now + EDIT_HOLD_MS;
}

void mark_ecc_changed()
{
    uint32_t now = millis();
    ui.e_dirty = true;
    ui.e_changed = now;
    ui.editing_until = now + EDIT_HOLD_MS;
}

/** As set_weight(), for the setting of the other modes. */
bool set_mode_value(int v)
{
    if (v == ui.mode_val) return false;
    const uint32_t now = millis();
    ui.mode_val = v;
    ui.isom_result = ui.cardio_result = false;
    ui.mv_dirty = true;
    ui.mv_changed = now;
    ui.editing_until = now + EDIT_HOLD_MS;
    return true;
}

void flush_pending(uint32_t now)
{
    VClient &c = VClient::instance();
    if (ui.mv_dirty && now - ui.mv_changed >= SEND_DEBOUNCE_MS) {
        ui.mv_dirty = false;
        if (ui.st.connected()) c.setModeValue(ui.mode, ui.mode_val);
    }
    if (ui.len_dirty && now - ui.len_changed >= SEND_DEBOUNCE_MS) {
        ui.len_dirty = false;
        if (ui.st.connected()) c.setBandLength(ui.len_cm);
    }
    for (int i = 0; i < voltra::UNLOAD_KINDS; i++) {
        if (!ui.unload_dirty[i] || now - ui.unload_changed < SEND_DEBOUNCE_MS) continue;
        ui.unload_dirty[i] = false;
        if (ui.st.connected()) c.setAutoUnload((voltra::AutoUnload)i, ui.unload[i]);
    }
    if (ui.body_dirty && now - ui.body_changed >= SEND_DEBOUNCE_MS) {
        ui.body_dirty = false;
        if (ui.st.connected()) c.setBodyWeight(ui.body);
    }
    if (ui.wear_dirty && now - ui.wear_changed >= SEND_DEBOUNCE_MS) {
        ui.wear_dirty = false;
        if (ui.st.connected()) c.setRowWear(ui.wear);
    }
    if (ui.iso_dirty && now - ui.iso_changed >= SEND_DEBOUNCE_MS) {
        ui.iso_dirty = false;
        if (ui.st.connected()) c.setIsokinetic((voltra::IsoSetting)ui.iso_sel, ui.iso[ui.iso_sel]);
    }
    if (ui.w_dirty && now - ui.w_changed >= SEND_DEBOUNCE_MS) {
        ui.w_dirty = false;
        if (ui.st.connected()) c.setWeight(ui.weight);
    }
    if (ui.c_dirty && now - ui.c_changed >= SEND_DEBOUNCE_MS) {
        ui.c_dirty = false;
        if (ui.st.connected()) {
            // the client writes the flags before the amount
            if (ui.style_dirty) {
                c.setInverseChains(ui.style == ChainStyle::Inverse);
                c.setMountain(ui.style == ChainStyle::Mountain);
            }
            // in percent, send what fits: the Voltra would cut two modes unequally
            const int v = lb_mode() ? ui.chains : chains_applied().pct;
            c.setChains(v, lb_mode());
            ui.c_keep.wrote(ui.chains, v, now);
        }
        ui.style_dirty = false;
    }
    if (ui.e_dirty && now - ui.e_changed >= SEND_DEBOUNCE_MS) {
        ui.e_dirty = false;
        if (ui.st.connected()) {
            const int v = lb_mode() ? ui.ecc : ecc_applied().pct;
            c.setEccentric(v, lb_mode());
            ui.e_keep.wrote(ui.ecc, v, now);
        }
    }
}

// ---------------------------------------------------------------------------
// Main screen
// ---------------------------------------------------------------------------
void set_obj_hidden(lv_obj_t *o, bool hidden)
{
    if (hidden) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
}

void rep_dot_opa_cb(void *dot, int32_t v) { lv_obj_set_style_bg_opa((lv_obj_t *)dot, (lv_opa_t)v, 0); }

/** The open mode's colour: the weight's green in weight training (and modes without one). */
lv_color_t mode_colour()
{
    const workout_mode::Look look = workout_mode::look(ui.mode);
    return weight_mode() || !look.icon[0] ? C_LOADED : lv_color_hex(look.colour);
}

/** "Tap to Load", its dot and the waiting-for-first-rep dots take the mode's colour. */
void colour_dots()
{
    const lv_color_t c = mode_colour();
    lv_obj_set_style_bg_color(ui.load_dot, c, 0);
    lv_obj_set_style_shadow_color(ui.load_dot, c, 0);
    for (lv_obj_t *d : ui.rep_dot) lv_obj_set_style_bg_color(d, c, 0);
}

/** Brightness of "Tap to Load" and its dot. */
void load_glow_cb(void *, int32_t v)
{
    lv_obj_set_style_text_opa(ui.lbl_state, (lv_opa_t)v, 0);
    lv_obj_set_style_bg_opa(ui.load_dot, (lv_opa_t)v, 0);
    lv_obj_set_style_shadow_opa(ui.load_dot, (lv_opa_t)v, 0);
}

/**
 * "Tap to Load" glows as on the Voltra: over the dim weight, under a dot at half the height
 * of the digits. Measured from a video of the Voltra's own screen: 1.25 s up and 1.25 s down
 * without a pause, from invisible to the full colour of the mode; a recording of the Beyond+
 * app gives the same 2.50 s cycle and colours. Only while unloaded and ready to load; every other message is steady and above the weight.
 */
void set_load_pulse(bool on)
{
    if (on == ui.load_pulse_running) return;
    ui.load_pulse_running = on;
    lv_anim_del(ui.load_dot, load_glow_cb);
    lv_obj_set_style_text_opa(ui.lbl_state, LV_OPA_COVER, 0);
    set_obj_hidden(ui.load_dot, !on);
    if (on) lv_obj_align(ui.lbl_state, LV_ALIGN_CENTER, 0, 6);
    else lv_obj_align(ui.lbl_state, LV_ALIGN_TOP_MID, 0, 0);
    if (!on) return;
    load_glow_cb(nullptr, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ui.load_dot);
    lv_anim_set_exec_cb(&a, load_glow_cb);
    lv_anim_set_values(&a, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_set_time(&a, 1250);
    lv_anim_set_playback_time(&a, 1250);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}

/** The heading of an auto load step: the status text, larger than the other messages. */
void set_step_title(bool on)
{
    if (on == ui.step_title) return;
    ui.step_title = on;
    lv_obj_set_style_text_font(ui.lbl_state, on ? &font_poppins_bold_18 : &font_poppins_bold_14, 0);
    lv_obj_align(ui.lbl_state, LV_ALIGN_TOP_MID, 0, on ? -3 : 0);
}

/**
 * Three dots under the weight lighting up from left to right while the Voltra's auto load
 * waits for something. Timed from a video of the Voltra: 200 ms apart, the last one lingers.
 */
void set_step_dots(bool on)
{
    if (on == ui.step_dots_running) return;
    ui.step_dots_running = on;
    set_obj_hidden(ui.step_dots, !on);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *d = ui.step_dot[i];
        lv_anim_del(d, rep_dot_opa_cb);
        lv_obj_set_style_bg_opa(d, LV_OPA_30, 0);
        if (!on) continue;
        const int fall = i == 2 ? 900 : 300;
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, d);
        lv_anim_set_exec_cb(&a, rep_dot_opa_cb);
        lv_anim_set_values(&a, LV_OPA_30, LV_OPA_COVER);
        lv_anim_set_time(&a, 100);
        lv_anim_set_playback_time(&a, fall);
        lv_anim_set_repeat_delay(&a, 1700 - 100 - fall);   // one cycle = 1.7 s
        lv_anim_set_delay(&a, i * 200);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&a);
    }
}

/** The ring of dots while the weight is held; the rest of the screen steps back. */
void set_holding(bool on)
{
    if (on == ui.holding) return;
    ui.holding = on;
    ui.hold_ring_since = millis();
    if (on) lv_label_set_text(ui.lbl_hold, weight_mode() ? "Long Press to\nEngage Auto Load" : "Long Press to\nChoose Distance");
    set_obj_hidden(ui.hold_ring, !on);
    set_obj_hidden(ui.lbl_hold, !on);
    set_obj_hidden(ui.btn_top, on);
    const lv_opa_t opa = on ? LV_OPA_40 : LV_OPA_COVER;
    lv_obj_set_style_opa(ui.btn_gear, opa, 0);
    for (auto &n : ui.nudges) lv_obj_set_style_opa(n.btn, opa, 0);
    lv_obj_set_style_text_opa(ui.lbl_unit, opa, 0);
    for (lv_obj_t *o : {ui.lbl_unload_icon, ui.lbl_unload}) lv_obj_set_style_text_opa(o, on ? LV_OPA_TRANSP : LV_OPA_COVER, 0);   // under the ring
    for (lv_obj_t *d : ui.hold_dot) lv_obj_set_style_bg_color(d, C_HOLD_DOT, 0);
}

/**
 * Show or hide the waiting-for-first-rep dots. Each dot fades up and back down; the
 * starts are staggered so the pulse travels left to right. Animations only run while
 * the dots are on screen.
 */
void set_rep_dots(bool show)
{
    if (show == ui.rep_dots_running) return;
    ui.rep_dots_running = show;
    set_obj_hidden(ui.rep_dots, !show);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *d = ui.rep_dot[i];
        lv_anim_del(d, rep_dot_opa_cb);
        lv_obj_set_style_bg_opa(d, LV_OPA_30, 0);
        if (!show) continue;
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, d);
        lv_anim_set_exec_cb(&a, rep_dot_opa_cb);
        lv_anim_set_values(&a, LV_OPA_30, LV_OPA_COVER);
        lv_anim_set_time(&a, 300);
        lv_anim_set_playback_time(&a, 300);
        lv_anim_set_repeat_delay(&a, 300);   // one cycle = 900 ms, a third per dot
        lv_anim_set_delay(&a, i * 300);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&a);
    }
}

// ---------------------------------------------------------------------------
// Nudge buttons: -0.5 / +0.5 kg (-1 / +1 lb in pounds)
// ---------------------------------------------------------------------------
/** Which of a few presets is chosen: a row of dots above the bottom button. */
void make_choice_dots(lv_obj_t *scr, lv_obj_t **dots, int n)
{
    for (int i = 0; i < n; i++) {
        lv_obj_t *d = dots[i] = lv_obj_create(scr);
        lv_obj_remove_style_all(d);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(d, 8, 8);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
    }
}

/** Shows count of the n dots, the chosen one in the mode's colour. */
void set_choice_dots(lv_obj_t **dots, int n, int count, int chosen)
{
    for (int i = 0; i < n; i++) {
        set_obj_hidden(dots[i], i >= count);
        lv_obj_align(dots[i], LV_ALIGN_CENTER, (2 * i - (count - 1)) * 9, 50);
        lv_obj_set_style_bg_color(dots[i], i == chosen ? mode_colour() : C_TRACK, 0);
    }
}

void refresh_main();
void refresh_unload(Ui::BandButton (&btn)[voltra::UNLOAD_KINDS]);
void set_band_button(Ui::BandButton &b, bool on, const char *value);
void make_band_button(lv_obj_t *scr, lv_event_cb_t cb, Ui::BandButton &b, const char *icon, const char *title,
                      intptr_t row, int x, int y);
void choose_ski(bool ski);

/** Labels follow the Voltra's lb/kg setting. */
void refresh_nudges()
{
    for (int i = 0; i < 2; i++) {
        Ui::Nudge &n = ui.nudges[i];
        // Cardio: row and ski, the one in use lit. The knob alone sets the level.
        const bool cardio = ui.mode == workout_mode::ROWING;
        const bool lit = cardio && ui.ski == i;
        lv_obj_set_style_border_color(n.btn, lit ? mode_colour() : C_TRACK, 0);
        lv_obj_set_style_text_color(n.value, cardio && !lit ? C_MUTED : C_TEXT, 0);
        lv_obj_align(n.value, LV_ALIGN_CENTER, 0, cardio ? 18 : -6);
        set_obj_hidden(n.unit, cardio);
        set_obj_hidden(n.icon, !cardio);
        lv_obj_set_style_text_color(n.icon, lit ? mode_colour() : C_MUTED, 0);
        if (cardio) {
            lv_label_set_text(n.value, i ? "Ski" : "Row");
            continue;
        }
        if (ui.mode == workout_mode::ISOKINETIC) lv_label_set_text(n.value, i ? "+0.05" : "-0.05");
        else if (workout_mode::has_levels(ui.mode)) lv_label_set_text(n.value, i ? "+1" : "-1");
        else if (ui.mode == workout_mode::ISOMETRIC) lv_label_set_text(n.value, i ? "+1" : "-1");
        else lv_label_set_text(n.value, kg() ? (i ? "+0.5" : "-0.5") : (i ? "+1" : "-1"));
        lv_label_set_text(n.unit, workout_mode::has_levels(ui.mode) ? "Level" : ui.mode == workout_mode::ISOMETRIC ? "Range" : workout_mode::unit(ui.mode, kg()));
    }
}

/** Tap: move the weight by the smallest step the Voltra itself uses (0.5 kg or 1 lb). */
void on_nudge(lv_event_t *e)
{
    if (ui.mode == workout_mode::ROWING) {
        choose_ski(lv_event_get_user_data(e) != nullptr);
        return;
    }
    if (!can_adjust()) {
        haptics_buzz();
        return;
    }
    const int dir = lv_event_get_user_data(e) ? 1 : -1;
    if (!weight_mode()) {
        if (set_mode_value(workout_mode::nudge(ui.mode, ui.mode_val, dir, weight_max(), kg()))) haptics_click();
        else haptics_buzz();
        refresh_main();
        return;
    }
    const int x10 = units::weight_from_lb(ui.weight, kg()) + dir * (kg() ? 5 : 10);
    if (set_weight(units::to_lb(x10, kg()))) haptics_click();
    else haptics_buzz();   // at the minimum or the maximum
    refresh_main();
}

void make_nudge(int i, int x, int y)
{
    Ui::Nudge &n = ui.nudges[i];
    n.btn = make_pill_button(ui.scr_main, 78, 78, C_TRACK, "", nullptr);
    lv_obj_align(n.btn, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_bg_color(n.btn, C_MUTED, LV_STATE_PRESSED);
    lv_obj_set_ext_click_area(n.btn, 6);
    lv_obj_add_event_cb(n.btn, on_nudge, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    n.value = make_label(n.btn, &font_poppins_18, C_TEXT, "");
    lv_obj_align(n.value, LV_ALIGN_CENTER, 0, -6);
    n.unit = make_label(n.btn, &font_poppins_14, C_MUTED, "");
    lv_obj_align(n.unit, LV_ALIGN_CENTER, 0, 13);
    n.icon = make_label(n.btn, &font_icons_34, C_MUTED, i ? "\xEE\x80\x9C" : "\xEE\x80\x9B");   // U+E01C, U+E01B
    lv_obj_align(n.icon, LV_ALIGN_CENTER, 0, -12);
    lv_obj_add_flag(n.icon, LV_OBJ_FLAG_HIDDEN);
}

struct PickLook { const char *icon; lv_color_t colour; };
/** A workout mode other than weight training. */
PickLook mode_look(int state)
{
    const workout_mode::Look l = workout_mode::look(state);
    return {l.icon, lv_color_hex(l.colour)};
}

/**
 * The button under the weight: the workout mode's icon and name, or in weight training what is
 * on of eccentric and the chain styles (icon, percent and weight). Tapping it opens the settings
 * either way. Both kinds at once (eccentric plus a chain style) show both icons.
 */
void refresh_mode_button()
{
    const bool wt = weight_mode();
    const bool ecc_on = wt && ui.ecc != 0;
    const bool chain_on = wt && ui.chains > 0;
    const bool any = ecc_on || chain_on;
    const PickLook look = wt ? PickLook{ICON_WEIGHT, C_LOADED} : mode_look(ui.mode);
    set_obj_hidden(ui.lbl_mode_name, any);
    set_obj_hidden(ui.lbl_mode_icon, any || !look.icon[0]);
    if (!any) {
        const char *name = workout_mode::name(ui.mode);
        const bool two = strchr(name, '\n') != nullptr;
        lv_label_set_text(ui.lbl_mode_name, name);
        lv_label_set_text(ui.lbl_mode_icon, look.icon);
        lv_obj_set_style_text_color(ui.lbl_mode_icon, look.colour, 0);
        lv_obj_align(ui.lbl_mode_icon, LV_ALIGN_CENTER, 0, two ? -25 : -14);
        lv_obj_align(ui.lbl_mode_name, LV_ALIGN_CENTER, 0, !look.icon[0] ? 0 : two ? 12 : 16);
    }
    set_obj_hidden(ui.lbl_mode_ecc, !ecc_on);
    set_obj_hidden(ui.lbl_mode_chain, !chain_on);
    set_obj_hidden(ui.lbl_mode_pct, !any);
    set_obj_hidden(ui.lbl_mode_kg, !any || (ecc_on && chain_on));
    if (!any) {
        lv_obj_set_style_border_color(ui.btn_gear, look.colour, 0);
        return;
    }

    const char *chain_icon = ui.style == ChainStyle::Inverse ? ICON_INVERSE
                           : ui.style == ChainStyle::Mountain ? ICON_MOUNTAIN : ICON_CHAINS;
    lv_label_set_text(ui.lbl_mode_chain, chain_icon);
    lv_obj_set_style_text_color(ui.lbl_mode_chain, style_colour(ui.style), 0);
    const int icon_y = -26;
    if (ecc_on && chain_on) {
        lv_obj_align(ui.lbl_mode_ecc, LV_ALIGN_CENTER, -13, icon_y);
        lv_obj_align(ui.lbl_mode_chain, LV_ALIGN_CENTER, 13, icon_y);
        lv_obj_align(ui.lbl_mode_pct, LV_ALIGN_CENTER, 0, 8);
        lv_label_set_text(ui.lbl_mode_pct, "2 ON");
        lv_obj_set_style_border_color(ui.btn_gear, C_LOADED, 0);
        return;
    }

    lv_obj_align(ecc_on ? ui.lbl_mode_ecc : ui.lbl_mode_chain, LV_ALIGN_CENTER, 0, icon_y);
    lv_obj_align(ui.lbl_mode_pct, LV_ALIGN_CENTER, 0, 1);
    const Applied a = ecc_on ? ecc_applied() : chains_applied();
    char k[20];
    format_lb(k, sizeof(k), a.lb, ecc_on);
    lv_label_set_text_fmt(ui.lbl_mode_pct, ecc_on ? "%+d%%" : "%d%%", a.pct);
    lv_label_set_text(ui.lbl_mode_kg, k);
    lv_obj_set_style_border_color(ui.btn_gear, ecc_on ? C_ECC : style_colour(ui.style), 0);
}

void bat_opa_cb(void *, int32_t v)
{
    lv_obj_set_style_border_opa(ui.bat_body, (lv_opa_t)v, 0);
    lv_obj_set_style_bg_opa(ui.bat_fill, (lv_opa_t)v, 0);
    lv_obj_set_style_bg_opa(ui.bat_tip, (lv_opa_t)v, 0);
}

/** Blink the battery icon about once a second (the percentage stays steady). */
void set_bat_blink(bool on)
{
    if (on == ui.bat_blinking) return;
    ui.bat_blinking = on;
    lv_anim_del(ui.bat, bat_opa_cb);
    bat_opa_cb(nullptr, LV_OPA_COVER);
    if (!on) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ui.bat);
    lv_anim_set_exec_cb(&a, bat_opa_cb);
    lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
    lv_anim_set_time(&a, 150);
    lv_anim_set_playback_delay(&a, 300);
    lv_anim_set_playback_time(&a, 150);
    lv_anim_set_repeat_delay(&a, 400);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}

/**
 * Top bar: the Bluetooth icon (blue when connected, white when not) and the knob's own
 * battery. The battery icon fills in 1 % steps, green from 75 %, yellow from 25 %, red
 * below, and blinks below 10 %.
 */
void refresh_top()
{
    lv_obj_set_style_text_color(ui.lbl_bt, ui.st.connected() ? C_BT : C_TEXT, 0);
    const int pct = ui.kbat;
    set_obj_hidden(ui.bat, pct < 0);
    set_obj_hidden(ui.lbl_bat, pct < -1);   // still settling: nothing to show yet
    set_bat_blink(pct >= 0 && pct < 10);
    if (pct >= 0) {
        lv_label_set_text_fmt(ui.lbl_bat, "%d%%", pct);
        lv_obj_set_width(ui.bat_fill, LV_MAX(2, (BAT_FILL_W * pct + 50) / 100));
        lv_obj_set_style_bg_color(ui.bat_fill, pct >= 75 ? C_BAT_HIGH : pct >= 25 ? C_BAT_MID : C_BAT_LOW, 0);
    } else if (pct == -1) {
        lv_label_set_text(ui.lbl_bat, LV_SYMBOL_USB);
    }
}

/**
 * Weight and band: what lets go of the weight by itself, at rest as a small line, and during
 * a set the reps to do beside the reps done, "8 /10", as on the Voltra.
 */
void refresh_unload_line(bool rest, bool set, bool waiting_for_rep)
{
    const bool can = weight_mode() || ui.mode == workout_mode::BAND;
    const int reps = can ? ui.unload[voltra::UNLOAD_REPS] : 0, hold = can ? ui.unload[voltra::UNLOAD_HOLD] : 0;
    const lv_color_t c = mode_colour();

    const bool line = rest && (reps > 0 || hold > 0);
    set_obj_hidden(ui.lbl_unload_icon, !line);
    set_obj_hidden(ui.lbl_unload, !line);
    if (line) {
        char v[24];
        if (reps > 0 && hold > 0) snprintf(v, sizeof(v), "%u reps, %u s", (uint8_t)reps, (uint8_t)hold);
        else snprintf(v, sizeof(v), reps > 0 ? "%u reps" : "%u s", (uint8_t)(reps > 0 ? reps : hold));
        lv_label_set_text(ui.lbl_unload, v);
        lv_point_t w;
        lv_txt_get_size(&w, v, &font_poppins_14, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_obj_align(ui.lbl_unload_icon, LV_ALIGN_CENTER, -(w.x + 4) / 2, 51);
        lv_obj_align(ui.lbl_unload, LV_ALIGN_CENTER, 9, 51);
        lv_obj_set_style_text_color(ui.lbl_unload_icon, c, 0);
        lv_obj_set_style_text_color(ui.lbl_unload, c, 0);
    }

    // The done and the goal are centred together on the reps' column.
    const bool goal = set && reps > 0;
    set_obj_hidden(ui.lbl_rep_goal, !goal);
    int shift = 0;
    if (goal) {
        constexpr int GAP = 5, BASELINE = 108;   // of the big digits
        const lv_font_t &f = font_poppins_26;
        char done[8], v[8];
        snprintf(done, sizeof(done), "%u", (uint8_t)ui.st.reps);
        snprintf(v, sizeof(v), "/%u", (uint8_t)reps);
        lv_label_set_text(ui.lbl_rep_goal, v);
        lv_point_t w, n;
        lv_txt_get_size(&w, v, &f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_txt_get_size(&n, done, &font_poppins_bold_64, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (waiting_for_rep) n.x = 72;   // the dots
        shift = (w.x + GAP) / 2;
        lv_obj_align(ui.lbl_rep_goal, LV_ALIGN_CENTER, 64 + (n.x + GAP) / 2, BASELINE - f.line_height / 2 + f.base_line);
        lv_obj_set_style_text_color(ui.lbl_rep_goal, c, 0);
    }
    if (ui.caps_below) return;   // cardio places them its own way
    lv_obj_align(ui.lbl_rep_num, LV_ALIGN_CENTER, 64 - shift, 86);
    lv_obj_align(ui.rep_dots, LV_ALIGN_CENTER, 64 - shift, 100);
}

void refresh_main()
{
    const DeviceState &st = ui.st;
    bool connected = st.connected();
    bool ready = st.conn == ConnState::Ready;
    uint32_t now = millis();

    // Weight. Until the Voltra has reported its weight there is no weight to show, so the
    // link state takes its place.
    const bool wt = weight_mode();
    const bool weight_known = ready && (wt ? st.weight >= voltra::MIN_TARGET_LB : ui.mode_val >= 0);
    // A mode whose setting the knob does not know can still be loaded and unloaded.
    const bool no_value = ready && !wt && !workout_mode::has_value(ui.mode) && !workout_mode::shows_distance(ui.mode);
    const bool sled = ready && workout_mode::shows_distance(ui.mode);
    const bool distance = sled && st.loaded() && ui.mode_val >= 0;
    const bool started = ready && workout_mode::is_started(ui.mode);
    // During a set only, as on the Voltra; at rest the setting is back.
    // A loaded band pulls harder the further it is stretched: show its resistance now over its
    // maximum, "2.0" and "/5.0", as the Voltra does. While the maximum is being set, show that.
    // Isokinetic shows the resistance alone, in place of the speed.
    const bool live = workout_mode::shows_live(ui.mode) && ready && st.loaded() && st.target_tenths >= 0 &&
                           ui.mode_val >= 0 && now >= ui.editing_until && ui.set_active;
    const bool force = live && ui.mode == workout_mode::ISOKINETIC && ui.iso[voltra::ISO_METRIC] == 0;
    // The damper resists the faster it is pulled: during a set, the peak power of the pull.
    const bool power = ui.mode == workout_mode::DAMPER && ready && st.loaded() && ui.mode_val >= 0 &&
                       now >= ui.editing_until && ui.set_active;
    // Isometric test: the force now during a test, then its peak; otherwise the force range.
    const bool isom = ui.mode == workout_mode::ISOMETRIC && ready && ui.mode_val >= 0;
    const bool isom_n = isom && ui.isom_metric == 0;
    const bool isom_test = isom && st.loaded() && ui.set_active;
    const bool isom_peak = isom && st.loaded() && !isom_test && ui.isom_result;
    // Cardio: during a session the pace per 500 m, otherwise the resistance level.
    const bool cardio = ui.mode == workout_mode::ROWING && ready;
    const bool session = cardio && st.loaded();
    if (session) {
        char v[12];
        workout_mode::clock(v, sizeof(v), st.cardio.pace_tenths / 10);
        lv_label_set_text(ui.lbl_weight, v);
        lv_label_set_text(ui.lbl_weight_frac, "");
        set_obj_hidden(ui.lbl_weight_frac, true);
    } else if (distance) {
        set_big_value(ui.lbl_weight, ui.lbl_weight_frac, st.sled_distance_mm() / 100, false, true);
    } else if (isom) {
        const int tenths = isom_test ? st.isom_force : isom_peak ? st.isom_peak : ui.mode_val * 10;
        set_big_value(ui.lbl_weight, ui.lbl_weight_frac, workout_mode::isometric_shown(tenths, isom_n, kg()) * 10,
                      false, false);
    } else if (power) {
        set_big_value(ui.lbl_weight, ui.lbl_weight_frac, st.pull_peak_w * 10, false, false);
    } else if (force) {
        set_big_value(ui.lbl_weight, ui.lbl_weight_frac, workout_mode::newtons(st.target_tenths) * 10, false, false);
    } else if (live) {
        set_big_value(ui.lbl_weight, ui.lbl_weight_frac, workout_mode::live_x10(st.target_tenths, kg()),
                      false, kg());
    } else if (wt || ui.mode_val < 0) {
        set_big_value(ui.lbl_weight, ui.lbl_weight_frac, units::weight_from_lb(ui.weight, kg()), false, kg());
    } else {
        char w[12], f[4];
        workout_mode::split(ui.mode, ui.mode_val, kg(), w, sizeof(w), f, sizeof(f));
        lv_label_set_text(ui.lbl_weight, w);
        lv_label_set_text(ui.lbl_weight_frac, f);
        set_obj_hidden(ui.lbl_weight_frac, !f[0]);
    }
    char unit[24];
    snprintf(unit, sizeof(unit), "%s", force || isom_n ? "N" : distance ? "m" : live ? wunit() : workout_mode::unit(ui.mode, kg()));
    if (power) snprintf(unit, sizeof(unit), "W\nPeak");
    else if (ui.mode == workout_mode::DAMPER && ui.mode_val >= 0)
        snprintf(unit, sizeof(unit), "%s\n%s", workout_mode::unit(ui.mode, kg()), workout_mode::damper_numeral(ui.mode_val));
    const int band_max = units::from_lb(ui.mode_val, kg());
    if (live && ui.mode == workout_mode::BAND && !(kg() && band_max >= 1000)) {   // no room beside "100.0"
        char v[16];
        units::format(v, sizeof(v), band_max, false, kg());
        snprintf(unit, sizeof(unit), "%s\n/%s", workout_mode::unit(ui.mode, kg()), v);
    }
    if (session) unit[0] = 0;   // no room beside "4:24": it goes on the line below
    lv_label_set_text(ui.lbl_unit, unit);
    // The damper's level sits centred under "Factor".
    lv_obj_set_style_text_align(ui.lbl_unit, ui.mode == workout_mode::DAMPER && !power ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
    lv_point_t unit_size;
    lv_txt_get_size(&unit_size, unit, &font_poppins_26, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    // Centre the number alone: pad the row's left by what the unit takes up on its right
    // (its text, 8 px padding, less the row's 2 px overlap), so the unit hangs off the side.
    lv_obj_set_style_pad_left(ui.row_weight,
                              session ? 0 : unit_size.x + 6,
                              0);
    set_obj_hidden(ui.row_weight, !weight_known);
    set_obj_hidden(ui.lbl_link, weight_known);
    if (!weight_known)
        lv_label_set_text(ui.lbl_link, no_value ? "" : ready ? "..." : connected ? "Connecting..." : "Not Connected");

    bool loaded = st.loaded();
    bool pending = now < ui.toggle_pending_until && loaded != ui.toggle_target_loaded;

    // A tap-to-load runs briefly through the auto-load states; show it as loading rather
    // than asking for a pull.
    const bool tap_loading = now < ui.toggle_pending_until && ui.toggle_target_loaded;
    const bool auto_loading = connected && !tap_loading &&
                              (st.auto_loading() || now < ui.auto_load_pending_until);
    bool load_pulse = false;
    bool step = false, step_dots = false;   // a step of the Voltra's auto load, by its own words
    int count = 0;
    if (auto_loading && !loaded) {
        // Only from the countdown on: right after the start the status can still be the
        // "loaded" left from the last auto load.
        if (st.direct_load_countdown_ms > 0 && st.direct_load_countdown_ms <= 3000) ui.auto_load_run = true;
    } else if (ui.auto_load_run && loaded && ui.check_until == 0) {
        ui.check_until = now + CHECK_MS;    // the countdown has just finished
    }
    const bool check = ui.auto_load_run && loaded && now < ui.check_until;
    const bool coming_on = ui.auto_load_run && loaded && !check && st.engaging();
    if (!auto_loading && !check && !coming_on) {
        ui.auto_load_run = false;
        ui.check_until = 0;
    }
    if (!weight_known && !no_value) {
        lv_label_set_text(ui.lbl_state, "");   // the big link message says it all
    } else if (auto_loading && !loaded) {
        // The Voltra's auto load: waiting for the cable to be pulled out and held, then
        // a 3 s countdown before it loads.
        const int ms = st.direct_load_countdown_ms;
        if (ms > 0 && ms <= 3000) count = (ms + 999) / 1000;
        step = true;
        step_dots = count == 0;
        lv_label_set_text(ui.lbl_state, "Pull & Stabilize");
        lv_obj_set_style_text_color(ui.lbl_state, C_TEXT, 0);
        lv_obj_set_style_text_color(ui.lbl_weight, C_IDLE_NUM, 0);
    } else if (pending) {
        lv_label_set_text(ui.lbl_state, ui.toggle_target_loaded ? (started ? "Starting..." : "Loading...") : started ? "Stopping..." : "Unloading...");
        lv_obj_set_style_text_color(ui.lbl_state, C_TEXT, 0);
        lv_obj_set_style_text_color(ui.lbl_weight, loaded ? C_LOADED : C_IDLE_NUM, 0);
    } else if (check || coming_on) {
        // The weight is on (and shown so) from here; a tap unloads it.
        step = true;
        step_dots = coming_on;
        lv_label_set_text(ui.lbl_state, check ? "Pull & Stabilize" : "Progressive Loading");
        lv_obj_set_style_text_color(ui.lbl_state, check ? C_TEXT : C_LOADED, 0);
        lv_obj_set_style_text_color(ui.lbl_weight, C_LOADED, 0);
    } else if (loaded) {
        lv_label_set_text(ui.lbl_state, started ? "Tap to Stop" : "Tap to Unload");
        lv_obj_set_style_text_color(ui.lbl_state, C_TEXT, 0);
        lv_obj_set_style_text_color(ui.lbl_weight, C_LOADED, 0);
    } else if (st.voltra_settings) {   // nothing yet while it is not clear whether the mode is being left
        lv_label_set_text(ui.lbl_state, st.voltra_window ? "Menu open on Voltra" : "");
        lv_obj_set_style_text_color(ui.lbl_state, C_TEXT, 0);
    } else if (st.activation == 0) {
        lv_label_set_text(ui.lbl_state, "VOLTRA NOT ACTIVATED");
        lv_obj_set_style_text_color(ui.lbl_state, C_DANGER, 0);
        lv_obj_set_style_text_color(ui.lbl_weight, C_IDLE_NUM, 0);
    } else {
        lv_label_set_text(ui.lbl_state, started ? "Tap to Start" : "Tap to Load");
        lv_obj_set_style_text_color(ui.lbl_state, mode_colour(), 0);
        lv_obj_set_style_text_color(ui.lbl_weight, C_IDLE_NUM, 0);
        load_pulse = true;
    }
    // Both place the status text: put it back before the other one moves it.
    if (!step) set_step_title(false);
    set_load_pulse(load_pulse);
    if (step) set_step_title(true);
    set_obj_hidden(ui.lbl_count, count == 0);
    if (count) lv_label_set_text_fmt(ui.lbl_count, "%d", count);
    // In the other modes the number has the mode's colour, as on the Voltra: dim until loaded.
    if (!wt) {
        const lv_color_t c = mode_colour();
        lv_obj_set_style_text_color(ui.lbl_weight, loaded ? c : lv_color_mix(c, C_BG, LV_OPA_20), 0);
    }
    match_frac_colour(ui.lbl_weight, ui.lbl_weight_frac);

    refresh_top();

    // During a set the bubbles give way to big set / rep counters.
    const bool set_mode = ready && loaded && ui.set_active && !distance;   // the distance is what counts there
    set_step_dots(step_dots && !set_mode);
    set_obj_hidden(ui.lbl_check, !check || set_mode);
    lv_obj_t *const set_widgets[] = {ui.lbl_set_cap, ui.lbl_set_num, ui.lbl_rep_cap};
    for (lv_obj_t *o : set_widgets) {
        if (set_mode) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    // No rep counted yet: pulsing dots in place of a 0.
    const bool waiting_for_rep = set_mode && !isom && !cardio && st.reps == 0;
    set_obj_hidden(ui.lbl_rep_num, !set_mode || waiting_for_rep);
    set_rep_dots(waiting_for_rep);
    lv_label_set_text(ui.lbl_set_cap, isom || cardio ? "Time" : "Set");
    lv_label_set_text(ui.lbl_rep_cap, isom ? "Peak" : cardio ? (st.cardio.goal_m > 0 ? "Left" : "Meters") : "Reps");
    const int peak = workout_mode::isometric_shown(st.isom_peak, isom_n, kg());
    refresh_unload_line(ready && !set_mode, set_mode, waiting_for_rep);
    // Cardio has a line of its own under the big number, so its captions go below the counters.
    if (cardio != ui.caps_below) {
        ui.caps_below = cardio;
        const int num_y = cardio ? 70 : 86, cap_y = cardio ? 106 : 38;
        lv_obj_align(ui.lbl_set_num, LV_ALIGN_CENTER, -64, num_y);
        lv_obj_align(ui.lbl_rep_num, LV_ALIGN_CENTER, 64, num_y);
        lv_obj_align(ui.lbl_set_cap, LV_ALIGN_CENTER, -64, cap_y);
        lv_obj_align(ui.lbl_rep_cap, LV_ALIGN_CENTER, 64, cap_y);
    }
    lv_obj_set_style_text_font(ui.lbl_set_num, cardio ? &font_poppins_bold_44 : &font_poppins_bold_64, 0);
    lv_obj_set_style_text_font(ui.lbl_rep_num, cardio ? &font_poppins_bold_44 : isom && peak >= 1000 ? &font_poppins_bold_53 : &font_poppins_bold_64, 0);
    if (isom_test) {
        lv_label_set_text_fmt(ui.lbl_set_num, "%d", st.isom_ms / 1000);
        lv_label_set_text_fmt(ui.lbl_rep_num, "%d", peak);
    } else if (cardio && set_mode) {
        char v[12];
        workout_mode::clock(v, sizeof(v), st.cardio.ms / 1000);
        lv_label_set_text(ui.lbl_set_num, v);
        lv_label_set_text_fmt(ui.lbl_rep_num, "%d", st.cardio.shown_m());
    } else if (set_mode) {
        lv_label_set_text_fmt(ui.lbl_set_num, "%u", (unsigned)st.sets);
        lv_label_set_text_fmt(ui.lbl_rep_num, "%u", (unsigned)st.reps);
    }

    // With an accessory on, the resistance changes through the rep. During a set the big
    // number follows it, as on the Voltra, while the cable is moving (between reps the
    // cable goes slack and the reading falls towards 0) and unless the dial is being
    // turned, when it shows the base being set.
    const bool accessory_on = wt && (ui.chains > 0 || ui.ecc != 0);
    const bool moving = st.rep_phase >= 1 && st.rep_phase <= 3;
    if (set_mode && !step && accessory_on && moving && st.live_force_tenths >= 0 && now >= ui.editing_until) {
        set_big_value(ui.lbl_weight, ui.lbl_weight_frac, units::from_lb_tenths(st.live_force_tenths, kg()), false,
                      kg());
        char base[20];
        format_weight(base, sizeof(base), ui.weight);
        lv_label_set_text_fmt(ui.lbl_state, "Live  (base %s)", base);
        lv_obj_set_style_text_color(ui.lbl_state, C_TEXT, 0);
    }

    // reps / live force (small line, outside a set)
    if (sled && !loaded) {
        if (!weight_known) lv_label_set_text(ui.lbl_reps, "");
        else if (ui.cardio_result) lv_label_set_text_fmt(ui.lbl_reps, "%d.%d m   Reps %u", st.pulled_mm / 1000, st.pulled_mm % 1000 / 100,
                                                    (unsigned)st.reps);
        else if (st.sled_preset > 0)
            lv_label_set_text(ui.lbl_reps, workout_mode::SLED_PRESETS[st.sled_preset - 1].name);
        else lv_label_set_text(ui.lbl_reps, "Custom");
    } else if (distance && st.sled_goal() > 0) {
        lv_label_set_text_fmt(ui.lbl_reps, "%d.%d of %d.%d m", st.pulled_mm / 1000, st.pulled_mm % 1000 / 100,
                              st.sled_goal_mm / 1000, st.sled_goal_mm % 1000 / 100);
    } else if (distance) {
        lv_label_set_text_fmt(ui.lbl_reps, "Reps %u", (unsigned)st.reps);
    } else if (session) {
        lv_label_set_text_fmt(ui.lbl_reps, "/500m   %d s/m", st.cardio.strokes_min);
    } else if (cardio) {
        char v[12];
        workout_mode::clock(v, sizeof(v), st.cardio.ms / 1000);
        if (ui.cardio_result) lv_label_set_text_fmt(ui.lbl_reps, "%d m   %s", st.cardio.distance_m, v);
        else lv_label_set_text(ui.lbl_reps, "Resistance");
    } else if (set_mode || step) {
        lv_label_set_text(ui.lbl_reps, "");
    } else if (isom && ui.isom_result) {
        char p[24] = "", v[24] = "";
        const int pct = workout_mode::percent_of_body(st.isom_peak, ui.body);
        if (pct >= 0) snprintf(p, sizeof(p), "   %d%%", pct);
        if (!isom_peak) snprintf(v, sizeof(v), " %d %s", peak, isom_n ? "N" : wunit());   // unloaded: not the big number
        lv_label_set_text_fmt(ui.lbl_reps, "Peak%s%s", v, p);
    } else if (isom) {
        lv_label_set_text_fmt(ui.lbl_reps, "Max time %d s",
                              workout_mode::ISOMETRIC_RANGES[workout_mode::isometric_index(ui.mode_val)].s);
    } else if (ready && loaded) {
        const set_count::Count n = ui.last_set.shown();
        if (n.reps > 0 || n.set > 0) {
            lv_label_set_text_fmt(ui.lbl_reps, "Set %d   Reps %d", n.set, n.reps);
        } else if (st.force_known && st.force_lb > 0) {
            // At rest the Voltra can report a negative force (seen: -17 kg with 104 kg
            // loaded, before the first rep), which says nothing useful: show pulls only.
            char f[20];
            format_lb(f, sizeof(f), st.force_lb, false);
            lv_label_set_text_fmt(ui.lbl_reps, "%s on cable", f);
        } else {
            lv_label_set_text(ui.lbl_reps, "");
        }
    } else {
        lv_label_set_text(ui.lbl_reps, "");
    }

    // Isometric test: the force range among the five, while that is the big number.
    set_choice_dots(ui.range_dot, workout_mode::ISOMETRIC_RANGE_COUNT,
                    isom && !isom_test && !isom_peak ? workout_mode::ISOMETRIC_RANGE_COUNT : 0,
                    workout_mode::isometric_index(ui.mode_val));

    refresh_mode_button();

    refresh_nudges();

    if (set_mode) {
        lv_obj_add_flag(ui.btn_gear, LV_OBJ_FLAG_HIDDEN);
        for (auto &n : ui.nudges) lv_obj_add_flag(n.btn, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(ui.btn_gear, LV_OBJ_FLAG_HIDDEN);
        for (auto &n : ui.nudges) set_obj_hidden(n.btn, no_value || sled);
    }
}

void on_center_clicked(lv_event_t *)
{
    VClient &c = VClient::instance();
    if (!ui.st.connected()) {
        haptics_buzz();
        return;
    }
    if (ui.st.conn != ConnState::Ready) {
        haptics_buzz();
        return;
    }
    // Push any pending dial edits first so the device loads the weight on screen.
    flush_pending(millis() + SEND_DEBOUNCE_MS);
    if (!ui.st.loaded() && (ui.st.auto_loading() || millis() < ui.auto_load_pending_until)) {
        // Tapping during auto load cancels it.
        ui.auto_load_pending_until = 0;
        c.unload();
        haptics_click();
        refresh_main();
        return;
    }
    bool loaded = ui.st.loaded();
    // Nor before it is known what is on, right after connecting.
    if (!loaded && (ui.st.voltra_settings || ui.st.fitness_mode < 0 ||
                    (ui.mode == workout_mode::SLED && ui.st.sled_distance < 0))) {
        haptics_buzz();
        return;
    }
    ui.toggle_target_loaded = !loaded;
    ui.toggle_pending_until = millis() + TOGGLE_PENDING_MS;
    // load() picks a plain load or, with the cable pulled out, a direct load.
    if (loaded) c.unload(); else { ui.isom_result = ui.cardio_result = false; c.load(); }
    haptics_double();
    refresh_main();
}

/** Auto load belongs to weight training. */
bool can_auto_load() { return ui.st.conn == ConnState::Ready && weight_mode() && !ui.st.loaded() && !ui.st.auto_loading() &&
                              !ui.st.voltra_settings; }

/** Cardio and sled pull at rest: what is run can be chosen. */
bool can_choose_run() { return ui.st.conn == ConnState::Ready && workout_mode::is_started(ui.mode) && !ui.st.loaded() &&
                               !ui.st.voltra_settings && ui.mode_val >= 0 && !ui.toggle_pending_until &&
                               (ui.mode != workout_mode::SLED || ui.st.sled_distance >= 0); }

/** Row or ski, as with the two tabs on the Voltra; also clears the last result. */
void choose_ski(bool ski)
{
    if (ui.mode != workout_mode::ROWING || ui.ski < 0 || !can_choose_run()) {
        haptics_buzz();
        return;
    }
    if (ski == (ui.ski == 1) && !ui.cardio_result) return;
    haptics_click();
    flush_pending(millis() + SEND_DEBOUNCE_MS);   // the level still belongs to the other one
    if (ski != (ui.ski == 1)) VClient::instance().setSki(ski);
    ui.cardio_result = false;
    refresh_main();
}

void refresh_distance();

/**
 * Press and hold in cardio and sled pull: the distances, once the ring is full. It starts nothing.
 *
 * In weight training: start the Voltra's auto load (loads once the cable is pulled and held).
 * It starts only once the ring of dots is full; letting go or sliding off before cancels.
 */
void on_center_hold(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_LONG_PRESSED) {
        if (!can_auto_load() && !can_choose_run()) {
            haptics_buzz();
            return;
        }
        haptics_tick();
        set_holding(true);
    } else if (code != LV_EVENT_PRESSING) {   // released, or the finger slid off
        set_holding(false);
        return;
    }
    if (!ui.holding) return;
    if (!can_auto_load() && !can_choose_run()) {   // something changed on the Voltra meanwhile
        set_holding(false);
        return;
    }
    // Twice as fast for the distances: that is only a menu.
    const bool choose = can_choose_run();
    const uint32_t held = (millis() - ui.hold_ring_since) * (choose ? 2 : 1);
    for (int i = 0; i < HOLD_DOTS; i++) {
        lv_obj_t *d = ui.hold_dot[i];
        const lv_color_t c = held >= i * HOLD_DOT_MS ? C_TEXT : C_HOLD_DOT;
        if (lv_obj_get_style_bg_color(d, 0).full != c.full) lv_obj_set_style_bg_color(d, c, 0);
    }
    if (held < HOLD_FILL_MS) return;
    set_holding(false);
    if (choose) {
        flush_pending(millis() + SEND_DEBOUNCE_MS);
        haptics_double();
        show(Screen::Distance);
        refresh_distance();
        lv_indev_wait_release(lv_indev_get_act());
        return;
    }
    flush_pending(millis() + SEND_DEBOUNCE_MS);
    ui.toggle_pending_until = 0;
    ui.auto_load_pending_until = millis() + AUTO_LOAD_PENDING_MS;
    VClient::instance().autoLoad();
    haptics_double();
    refresh_main();
}

void on_top_clicked(lv_event_t *)
{
    haptics_click();
    ui.start_pinned = ui.screen == Screen::Main;   // on the start screen: back
}

void on_gear_clicked(lv_event_t *);
void refresh_settings();
void refresh_band();
void refresh_iso();
void refresh_damper();
void refresh_isometric();
void refresh_row();

void build_main()
{
    ui.scr_main = make_screen();

    // top bar (tap -> start screen)
    // 10 px from the top edge to the text, the same margin as the settings button keeps
    // from the bottom edge (the 23 px line sits centred in the 44 px touch target).
    ui.btn_top = make_flat_button(ui.scr_main, 220, 44);
    lv_obj_align(ui.btn_top, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_add_event_cb(ui.btn_top, on_top_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_set_flex_flow(ui.btn_top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui.btn_top, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(ui.btn_top, 6, 0);
    ui.lbl_bt = make_label(ui.btn_top, &font_poppins_16, C_TEXT, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_pad_right(ui.lbl_bt, 6, 0);
    // Battery icon: a 26x14 outline with a tip, and a fill 3 px inside it.
    auto part = [](lv_obj_t *parent, int w, int h, int radius) {
        lv_obj_t *o = lv_obj_create(parent);
        lv_obj_remove_style_all(o);
        lv_obj_set_size(o, w, h);
        lv_obj_set_style_radius(o, radius, 0);
        lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        return o;
    };
    ui.bat = part(ui.btn_top, 29, 14, 0);
    ui.bat_body = part(ui.bat, 26, 14, 4);
    lv_obj_set_style_border_width(ui.bat_body, 2, 0);
    lv_obj_set_style_border_color(ui.bat_body, C_MUTED, 0);
    ui.bat_tip = part(ui.bat, 2, 6, 1);
    lv_obj_align(ui.bat_tip, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(ui.bat_tip, C_MUTED, 0);
    ui.bat_fill = part(ui.bat, BAT_FILL_W, 8, 2);
    lv_obj_align(ui.bat_fill, LV_ALIGN_LEFT_MID, 3, 0);
    bat_opa_cb(nullptr, LV_OPA_COVER);
    ui.lbl_bat = make_label(ui.btn_top, &font_poppins_16, C_TEXT, "");
    refresh_top();

    // sets / reps sit under the weight
    // Midway between the digits and the settings button: ~30 px from the letters to each.
    // Poppins' digits are a pixel taller than its capitals: smaller digits, the rest at 18 px.
    ui.lbl_reps = make_label(ui.scr_main, &font_poppins_digits_16, C_MUTED, "");
    lv_obj_align(ui.lbl_reps, LV_ALIGN_CENTER, 0, 30);

    // What lets go of the weight by itself, between that line and the settings button.
    ui.lbl_unload_icon = make_label(ui.scr_main, &font_icons_18, C_TEXT, ICON_UNLOAD);
    ui.lbl_unload = make_label(ui.scr_main, &font_poppins_14, C_TEXT, "");
    ui.lbl_rep_goal = make_label(ui.scr_main, &font_poppins_26, C_TEXT, "");
    for (lv_obj_t *o : {ui.lbl_unload_icon, ui.lbl_unload, ui.lbl_rep_goal}) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);

    // The holding time: a bar along the right edge that sinks, as on the Voltra.
    ui.arc_hold = lv_arc_create(ui.scr_main);
    lv_obj_remove_style(ui.arc_hold, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(ui.arc_hold, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(ui.arc_hold, 348, 348);
    lv_obj_center(ui.arc_hold);
    lv_arc_set_bg_angles(ui.arc_hold, 360 - HOLD_BAR_DEG, HOLD_BAR_DEG);
    for (lv_part_t part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
        lv_obj_set_style_arc_width(ui.arc_hold, 10, part);
        lv_obj_set_style_arc_rounded(ui.arc_hold, true, part);
    }
    lv_obj_set_style_arc_color(ui.arc_hold, C_TRACK, LV_PART_MAIN);
    lv_obj_set_style_arc_color(ui.arc_hold, C_TEXT, LV_PART_INDICATOR);
    lv_obj_add_flag(ui.arc_hold, LV_OBJ_FLAG_HIDDEN);

    // During a set: two big counters filling the space the bubbles use at rest.
    ui.lbl_set_cap = make_label(ui.scr_main, &font_poppins_22, C_MUTED, "Set");
    ui.lbl_rep_cap = make_label(ui.scr_main, &font_poppins_22, C_MUTED, "Reps");
    ui.lbl_set_num = make_label(ui.scr_main, &font_poppins_bold_64, C_TEXT, "0");
    ui.lbl_rep_num = make_label(ui.scr_main, &font_poppins_bold_64, C_TEXT, "0");
    lv_obj_t *const caps[] = {ui.lbl_set_cap, ui.lbl_rep_cap};
    lv_obj_align(ui.lbl_set_cap, LV_ALIGN_CENTER, -64, 38);
    lv_obj_align(ui.lbl_rep_cap, LV_ALIGN_CENTER, 64, 38);
    lv_obj_t *const nums[] = {ui.lbl_set_num, ui.lbl_rep_num};
    for (lv_obj_t *o : nums) {
        // centre the digits on their column however many there are
        lv_obj_set_width(o, o == ui.lbl_rep_num ? 150 : 120);   // four digits of newtons
        lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
    }
    // digits run from ~62 to ~108 px below centre, inside the ring
    lv_obj_align(ui.lbl_set_num, LV_ALIGN_CENTER, -64, 86);
    lv_obj_align(ui.lbl_rep_num, LV_ALIGN_CENTER, 64, 86);
    for (lv_obj_t *o : caps) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    for (lv_obj_t *o : nums) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);

    // Waiting-for-first-rep dots, sitting on the digits' baseline in the reps column.
    ui.rep_dots = lv_obj_create(ui.scr_main);
    lv_obj_remove_style_all(ui.rep_dots);
    lv_obj_set_size(ui.rep_dots, 72, 14);
    lv_obj_clear_flag(ui.rep_dots, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(ui.rep_dots, LV_ALIGN_CENTER, 64, 100);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *d = lv_obj_create(ui.rep_dots);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 14, 14);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, C_LOADED, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_30, 0);
        lv_obj_align(d, LV_ALIGN_LEFT_MID, i * 29, 0);
        ui.rep_dot[i] = d;
    }
    lv_obj_add_flag(ui.rep_dots, LV_OBJ_FLAG_HIDDEN);

    // centre: weight, tap to load/unload
    // The weight's touch target also covers the tap-to-load line at its top.
    ui.btn_center = make_flat_button(ui.scr_main, 236, 162);
    lv_obj_align(ui.btn_center, LV_ALIGN_CENTER, 0, -34);
    // Short-clicked, not clicked, so releasing a hold (auto load) is not also a tap.
    lv_obj_add_event_cb(ui.btn_center, on_center_clicked, LV_EVENT_SHORT_CLICKED, nullptr);
    for (lv_event_code_t code : {LV_EVENT_LONG_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
        lv_obj_add_event_cb(ui.btn_center, on_center_hold, code, nullptr);
    lv_obj_t *row = make_value_row(ui.btn_center, &font_poppins_bold_106, &ui.lbl_weight, &ui.lbl_weight_frac,
                                   &ui.lbl_unit);
    // "104.5 kg" (~276 px) is wider than the touch target; let it overhang.
    lv_obj_add_flag(ui.btn_center, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    ui.row_weight = row;
    ui.lbl_link = make_label(ui.btn_center, &font_poppins_30, C_MUTED, "Not Connected");
    lv_obj_align(ui.lbl_link, LV_ALIGN_CENTER, 0, -10);
    lv_obj_align(row, LV_ALIGN_CENTER, 0, -10);
    ui.lbl_state = make_label(ui.btn_center, &font_poppins_bold_14, C_MUTED, "");
    lv_obj_align(ui.lbl_state, LV_ALIGN_TOP_MID, 0, 0);
    ui.load_dot = lv_obj_create(ui.btn_center);
    lv_obj_remove_style_all(ui.load_dot);
    lv_obj_clear_flag(ui.load_dot, LV_OBJ_FLAG_CLICKABLE);   // taps go to the weight
    lv_obj_set_size(ui.load_dot, 8, 8);
    lv_obj_set_style_radius(ui.load_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ui.load_dot, C_LOADED, 0);
    lv_obj_set_style_shadow_color(ui.load_dot, C_LOADED, 0);
    lv_obj_set_style_shadow_width(ui.load_dot, 16, 0);
    lv_obj_align(ui.load_dot, LV_ALIGN_CENTER, 0, -12);
    lv_obj_add_flag(ui.load_dot, LV_OBJ_FLAG_HIDDEN);

    // Settings button, or the active mode in its place (refresh_mode_button). Same size
    // and place as the settings screen's way-out button, so one spot opens and closes it.
    // 10 px from the bottom edge.
    ui.btn_gear = make_pill_button(ui.scr_main, 104, 104, C_TRACK, "", nullptr);
    lv_obj_align(ui.btn_gear, LV_ALIGN_CENTER, 0, 118);
    lv_obj_add_event_cb(ui.btn_gear, on_gear_clicked, LV_EVENT_CLICKED, nullptr);
    ui.lbl_mode_ecc = make_label(ui.btn_gear, &font_icons_18, C_ECC, ICON_ECCENTRIC);
    ui.lbl_mode_chain = make_label(ui.btn_gear, &font_icons_18, C_CHAINS, ICON_CHAINS);
    ui.lbl_mode_pct = make_label(ui.btn_gear, &font_poppins_18, C_TEXT, "");
    ui.lbl_mode_kg = make_label(ui.btn_gear, &font_poppins_14, C_MUTED, "");
    lv_obj_align(ui.lbl_mode_kg, LV_ALIGN_CENTER, 0, 23);
    ui.lbl_mode_name = make_label(ui.btn_gear, &font_poppins_bold_14, C_TEXT, "");
    lv_obj_set_style_text_align(ui.lbl_mode_name, LV_TEXT_ALIGN_CENTER, 0);
    ui.lbl_mode_icon = make_label(ui.btn_gear, &font_icons_26, C_TEXT, "");
    for (lv_obj_t *o : {ui.lbl_mode_ecc, ui.lbl_mode_chain, ui.lbl_mode_pct, ui.lbl_mode_kg, ui.lbl_mode_name, ui.lbl_mode_icon})
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);

    // -0.5 / +0.5 kg buttons at the sides, below the weight.
    // 78 px, centres ~131 px from the screen centre, so the outer edge keeps the same 10 px
    // from the round edge as the settings button does at the bottom, and placed so the gap
    // to the settings button is ~34 px, the same as between the settings screen's buttons.
    make_choice_dots(ui.scr_main, ui.range_dot, workout_mode::ISOMETRIC_RANGE_COUNT);
    make_nudge(0, -113, 65);
    make_nudge(1, 113, 65);
    refresh_nudges();

    // Holding the weight: ten dots around it, clear of the finger, filling clockwise from
    // the top, and the Voltra's instruction in place of the top bar.
    auto plain = [](lv_obj_t *parent, int w, int h) {
        lv_obj_t *o = lv_obj_create(parent);
        lv_obj_remove_style_all(o);
        lv_obj_set_size(o, w, h);
        lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        return o;
    };
    constexpr int RING_R = 80, RING_DOT = 26;   // dots a third of the radius, as on the Voltra
    ui.hold_ring = plain(ui.scr_main, 2 * RING_R + RING_DOT, 2 * RING_R + RING_DOT);
    lv_obj_align(ui.hold_ring, LV_ALIGN_CENTER, 0, -40);
    for (int i = 0; i < HOLD_DOTS; i++) {
        const float a = 2.0f * (float)M_PI * i / HOLD_DOTS;
        lv_obj_t *d = plain(ui.hold_ring, RING_DOT, RING_DOT);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(d, C_HOLD_DOT, 0);
        lv_obj_align(d, LV_ALIGN_CENTER, (int)lroundf(RING_R * sinf(a)), -(int)lroundf(RING_R * cosf(a)));
        ui.hold_dot[i] = d;
    }
    lv_obj_add_flag(ui.hold_ring, LV_OBJ_FLAG_HIDDEN);
    ui.lbl_hold = make_label(ui.scr_main, &font_poppins_bold_14, C_TEXT, "Long Press to\nEngage Auto Load");
    lv_obj_set_style_text_align(ui.lbl_hold, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(ui.lbl_hold, -3, 0);
    lv_obj_align(ui.lbl_hold, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_add_flag(ui.lbl_hold, LV_OBJ_FLAG_HIDDEN);

    // Auto load: three dots or a tick where the line under the weight goes, and the
    // countdown over the weight.
    ui.step_dots = plain(ui.scr_main, 56, 12);
    lv_obj_align(ui.step_dots, LV_ALIGN_CENTER, 0, 30);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *d = plain(ui.step_dots, 12, 12);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, C_TEXT, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_30, 0);
        lv_obj_align(d, LV_ALIGN_LEFT_MID, i * 22, 0);
        ui.step_dot[i] = d;
    }
    lv_obj_add_flag(ui.step_dots, LV_OBJ_FLAG_HIDDEN);
    ui.lbl_check = make_label(ui.scr_main, &font_poppins_22, C_LOADED, LV_SYMBOL_OK);
    lv_obj_align(ui.lbl_check, LV_ALIGN_CENTER, 0, 30);
    lv_obj_add_flag(ui.lbl_check, LV_OBJ_FLAG_HIDDEN);
    ui.lbl_count = make_label(ui.btn_center, &font_poppins_bold_64, C_TEXT, "");
    lv_obj_align(ui.lbl_count, LV_ALIGN_CENTER, 0, -12);
    lv_obj_add_flag(ui.lbl_count, LV_OBJ_FLAG_HIDDEN);
}

void on_gear_clicked(lv_event_t *)
{
    if (ui.mode == workout_mode::BAND && ui.st.conn == ConnState::Ready) {   // under load too, as on the Voltra
        haptics_click();
        show(Screen::Band);
        refresh_band();
        return;
    }
    if (ui.mode == workout_mode::ISOKINETIC && ui.st.conn == ConnState::Ready) {   // under load too, as on the Voltra
        haptics_click();
        ui.iso_sel = ui.iso[voltra::ISO_MODE] == 1 ? voltra::ISO_CONST : voltra::ISO_SPEED;
        show(Screen::Iso);
        refresh_iso();
        return;
    }
    if (ui.mode == workout_mode::DAMPER && ui.st.conn == ConnState::Ready) {
        haptics_click();
        show(Screen::Damper);
        refresh_damper();
        return;
    }
    if (ui.mode == workout_mode::ISOMETRIC && ui.st.conn == ConnState::Ready) {
        haptics_click();
        show(Screen::Isometric);
        refresh_isometric();
        return;
    }
    if (ui.mode == workout_mode::ROWING && ui.ski == 0 && ui.st.conn == ConnState::Ready) {   // skiing has no settings
        haptics_click();
        show(Screen::Row);
        refresh_row();
        return;
    }
    if (!weight_mode()) {   // Chains, Eccentric etc. are for weight training only
        haptics_buzz();
        return;
    }
    haptics_click();
    show(Screen::Settings);
    refresh_settings();
}

// ---------------------------------------------------------------------------
// Settings menu (chains, inverse chains, eccentric, mountain)
// ---------------------------------------------------------------------------
/** Eccentric on at 25 %, or off. */
void toggle_ecc()
{
    ui.ecc = ui.ecc != 0 ? 0 : clampi(mode_setting(ROW_ECCENTRIC), 0, ecc_max());
    mark_ecc_changed();
    reshare_modes();
}

/**
 * A chain style on at its percentage, or off. Chains, inverse chains and mountain share one amount
 * and the flags pick the style, so turning one on turns the other two off.
 */
void toggle_style(ChainStyle s)
{
    if (style_amount(s) > 0) {
        ui.chains = 0;
    } else {
        if (ui.style != s) {
            ui.style = s;
            ui.style_dirty = true;
        }
        ui.chains = clampi(mode_setting(style_row(s)), 0, chains_max());
    }
    mark_chains_changed();
    reshare_modes();
}

// ---------------------------------------------------------------------------
// Setting a mode's percentage: hold its button, turn the knob
// ---------------------------------------------------------------------------
bool row_is_on(intptr_t row)
{
    if (row == ROW_ECCENTRIC) return ui.ecc != 0;
    if (row >= ROW_UNLOAD) return ui.unload[row - ROW_UNLOAD] > 0;
    return ui.chains > 0 && style_row(ui.style) == row;
}

constexpr const char *UNLOAD_KEYS[voltra::UNLOAD_KINDS] = {"reps", "holding"};

void load_mode_pcts()
{
    Preferences p;
    if (!p.begin("modes", true)) return;   // nothing stored yet
    uint8_t v[ROW_CLOSE] = {};
    if (p.getBytes("pct", v, sizeof(v)) == sizeof(v)) {
        for (int i = 1; i < ROW_CLOSE; i++) {
            if (v[i] >= 1 && v[i] <= 100) ui.mode_pct[i] = v[i];
        }
    }
    for (int i = 0; i < voltra::UNLOAD_KINDS; i++)
        ui.unload_goal[i] = clampi(p.getUChar(UNLOAD_KEYS[i], ui.unload_goal[i]), 1, voltra::UNLOAD_MAX[i]);
    p.end();
}

/** The settings with the button being set: the weight's or the band's. */
void refresh_menu()
{
    if (ui.screen == Screen::Band) refresh_band();
    else refresh_settings();
}

/** What an auto unload is on at, or 0: shown at once, sent when the knob rests. */
void set_unload(int kind, int value)
{
    ui.unload[kind] = value;
    ui.unload_dirty[kind] = true;
    ui.unload_changed = millis();
    ui.editing_until = ui.unload_changed + BAND_HOLD_MS;
}

/** Stop setting a percentage or an auto unload and keep it for good. */
void end_adjust()
{
    if (!ui.adjust_row) return;
    ui.adjust_row = 0;
    uint8_t was[ROW_CLOSE] = {};
    Preferences p;
    if (p.begin("modes", false)) {
        const bool stored = p.isKey("pct") && p.getBytes("pct", was, sizeof(was)) == sizeof(was);
        if (!stored || memcmp(was, ui.mode_pct, sizeof(was)) != 0) p.putBytes("pct", ui.mode_pct, sizeof(ui.mode_pct));
        for (int i = 0; i < voltra::UNLOAD_KINDS; i++)
            if (p.getUChar(UNLOAD_KEYS[i], 0) != ui.unload_goal[i]) p.putUChar(UNLOAD_KEYS[i], (uint8_t)ui.unload_goal[i]);
        p.end();
    }
    refresh_menu();
}

void start_adjust(intptr_t row)
{
    end_adjust();
    // A mode that is on starts from what it is on at, which may have been set on the Voltra.
    if (row >= ROW_UNLOAD) {
        const int kind = row - ROW_UNLOAD;
        if (row_is_on(row)) ui.unload_goal[kind] = clampi(ui.unload[kind], 1, voltra::UNLOAD_MAX[kind]);
    } else if (row_is_on(row)) {
        const int now_at = row == ROW_ECCENTRIC ? ui.ecc : ui.chains;
        if (now_at > 0) ui.mode_pct[row] = (uint8_t)(lb_mode() ? mode_amount::pct_of(now_at, ui.weight) : std::min(now_at, 100));
    }
    ui.adjust_row = row;
    ui.adjust_until = millis() + MODE_ADJUST_MS;
    haptics_double();
    refresh_menu();
}

/** Turn of the knob while setting: 1 % a click, 5 % when spun. A mode that is on follows. */
void adjust_by(int detents, int step)
{
    const intptr_t row = ui.adjust_row;
    ui.adjust_until = millis() + MODE_ADJUST_MS;
    if (row >= ROW_UNLOAD) {   // one rep or second a click
        const int kind = row - ROW_UNLOAD;
        const int v = clampi(ui.unload_goal[kind] + detents, 1, voltra::UNLOAD_MAX[kind]);
        if (v == ui.unload_goal[kind]) return;
        ui.unload_goal[kind] = v;
        if (row_is_on(row) && ui.st.conn == ConnState::Ready) set_unload(kind, v);
        haptics_tick();
        refresh_menu();
        return;
    }
    if (row == ROW_ECCENTRIC && ui.ecc < 0) {   // below zero, as set on the Voltra: go on from there
        const int v = mode_amount::turned(ui.ecc, apply_step(ui.ecc, detents, step), ecc_max());
        if (v == ui.ecc || ui.st.conn != ConnState::Ready) return;
        ui.ecc = v;
        if (v > 0) ui.mode_pct[row] = (uint8_t)(lb_mode() ? mode_amount::pct_of(v, ui.weight) : std::min(v, 100));
        mark_ecc_changed();
        reshare_modes();
        haptics_tick();
        refresh_settings();
        return;
    }
    const int max = row == ROW_ECCENTRIC ? ui.st.max_ecc_pct : ui.st.max_chains_pct;
    const int v = clampi(apply_step(ui.mode_pct[row], detents, step), 1, std::min(max, 100));
    if (v == ui.mode_pct[row]) return;
    ui.mode_pct[row] = (uint8_t)v;
    if (row_is_on(row) && ui.st.conn == ConnState::Ready) {
        if (row == ROW_ECCENTRIC) {
            ui.ecc = mode_setting(row);
            mark_ecc_changed();
        } else {
            ui.chains = mode_setting(row);
            mark_chains_changed();
        }
        reshare_modes();
    }
    haptics_tick();
    refresh_settings();
}

void on_mode_hold(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        ui.hold_since = millis();
        ui.hold_done = false;
    } else if (!ui.hold_done && millis() - ui.hold_since >= MODE_HOLD_MS) {
        ui.hold_done = true;
        start_adjust((intptr_t)lv_obj_get_user_data(lv_event_get_target(e)));
    }
    if (ui.adjust_row) ui.adjust_until = millis() + MODE_ADJUST_MS;   // not while a finger is on it
}

void on_settings_row(lv_event_t *e)
{
    lv_obj_t *btn = lv_event_get_target(e);
    const intptr_t row = (intptr_t)lv_obj_get_user_data(btn);
    if (ui.hold_done && row != ROW_CLOSE) {   // lifting the finger after a hold is not a tap
        ui.hold_done = false;
        return;
    }
    const bool was_adjusting = ui.adjust_row != 0;
    end_adjust();
    if (row == ROW_CLOSE) {
        haptics_click();
        flush_pending(millis() + SEND_DEBOUNCE_MS);
        show(Screen::Main);
        refresh_main();
        return;
    }
    if (was_adjusting) {   // a tap only finishes setting the percentage
        haptics_click();
        return;
    }
    if (ui.st.conn != ConnState::Ready) {
        haptics_buzz();
        return;
    }
    switch (row) {
        case ROW_ECCENTRIC: toggle_ecc(); break;
        case ROW_CHAINS: toggle_style(ChainStyle::Chains); break;
        case ROW_INVERSE: toggle_style(ChainStyle::Inverse); break;
        case ROW_MOUNTAIN: toggle_style(ChainStyle::Mountain); break;
        case ROW_UNLOAD:
        case ROW_HOLDING: {
            const int kind = row - ROW_UNLOAD;
            if (ui.unload[kind] < 0) {   // not read yet
                haptics_buzz();
                return;
            }
            set_unload(kind, ui.unload[kind] ? 0 : ui.unload_goal[kind]);
            break;
        }
        default: break;
    }
    haptics_click();
    refresh_menu();
}

/** One round mode button: the mode's icon, a small title, and OFF or its amount (percent, kg). */
void make_bubble(Ui::Bubble &b, const char *icon, const char *title, intptr_t row, int x, int y)
{
    b.btn = make_pill_button(ui.scr_settings, 104, 104, C_TRACK, "", nullptr);
    lv_obj_align(b.btn, LV_ALIGN_CENTER, x, y);
    lv_obj_set_user_data(b.btn, (void *)row);
    lv_obj_add_event_cb(b.btn, on_settings_row, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(b.btn, on_mode_hold, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(b.btn, on_mode_hold, LV_EVENT_PRESSING, nullptr);
    b.icon = make_label(b.btn, &font_icons_26, C_TEXT, icon);
    lv_obj_align(b.icon, LV_ALIGN_CENTER, 0, -30);
    b.title = make_label(b.btn, &font_poppins_14, C_MUTED, title);
    lv_obj_align(b.title, LV_ALIGN_CENTER, 0, -8);
    b.value = make_label(b.btn, &font_poppins_18, C_TEXT, "--");
    lv_obj_align(b.value, LV_ALIGN_CENTER, 0, 12);
    // "23.0 kg": at the text's bottom edge, 40 px below centre, the bubble is ~66 px wide
    b.sub = make_label(b.btn, &font_poppins_14, C_MUTED, "");
    lv_obj_align(b.sub, LV_ALIGN_CENTER, 0, 30);
}

/**
 * A mode bubble: OFF, or its amount as percent with the weight it adds below. While its
 * percentage is being set it shows that, on or off, and the other bubbles fade back.
 */
void set_bubble(Ui::Bubble &b, intptr_t row, lv_color_t colour)
{
    const bool ecc = row == ROW_ECCENTRIC;
    const bool on = row_is_on(row);
    const bool adjusting = ui.adjust_row == row;
    const bool active = on || adjusting;
    if (active) {
        // The other accessory that is (or would be) on together with this one.
        const int other = ecc ? ui.chains : ui.ecc;
        const Applied a = on ? (ecc ? ecc_applied() : chains_applied()) : applied(mode_setting(row), other);
        char k[20];
        lv_label_set_text_fmt(b.value, ecc ? "%+d%%" : "%d%%", adjusting && !(ecc && ui.ecc < 0) ? ui.mode_pct[row] : a.pct);
        format_lb(k, sizeof(k), a.lb, ecc);
        lv_label_set_text(b.sub, k);
    } else {
        lv_label_set_text(b.value, "OFF");
    }
    set_obj_hidden(b.sub, !active || ui.weight <= 0);
    lv_obj_set_style_border_width(b.btn, adjusting ? 4 : 2, 0);
    lv_obj_set_style_border_color(b.btn, adjusting ? C_TEXT : on ? colour : C_TRACK, 0);
    lv_obj_set_style_bg_color(b.btn, on ? colour : C_CARD, 0);
    lv_obj_set_style_bg_opa(b.btn, on ? LV_OPA_20 : LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(b.value, adjusting ? &font_poppins_22 : &font_poppins_18, 0);
    lv_obj_set_style_text_color(b.icon, active ? colour : C_TEXT, 0);
    lv_obj_set_style_text_color(b.title, active ? colour : C_MUTED, 0);
    lv_obj_set_style_opa(b.btn, ui.adjust_row && !adjusting ? LV_OPA_40 : LV_OPA_COVER, 0);
}

void refresh_settings()
{
    set_bubble(ui.bub_ecc, ROW_ECCENTRIC, C_ECC);
    // one amount, three styles: only the live style's bubble shows it
    set_bubble(ui.bub_chains, ROW_CHAINS, style_colour(ChainStyle::Chains));
    set_bubble(ui.bub_inverse, ROW_INVERSE, style_colour(ChainStyle::Inverse));
    set_bubble(ui.bub_mountain, ROW_MOUNTAIN, style_colour(ChainStyle::Mountain));
    refresh_unload(ui.unload_btn[0]);
}

/** Weight and band: OFF, or the reps and the seconds held after which the Voltra lets go of the weight. */
void refresh_unload(Ui::BandButton (&btn)[voltra::UNLOAD_KINDS])
{
    for (int i = 0; i < voltra::UNLOAD_KINDS; i++) {
        Ui::BandButton &b = btn[i];
        const bool adjusting = ui.adjust_row == ROW_UNLOAD + i;
        char v[12] = "OFF";
        if (ui.unload[i] < 0 && !adjusting) strcpy(v, "--");
        else if (adjusting || ui.unload[i] > 0)
            snprintf(v, sizeof(v), i == voltra::UNLOAD_HOLD ? "%u s" : "%u reps", (uint8_t)(adjusting ? ui.unload_goal[i] : ui.unload[i]));
        set_band_button(b, ui.unload[i] > 0, v);
        lv_obj_set_style_border_width(b.btn, adjusting ? 4 : 2, 0);
        if (adjusting) lv_obj_set_style_border_color(b.btn, C_TEXT, 0);
        lv_obj_set_style_opa(b.btn, ui.adjust_row && !adjusting ? LV_OPA_40 : LV_OPA_COVER, 0);
    }
}

/** At the top and in the middle of both settings; a tap switches one, holding it sets the seconds or reps. */
void make_unload_buttons(lv_obj_t *scr, Ui::BandButton (&btn)[voltra::UNLOAD_KINDS])
{
    make_band_button(scr, on_settings_row, btn[voltra::UNLOAD_REPS], ICON_UNLOAD, "Auto\nUnload", ROW_UNLOAD, 0, 0);
    make_band_button(scr, on_settings_row, btn[voltra::UNLOAD_HOLD], ICON_HOLDING, "Holding\nTime", ROW_HOLDING, 0, -118);
    for (Ui::BandButton &b : btn) {
        lv_obj_set_style_text_font(b.value, &font_poppins_16, 0);
        lv_obj_add_event_cb(b.btn, on_mode_hold, LV_EVENT_PRESSED, nullptr);
        lv_obj_add_event_cb(b.btn, on_mode_hold, LV_EVENT_PRESSING, nullptr);
    }
}

void build_settings()
{
    ui.scr_settings = make_screen();

    // Six round buttons evenly around a circle, 60 degrees apart, and one in the middle, with
    // the way out at the very bottom: the two auto unloads, the four modes, and the settings icon that brought you here.
    // Centres on a 118 px radius: neighbours are 118 px apart (a 14 px gap between 104 px
    // buttons), and the outer edges stay 10 px from the edge of the 180 px-radius screen.
    make_unload_buttons(ui.scr_settings, ui.unload_btn[0]);
    make_bubble(ui.bub_ecc,      ICON_ECCENTRIC, "Eccentric", ROW_ECCENTRIC, -102, -59);
    make_bubble(ui.bub_chains,   ICON_CHAINS,    "Chains",    ROW_CHAINS,     102, -59);
    make_bubble(ui.bub_inverse,  ICON_INVERSE,   "Inverse",   ROW_INVERSE,    102,  59);
    make_bubble(ui.bub_mountain, ICON_MOUNTAIN,  "Mountain",  ROW_MOUNTAIN,  -102,  59);

    ui.btn_settings_done = make_pill_button(ui.scr_settings, 104, 104, C_TRACK, "", nullptr);
    lv_obj_align(ui.btn_settings_done, LV_ALIGN_CENTER, 0, 118);
    lv_obj_set_style_bg_color(ui.btn_settings_done, C_CARD, 0);
    lv_obj_set_style_bg_opa(ui.btn_settings_done, LV_OPA_COVER, 0);
    lv_obj_set_user_data(ui.btn_settings_done, (void *)(intptr_t)ROW_CLOSE);
    lv_obj_add_event_cb(ui.btn_settings_done, on_settings_row, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *icon = make_label(ui.btn_settings_done, &font_icons_34, C_LOADED, ICON_WEIGHT);
    lv_obj_center(icon);
}

// ---------------------------------------------------------------------------
// Resistance band settings
// ---------------------------------------------------------------------------
enum BandRow : intptr_t { BAND_LENGTH = 1, BAND_ROM, BAND_INVERSE, BAND_CURVE, BAND_CLOSE };

void set_band_button(Ui::BandButton &b, bool on, const char *value)
{
    const lv_color_t c = mode_colour();
    lv_label_set_text(b.value, value);
    lv_obj_set_style_border_color(b.btn, on ? c : C_TRACK, 0);
    lv_obj_set_style_bg_color(b.btn, on ? c : C_CARD, 0);
    lv_obj_set_style_bg_opa(b.btn, on ? LV_OPA_20 : LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(b.icon, on ? c : C_TEXT, 0);
    lv_obj_set_style_text_color(b.title, on ? c : C_MUTED, 0);
}

void adopt_band()
{
    ui.experience = ui.st.experience;
    ui.isom_metric = ui.st.isom_metric;
    if (!ui.body_dirty) ui.body = ui.st.body_100g;
    if (!ui.wear_dirty) ui.wear = ui.st.row_wear;
    if (!ui.iso_dirty) memcpy(ui.iso, ui.st.iso, sizeof(ui.iso));
    for (int i = 0; i < voltra::UNLOAD_KINDS; i++)
        if (!ui.unload_dirty[i]) ui.unload[i] = ui.st.unload[i];
    if (ui.len_dirty) return;
    ui.len_cm = ui.st.band_len_cm;
    ui.by_rom = ui.st.band_rom;
    ui.inverse = ui.st.band_inverse;
    ui.log_curve = ui.st.band_log;
}

/** Length and range of motion are two ways to set the stretch: one of them is on. */
void refresh_band()
{
    char v[16] = "--";
    if (ui.len_cm >= 0) snprintf(v, sizeof(v), "%d cm", ui.len_cm);
    set_band_button(ui.band_len, ui.by_rom == 0, v);
    set_band_button(ui.band_rom, ui.by_rom == 1, ui.by_rom < 0 ? "--" : ui.by_rom ? "ON" : "OFF");
    set_band_button(ui.band_inv, ui.inverse == 1, ui.inverse < 0 ? "--" : ui.inverse ? "ON" : "OFF");
    // A choice of two rather than on or off, so it is never lit.
    set_band_button(ui.band_curve, false, ui.log_curve < 0 ? "--" : ui.log_curve ? "Logarithm" : "Power Law");
    lv_label_set_text(ui.band_curve.icon, ui.log_curve == 0 ? ICON_POWER_LAW : ICON_LOGARITHM);
    refresh_unload(ui.unload_btn[1]);
    for (Ui::BandButton *b : {&ui.band_len, &ui.band_rom, &ui.band_inv, &ui.band_curve})
        lv_obj_set_style_opa(b->btn, ui.adjust_row ? LV_OPA_40 : LV_OPA_COVER, 0);
}

void on_band_row(lv_event_t *e)
{
    const intptr_t row = (intptr_t)lv_obj_get_user_data(lv_event_get_target(e));
    if (ui.adjust_row) {   // a tap finishes setting the reps
        end_adjust();
        if (row != BAND_CLOSE) {
            haptics_click();
            return;
        }
    }
    if (row == BAND_CLOSE) {
        haptics_click();
        flush_pending(millis() + SEND_DEBOUNCE_MS);
        show(Screen::Main);
        refresh_main();
        return;
    }
    if (ui.st.conn != ConnState::Ready || ui.by_rom < 0 || ui.inverse < 0 || ui.log_curve < 0) {
        haptics_buzz();
        return;
    }
    VClient &c = VClient::instance();
    if (row == BAND_INVERSE) {
        ui.inverse = !ui.inverse;
        c.setBandInverse(ui.inverse);
    } else if (row == BAND_CURVE) {
        ui.log_curve = !ui.log_curve;
        c.setBandLogCurve(ui.log_curve);
    } else {
        ui.by_rom = row == BAND_ROM;
        ui.len_dirty = false;
        c.setBandByRom(ui.by_rom);
    }
    ui.editing_until = millis() + BAND_HOLD_MS;
    haptics_click();
    refresh_band();
}

/** Turn the knob: the band length while it is in use, 5 cm a click or 10 cm when spun. */
void turn_band(int delta, bool coarse)
{
    if (ui.by_rom != 0 || ui.len_cm < 0 || ui.st.conn != ConnState::Ready) return;
    const int cm = workout_mode::step_length(ui.len_cm, delta, coarse);
    if (cm == ui.len_cm) return;
    ui.len_cm = cm;
    ui.len_dirty = true;
    ui.len_changed = millis();
    ui.editing_until = ui.len_changed + BAND_HOLD_MS;
    haptics_tick();
    refresh_band();
}

void make_band_button(lv_obj_t *scr, lv_event_cb_t cb, Ui::BandButton &b, const char *icon, const char *title,
                      intptr_t row, int x, int y)
{
    const bool two = strchr(title, '\n') != nullptr;
    b.btn = make_pill_button(scr, 104, 104, C_TRACK, "", nullptr);
    lv_obj_align(b.btn, LV_ALIGN_CENTER, x, y);
    lv_obj_set_user_data(b.btn, (void *)row);
    lv_obj_add_event_cb(b.btn, cb, LV_EVENT_CLICKED, nullptr);
    b.icon = make_label(b.btn, &font_icons_26, C_TEXT, icon);
    lv_obj_align(b.icon, LV_ALIGN_CENTER, 0, two ? -32 : -26);
    b.title = make_label(b.btn, &font_poppins_14, C_MUTED, title);
    lv_obj_set_style_text_align(b.title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(b.title, -4, 0);
    lv_obj_align(b.title, LV_ALIGN_CENTER, 0, two ? -2 : 0);
    b.value = make_label(b.btn, &font_poppins_18, C_TEXT, "--");
    lv_obj_align(b.value, LV_ALIGN_CENTER, 0, two ? 28 : 23);
}

/** The way out of a mode's settings: its icon, at the bottom. */
void make_mode_close(lv_obj_t *scr, int mode)
{
    lv_obj_t *close = make_pill_button(scr, 104, 104, C_TRACK, "", nullptr);
    lv_obj_align(close, LV_ALIGN_CENTER, 0, 118);
    lv_obj_set_user_data(close, (void *)(intptr_t)BAND_CLOSE);
    lv_obj_add_event_cb(close, on_band_row, LV_EVENT_CLICKED, nullptr);
    const workout_mode::Look look = workout_mode::look(mode);
    lv_obj_center(make_label(close, &font_icons_34, lv_color_hex(look.colour), look.icon));
}

void build_band()
{
    ui.scr_band = make_screen();
    // As the mode settings: buttons on a 118 px circle, the way out at the bottom.
    make_unload_buttons(ui.scr_band, ui.unload_btn[1]);
    make_band_button(ui.scr_band, on_band_row, ui.band_len, "\xEE\x80\x8B", "Length", BAND_LENGTH, -102, -59);      // U+E00B
    make_band_button(ui.scr_band, on_band_row, ui.band_inv, "\xEE\x80\x8D", "Inverse", BAND_INVERSE, 102, 59);    // U+E00D
    make_band_button(ui.scr_band, on_band_row, ui.band_rom, "\xEE\x80\x8C", "Range of\nMotion", BAND_ROM, 102, -59);  // U+E00C
    make_band_button(ui.scr_band, on_band_row, ui.band_curve, ICON_LOGARITHM, "Curve", BAND_CURVE, -102, 59);
    // Long names: smaller and a little higher, where the circle is wider.
    lv_obj_set_style_text_font(ui.band_curve.value, &font_poppins_14, 0);
    lv_obj_align(ui.band_curve.value, LV_ALIGN_CENTER, 0, 19);
    make_mode_close(ui.scr_band, workout_mode::BAND);
}

// ---------------------------------------------------------------------------
// Isokinetic settings: the return phase, at a set speed or a constant resistance
// ---------------------------------------------------------------------------
void refresh_iso()
{
    const int mode = ui.iso[voltra::ISO_MODE];
    const int hold = ui.iso[voltra::ISO_HOLD], metric = ui.iso[voltra::ISO_METRIC];
    set_band_button(ui.iso_btn[voltra::ISO_HOLD], hold == 1, hold < 0 ? "--" : hold ? "ON" : "OFF");
    set_band_button(ui.iso_btn[voltra::ISO_METRIC], false, metric < 0 ? "--" : metric ? "Weight" : "Force");
    for (int i = voltra::ISO_SPEED; i <= voltra::ISO_MAX; i++) {
        char v[20] = "--";
        const int x = ui.iso[i];
        if (x >= 0 && i != voltra::ISO_SPEED) format_weight(v, sizeof(v), x);
        else if (x == 0) snprintf(v, sizeof(v), "Auto");
        else if (x > 0) snprintf(v, sizeof(v), "%d.%02d m/s", x / 1000, x % 1000 / 10);
        Ui::BandButton &b = ui.iso_btn[i];
        set_band_button(b, mode == (i == voltra::ISO_CONST ? 1 : 0), v);
        // A white ring on the one the knob sets, as when setting a percentage.
        const bool sel = i == ui.iso_sel;
        lv_obj_set_style_border_width(b.btn, sel ? 4 : 2, 0);
        if (sel) lv_obj_set_style_border_color(b.btn, C_TEXT, 0);
    }
}

/** A tap switches the hold or the metric, or picks what the knob sets and the return it belongs to. */
void on_iso_row(lv_event_t *e)
{
    const int i = (int)(intptr_t)lv_obj_get_user_data(lv_event_get_target(e));
    const bool toggle = i == voltra::ISO_HOLD || i == voltra::ISO_METRIC;
    if (ui.st.conn != ConnState::Ready || ui.iso[toggle ? i : voltra::ISO_MODE] < 0) {
        haptics_buzz();
        return;
    }
    flush_pending(millis() + SEND_DEBOUNCE_MS);   // the last one's value, before moving on
    if (toggle) {
        ui.iso[i] = !ui.iso[i];
        VClient::instance().setIsokinetic((voltra::IsoSetting)i, ui.iso[i]);
        ui.editing_until = millis() + BAND_HOLD_MS;
        haptics_click();
        refresh_iso();
        return;
    }
    ui.iso_sel = i;
    const int mode = i == voltra::ISO_CONST ? 1 : 0;
    if (ui.iso[voltra::ISO_MODE] != mode) {
        ui.iso[voltra::ISO_MODE] = mode;
        VClient::instance().setIsokinetic(voltra::ISO_MODE, mode);
        ui.editing_until = millis() + BAND_HOLD_MS;
    }
    haptics_click();
    refresh_iso();
}

void turn_iso(int delta, bool coarse)
{
    int &v = ui.iso[ui.iso_sel];
    if (v < 0 || ui.st.conn != ConnState::Ready) return;
    const int next =
        ui.iso_sel == voltra::ISO_SPEED
            ? workout_mode::step_return_speed(v, delta, coarse)
            : workout_mode::step_load(v, delta, coarse,
                                      ui.iso_sel == voltra::ISO_CONST ? workout_mode::ISO_CONST_MAX
                                                                      : workout_mode::ISO_ECC_MAX, kg());
    if (next == v) return;
    v = next;
    ui.iso_dirty = true;
    ui.iso_changed = millis();
    ui.editing_until = ui.iso_changed + BAND_HOLD_MS;
    haptics_tick();
    refresh_iso();
}

void build_iso()
{
    ui.scr_iso = make_screen();
    make_band_button(ui.scr_iso, on_iso_row, ui.iso_btn[voltra::ISO_SPEED], ICON_ISO_RETURN, "Return\nSpeed",
                     voltra::ISO_SPEED, -102, -59);
    make_band_button(ui.scr_iso, on_iso_row, ui.iso_btn[voltra::ISO_MAX], ICON_MAX_LOAD, "Max\nReturn",
                     voltra::ISO_MAX, 0, -118);
    make_band_button(ui.scr_iso, on_iso_row, ui.iso_btn[voltra::ISO_CONST], ICON_CONSTANT, "Constant\nReturn",
                     voltra::ISO_CONST, 102, -59);
    make_band_button(ui.scr_iso, on_iso_row, ui.iso_btn[voltra::ISO_HOLD], ICON_HOLD, "Eccentric\nHold",
                     voltra::ISO_HOLD, -102, 59);
    make_band_button(ui.scr_iso, on_iso_row, ui.iso_btn[voltra::ISO_METRIC], ICON_METRICS, "Metrics",
                     voltra::ISO_METRIC, 102, 59);
    for (int i = voltra::ISO_SPEED; i <= voltra::ISO_MAX; i++)
        lv_obj_set_style_text_font(ui.iso_btn[i].value, i == voltra::ISO_SPEED ? &font_poppins_14 : &font_poppins_16, 0);
    make_mode_close(ui.scr_iso, workout_mode::ISOKINETIC);
}

// ---------------------------------------------------------------------------
// Damper settings: the Voltra's Resistance Experience
// ---------------------------------------------------------------------------
void refresh_damper()
{
    const bool intense = ui.experience == 0;
    set_band_button(ui.damper_exp, intense, ui.experience < 0 ? "--" : intense ? "Intense" : "Standard");
    lv_label_set_text(ui.damper_exp.icon, intense ? ICON_INTENSE : ICON_STANDARD);
}

void on_experience(lv_event_t *)
{
    if (ui.st.conn != ConnState::Ready || ui.experience < 0) {
        haptics_buzz();
        return;
    }
    ui.experience = !ui.experience;
    VClient::instance().setIntense(ui.experience == 0);
    ui.editing_until = millis() + BAND_HOLD_MS;
    haptics_click();
    refresh_damper();
}

void build_damper()
{
    ui.scr_damper = make_screen();
    make_band_button(ui.scr_damper, on_experience, ui.damper_exp, ICON_STANDARD, "Experience", 0, 0, -30);
    lv_obj_set_style_text_font(ui.damper_exp.value, &font_poppins_16, 0);
    lv_obj_align(ui.damper_exp.value, LV_ALIGN_CENTER, 0, 20);
    make_mode_close(ui.scr_damper, workout_mode::DAMPER);
}

// ---------------------------------------------------------------------------
// Isometric test settings: body weight and what the numbers are in
// ---------------------------------------------------------------------------
void refresh_isometric()
{
    char v[20] = "--";
    if (ui.body > 0 && kg()) snprintf(v, sizeof(v), "%d.%d kg", ui.body / 10, ui.body % 10);
    else if (ui.body > 0) snprintf(v, sizeof(v), "%d lb", workout_mode::body_lb(ui.body));
    set_band_button(ui.isom_body, true, v);
    // The white ring of what the knob sets, as in Isokinetic; here it is always the body weight.
    lv_obj_set_style_border_width(ui.isom_body.btn, 4, 0);
    lv_obj_set_style_border_color(ui.isom_body.btn, C_TEXT, 0);
    set_band_button(ui.isom_metric_btn, false, ui.isom_metric < 0 ? "--" : ui.isom_metric ? "Weight" : "Force");
}

void on_isometric_metric(lv_event_t *)
{
    if (ui.st.conn != ConnState::Ready || ui.isom_metric < 0) {
        haptics_buzz();
        return;
    }
    flush_pending(millis() + SEND_DEBOUNCE_MS);
    ui.isom_metric = !ui.isom_metric;
    VClient::instance().setIsometricMetric(ui.isom_metric);
    ui.editing_until = millis() + BAND_HOLD_MS;
    haptics_click();
    refresh_isometric();
}

void turn_body(int delta, bool coarse)
{
    if (ui.body < 0 || ui.st.conn != ConnState::Ready) return;
    const int v = workout_mode::step_body(ui.body, delta, coarse, kg());
    if (v == ui.body) return;
    ui.body = v;
    ui.body_dirty = true;
    ui.body_changed = millis();
    ui.editing_until = ui.body_changed + BAND_HOLD_MS;
    haptics_tick();
    refresh_isometric();
}

void build_isometric()
{
    ui.scr_isom = make_screen();
    // Nothing to tap on the body weight: the knob sets it.
    make_band_button(ui.scr_isom, [](lv_event_t *) { haptics_click(); }, ui.isom_body, ICON_BODY_WEIGHT,
                     "Body\nWeight", 0, -69, -30);
    make_band_button(ui.scr_isom, on_isometric_metric, ui.isom_metric_btn, ICON_METRICS, "Metrics", 0, 69, -30);
    lv_obj_set_style_text_font(ui.isom_body.value, &font_poppins_16, 0);
    make_mode_close(ui.scr_isom, workout_mode::ISOMETRIC);
}

// ---------------------------------------------------------------------------
// Rowing settings: the Voltra's Simulated Wear Level
// ---------------------------------------------------------------------------
void refresh_row()
{
    char v[8] = "--";
    if (ui.wear >= 0) snprintf(v, sizeof(v), "%d", ui.wear + 1);
    set_band_button(ui.row_wear_btn, true, v);
    lv_obj_set_style_border_width(ui.row_wear_btn.btn, 4, 0);   // the knob sets it
    lv_obj_set_style_border_color(ui.row_wear_btn.btn, C_TEXT, 0);
}

void turn_wear(int delta)
{
    if (ui.wear < 0 || ui.st.conn != ConnState::Ready) return;
    const int v = workout_mode::clamp(workout_mode::ROWING, ui.wear + delta, 0, kg());
    if (v == ui.wear) return;
    ui.wear = v;
    ui.wear_dirty = true;
    ui.wear_changed = millis();
    ui.editing_until = ui.wear_changed + BAND_HOLD_MS;
    haptics_tick();
    refresh_row();
}

void build_row()
{
    ui.scr_row = make_screen();
    make_band_button(ui.scr_row, [](lv_event_t *) { haptics_click(); }, ui.row_wear_btn, ICON_CHAINS, "Wear\nLevel", 0, 0, -30);
    make_mode_close(ui.scr_row, workout_mode::ROWING);
}

// ---------------------------------------------------------------------------
// The distances of cardio and sled pull: the knob picks one, a tap starts it
// ---------------------------------------------------------------------------
void refresh_distance()
{
    const int count = workout_mode::distance_count(ui.mode, ui.st.sled_distance);
    if (!count) return;
    ui.dist = clampi(ui.dist, 0, count - 1);
    const lv_color_t c = mode_colour();
    const int tenths = workout_mode::distance(ui.mode, ui.dist, ui.st.sled_distance);
    set_big_value(ui.lbl_dist, ui.lbl_dist_frac, tenths, false, tenths % 10 != 0);
    lv_label_set_text(ui.lbl_dist_unit, "m");
    for (lv_obj_t *o : {ui.lbl_dist, ui.lbl_dist_frac, ui.lbl_dist_tap}) lv_obj_set_style_text_color(o, c, 0);
    const bool sled = ui.mode == workout_mode::SLED;
    // The Voltra's own words.
    lv_label_set_text(ui.lbl_dist_name, sled && ui.dist >= workout_mode::SLED_DISTANCE_COUNT ? "Custom" : "Target");
    set_choice_dots(ui.dist_dot, workout_mode::CARDIO_DISTANCE_COUNT, count, ui.dist);
    const workout_mode::Look look = workout_mode::look(ui.mode);
    lv_label_set_text(ui.lbl_dist_icon, look.icon);
    lv_obj_set_style_text_color(ui.lbl_dist_icon, lv_color_hex(look.colour), 0);
}

void turn_distance(int delta)
{
    const int count = workout_mode::distance_count(ui.mode, ui.st.sled_distance);
    const int next = clampi(ui.dist + delta, 0, count - 1);
    if (!count || next == ui.dist) {
        haptics_buzz();   // the first or the last
        return;
    }
    ui.dist = next;
    haptics_tick();
    refresh_distance();
}

void on_distance_start(lv_event_t *)
{
    if (!can_choose_run()) {
        haptics_buzz();
        return;
    }
    ui.toggle_target_loaded = true;
    ui.toggle_pending_until = millis() + TOGGLE_PENDING_MS;
    ui.cardio_result = false;
    VClient::instance().startDistance(ui.dist);
    haptics_double();
    show(Screen::Main);
    refresh_main();
}

void build_distance()
{
    ui.scr_dist = make_screen();
    lv_obj_align(make_label(ui.scr_dist, &font_poppins_bold_18, C_TEXT, "Distance"), LV_ALIGN_CENTER, 0, -140);
    // The number and the line above it are where the main screen has them.
    lv_obj_t *center = make_flat_button(ui.scr_dist, 236, 162);
    lv_obj_align(center, LV_ALIGN_CENTER, 0, -34);
    lv_obj_add_flag(center, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_add_event_cb(center, on_distance_start, LV_EVENT_SHORT_CLICKED, nullptr);
    ui.lbl_dist_tap = make_label(center, &font_poppins_bold_14, C_TEXT, "Tap to Start");
    lv_obj_align(ui.lbl_dist_tap, LV_ALIGN_TOP_MID, 0, 0);
    ui.row_dist = make_value_row(center, &font_poppins_bold_106, &ui.lbl_dist, &ui.lbl_dist_frac, &ui.lbl_dist_unit);
    lv_point_t unit;
    lv_txt_get_size(&unit, "m", &font_poppins_26, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_style_pad_left(ui.row_dist, unit.x + 6, 0);   // the number alone is centred
    lv_obj_align(ui.row_dist, LV_ALIGN_CENTER, 0, -10);
    ui.lbl_dist_name = make_label(ui.scr_dist, &font_poppins_18, C_TEXT, "");
    lv_obj_align(ui.lbl_dist_name, LV_ALIGN_CENTER, 0, 26);
    make_choice_dots(ui.scr_dist, ui.dist_dot, workout_mode::CARDIO_DISTANCE_COUNT);
    // Where the main screen has its - and + buttons.
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = make_pill_button(ui.scr_dist, 78, 78, C_TRACK, "", nullptr);
        lv_obj_align(b, LV_ALIGN_CENTER, i ? 113 : -113, 65);
        lv_obj_set_style_bg_color(b, C_MUTED, LV_STATE_PRESSED);
        lv_obj_set_ext_click_area(b, 6);
        lv_obj_add_event_cb(b, [](lv_event_t *e) { turn_distance(lv_event_get_user_data(e) ? 1 : -1); },
                            LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_center(make_label(b, &font_poppins_30, C_TEXT, i ? "+" : "\xE2\x88\x92"));
    }
    lv_obj_t *close = make_pill_button(ui.scr_dist, 104, 104, C_TRACK, "", nullptr);
    lv_obj_align(close, LV_ALIGN_CENTER, 0, 118);
    lv_obj_add_event_cb(close, [](lv_event_t *) {
        haptics_click();
        show(Screen::Main);
        refresh_main();
    }, LV_EVENT_CLICKED, nullptr);
    ui.lbl_dist_icon = make_label(close, &font_icons_34, C_TEXT, "");
    lv_obj_center(ui.lbl_dist_icon);
}

// ---------------------------------------------------------------------------
// Start screen
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// The knob's own settings: clicks a step and brightness
// ---------------------------------------------------------------------------
uint8_t full_brightness() { return power_save::level_of(power_save::BRIGHTNESS_PCT[ui.brightness]); }

void load_knob_settings()
{
    Preferences p;
    if (p.begin("knob", true)) {   // else nothing stored yet
        const int c = p.getUChar("clicks", ui.clicks), b = p.getUChar("bright", ui.brightness);
        if (c < knobstep::CLICKS_COUNT) ui.clicks = c;
        if (b < power_save::BRIGHTNESS_COUNT) ui.brightness = b;
        p.end();
    }
    ui.knob_gate.set((knobstep::Clicks)ui.clicks);
}

void store_knob_setting(const char *key, int v)
{
    Preferences p;
    if (!p.begin("knob", false)) return;
    p.putUChar(key, (uint8_t)v);
    p.end();
}

void refresh_knob()
{
    auto mark = [](lv_obj_t *b, bool on) {
        lv_obj_set_style_border_color(b, on ? C_TEXT : C_TRACK, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(b, 0), on ? C_TEXT : C_MUTED, 0);
    };
    for (int i = 0; i < knobstep::CLICKS_COUNT; i++) mark(ui.btn_clicks[i], i == ui.clicks);
    for (int i = 0; i < power_save::BRIGHTNESS_COUNT; i++) mark(ui.btn_bright[i], i == ui.brightness);
    static const char *const what[knobstep::CLICKS_COUNT] = {"Every click counts", "Every second click counts",
                                                             "Two clicks to start, then every one"};
    lv_label_set_text(ui.lbl_clicks, what[ui.clicks]);
}

void on_clicks(lv_event_t *e)
{
    const int v = (int)(intptr_t)lv_event_get_user_data(e);
    haptics_click();
    if (v == ui.clicks) return;
    ui.clicks = v;
    ui.knob_gate.set((knobstep::Clicks)v);
    store_knob_setting("clicks", v);
    refresh_knob();
}

void on_brightness(lv_event_t *e)
{
    const int v = (int)(intptr_t)lv_event_get_user_data(e);
    haptics_click();
    if (v == ui.brightness) return;
    ui.brightness = v;
    ui.backlight = full_brightness();   // at once, to judge it by
    display_set_backlight(ui.backlight);
    store_knob_setting("bright", v);
    refresh_knob();
}

void refresh_start();

/** Back to the exercise, or to the start screen if none is open. */
void on_knob_close(lv_event_t *)
{
    haptics_click();
    ui.start_pinned = false;
    if (start_screen::exercise_open(ui.st.conn == ConnState::Ready, ui.st.workout_state, ui.st.loaded())) {
        show(Screen::Main);
        refresh_main();
    } else {
        show(Screen::Start);
        refresh_start();
    }
}

void build_knob()
{
    ui.scr_knob = make_screen();
    auto caption = [](const char *text, int y) {
        lv_obj_align(make_label(ui.scr_knob, &font_poppins_bold_18, C_TEXT, text), LV_ALIGN_CENTER, 0, y);
    };
    auto option = [](const char *text, int i, int y, lv_event_cb_t cb) {
        lv_obj_t *label = nullptr;
        lv_obj_t *b = make_pill_button(ui.scr_knob, 84, 48, C_TRACK, text, &label);
        lv_obj_set_style_text_font(label, &font_poppins_18, 0);
        lv_obj_align(b, LV_ALIGN_CENTER, (i - 1) * 92, y);
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        return b;
    };
    caption("Clicks per step", -118);
    static const char *const clicks[knobstep::CLICKS_COUNT] = {"1", "2", "2 > 1"};
    for (int i = 0; i < knobstep::CLICKS_COUNT; i++) ui.btn_clicks[i] = option(clicks[i], i, -78, on_clicks);
    ui.lbl_clicks = make_label(ui.scr_knob, &font_poppins_14, C_MUTED, "");
    lv_obj_align(ui.lbl_clicks, LV_ALIGN_CENTER, 0, -40);
    caption("Brightness", 2);
    for (int i = 0; i < power_save::BRIGHTNESS_COUNT; i++) {
        char t[8];
        snprintf(t, sizeof(t), "%d%%", power_save::BRIGHTNESS_PCT[i]);
        ui.btn_bright[i] = option(t, i, 42, on_brightness);
    }
    lv_obj_t *none = nullptr;
    lv_obj_t *close = make_pill_button(ui.scr_knob, 84, 84, C_TRACK, "", &none);
    lv_obj_align(close, LV_ALIGN_CENTER, 0, 128);
    lv_obj_add_event_cb(close, on_knob_close, LV_EVENT_CLICKED, nullptr);
    lv_obj_center(make_label(close, &font_icons_34, C_TEXT, ICON_COG));
    refresh_knob();
}

/** Never under load, nor without a link. */
bool pick_blocked()
{
    return ui.st.conn != ConnState::Ready || ui.st.loaded() || ui.st.auto_loading();
}

PickLook pick_look(int state)
{
    if (state == start_screen::MENU) return {ICON_MENU, C_TEXT};
    if (state == start_screen::KNOB_SETTINGS) return {ICON_COG, C_TEXT};
    if (state == workout_mode::WEIGHT) return {ICON_WEIGHT, C_LOADED};
    return mode_look(state);
}

/** The ring of modes, the chosen one lit and named in the middle. */
void refresh_pick()
{
    constexpr int R = 137;
    const int n = start_screen::pick_count(ui.st.workout_state);
    if (ui.pick >= n && ui.opening < 0) ui.pick = 0;   // the mode was closed on the Voltra meanwhile
    for (int i = 0; i < start_screen::PICK_MAX; i++) {
        // The Voltra passes through its menu on the way to a mode: nothing moves meanwhile.
        if (ui.opening >= 0) break;
        lv_obj_t *b = ui.btn_pick[i];
        set_obj_hidden(b, i >= n);
        const float a = 2.0f * (float)M_PI * i / n;
        lv_obj_align(b, LV_ALIGN_CENTER, (int)lroundf(R * sinf(a)), -(int)lroundf(R * cosf(a)));
        const bool on = i == ui.pick;
        const lv_color_t c = pick_look(start_screen::PICKS[i]).colour;
        lv_obj_set_style_border_color(b, on ? c : C_TRACK, 0);
        lv_obj_set_style_opa(b, on ? LV_OPA_COVER : LV_OPA_50, 0);
    }
    const int state = start_screen::PICKS[ui.pick];
    const PickLook l = pick_look(state);
    lv_label_set_text(ui.lbl_pick_icon, l.icon);
    lv_obj_set_style_text_color(ui.lbl_pick_icon, l.colour, 0);
    lv_label_set_text(ui.lbl_pick_name, state == start_screen::MENU            ? "Main\nMenu"
                                        : state == start_screen::KNOB_SETTINGS ? "Knob\nSettings"
                                                                               : workout_mode::name(state));
    lv_label_set_text(ui.lbl_pick_hint, ui.opening >= 0                  ? "Opening..."
                                        : state == ui.st.workout_state   ? "Tap to go back"
                                                                         : "Tap to open");
}

void refresh_start()
{
    const DeviceState &st = ui.st;
    set_obj_hidden(ui.grp_list, !ui.choosing);
    set_obj_hidden(ui.grp_link, ui.choosing || ui.pick >= 0);
    set_obj_hidden(ui.grp_pick, ui.choosing || ui.pick < 0);
    set_obj_hidden(ui.btn_top, ui.pick >= 0);
    refresh_top();
    if (ui.choosing) return;
    if (ui.pick >= 0) {
        refresh_pick();
        return;
    }

    const bool ready = st.conn == ConnState::Ready;
    const bool battery = ready && st.battery >= 0;
    set_obj_hidden(ui.spinner, battery);
    set_obj_hidden(ui.lbl_link_bt, battery);
    set_obj_hidden(ui.arc_vbat, !battery);
    set_obj_hidden(ui.lbl_vbat, !battery);
    if (battery) {
        const start_screen::Level l = start_screen::battery_level(st.battery);
        lv_arc_set_value(ui.arc_vbat, st.battery);
        lv_obj_set_style_arc_color(ui.arc_vbat,
                                   l == start_screen::Level::Low   ? C_BAT_LOW
                                   : l == start_screen::Level::Mid ? C_BAT_MID
                                                                   : C_LINK,
                                   LV_PART_INDICATOR);
        lv_label_set_text_fmt(ui.lbl_vbat, "%d%%", st.battery);
    }
    lv_label_set_text(ui.lbl_name, st.device_name[0] ? st.device_name : "Voltra");
    lv_label_set_text(ui.lbl_link_state, ready ? "Connected" : "Connecting...");
    lv_obj_set_style_text_color(ui.lbl_link_state, ready ? C_LINK : C_MUTED, 0);
    // Opened from an exercise there is one to go back to; otherwise it is chosen on the Voltra.
    set_obj_hidden(ui.lbl_hint, !ready);
    set_obj_hidden(ui.btn_modes, !ready);
    lv_label_set_text(ui.lbl_hint, !ui.start_pinned ? "Turn to choose a mode"
                                    : pick_blocked()   ? "Unload to change mode"
                                                       : "Turn for modes, tap to go back");
}

/** Put the ring of modes away. */
void end_pick()
{
    if (ui.pick < 0) return;
    ui.pick = ui.opening = -1;
    ui.pick_pressed = false;
    // On the way to the exercise the ring stays up, or the link would flash between the two.
    const bool leaving = !ui.start_pinned && !ui.choosing &&
                         start_screen::exercise_open(ui.st.conn == ConnState::Ready, ui.st.workout_state, ui.st.loaded());
    if (leaving) set_obj_hidden(ui.btn_top, false);
    else refresh_start();
}

/** Turning shows the ring first, at the open mode, and only then moves along it. */
void turn_pick(int delta)
{
    if (ui.opening >= 0) return;
    if (pick_blocked()) {
        haptics_buzz();
        return;
    }
    ui.pick = ui.pick < 0 ? start_screen::pick_start(ui.st.workout_state)
                          : start_screen::pick_turn(ui.pick, delta, start_screen::pick_count(ui.st.workout_state));
    ui.pick_since = millis();
    ui.pick_pressed = false;
    haptics_tick();
    refresh_start();
}

/** Open the chosen mode on the Voltra; the screen follows once the Voltra reports it. */
void open_pick()
{
    if (ui.pick < 0 || ui.opening >= 0) return;
    if (pick_blocked()) {
        haptics_buzz();
        end_pick();
        return;
    }
    const int state = start_screen::PICKS[ui.pick];
    if (state == start_screen::KNOB_SETTINGS) {
        haptics_click();
        ui.pick = -1;
        set_obj_hidden(ui.btn_top, false);
        show(Screen::Knob);
        return;
    }
    haptics_double();
    if (state == ui.st.workout_state) {   // already open: back to it
        ui.start_pinned = false;
        end_pick();
        return;
    }
    ui.opening = state;
    ui.pick_since = millis();
    VClient::instance().openMode(state);
    refresh_start();
}

/** An icon of the ring: chosen as if turned to, not opened. */
void on_pick_clicked(lv_event_t *e)
{
    if (ui.opening >= 0) return;
    haptics_click();
    ui.pick = (int)(intptr_t)lv_event_get_user_data(e);
    ui.pick_since = millis();
    refresh_start();
}

void on_pick_middle(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    // A tap opens the mode it began on: not one the knob was turned to meanwhile.
    const bool tapped = code == LV_EVENT_CLICKED && ui.pick_pressed;
    ui.pick_pressed = code == LV_EVENT_PRESSED;
    if (ui.pick_pressed) ui.pick_since = millis();
    if (tapped) open_pick();
}

/** Every poll: put the ring away once the Voltra has followed, or when it cannot be used. */
/** The holding time sinks smoothly between the Voltra's reports, which come a few times a second. */
void poll_hold_bar(uint32_t now)
{
    const DeviceState &st = ui.st;
    const int total = ui.unload[voltra::UNLOAD_HOLD] * 1000;
    const bool on = ui.screen == Screen::Main && st.loaded() && total > 0 && st.holding == voltra::HOLDING_COUNTS &&
                    now - st.holding_at < 1000;
    set_obj_hidden(ui.arc_hold, !on);
    if (!on) {
        ui.hold_started = 0;
        return;
    }
    if (!ui.hold_started || st.holding_ms < total) ui.hold_started = st.holding_at - std::min(st.holding_ms, total) % total;
    const int left = clampi(total - (int)(now - ui.hold_started), 0, total);
    const int from = (HOLD_BAR_DEG - 2 * HOLD_BAR_DEG * left / total + 360) % 360;   // empties from the top
    if (lv_arc_get_angle_start(ui.arc_hold) != from) lv_arc_set_angles(ui.arc_hold, from, HOLD_BAR_DEG);
}

/** A bent arrow along the edge of the screen with a head at both ends, turned about its centre. */
void draw_turn_arrow(lv_event_t *e)
{
    constexpr float R = 162, HALF = 15, HEAD = 6, HEAD_W = 8;   // px and degrees
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    const float mid = (lv_event_get_target(e) == ui.turn_arrow[0] ? 180 : 360) + ui.turn_arrow_deg;
    const lv_point_t c = {180, 180};
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = C_MUTED;
    arc.width = 5;
    lv_draw_arc(ctx, &arc, &c, (uint16_t)(R + 2.5f), (uint16_t)lroundf(mid - HALF) % 360, (uint16_t)lroundf(mid + HALF) % 360);
    lv_draw_rect_dsc_t fill;
    lv_draw_rect_dsc_init(&fill);
    fill.bg_color = C_MUTED;
    const auto at = [&](float r, float deg) {
        const float a = deg * (float)M_PI / 180;
        return lv_point_t{(lv_coord_t)lroundf(c.x + r * cosf(a)), (lv_coord_t)lroundf(c.y + r * sinf(a))};
    };
    for (int s : {-1, 1}) {
        const float base = mid + s * (HALF - 1);
        const lv_point_t head[3] = {at(R - HEAD_W, base), at(R + HEAD_W, base), at(R, base + s * HEAD)};
        lv_draw_triangle(ctx, &fill, head);
    }
}

/** Shown while turning opens the ring of modes; they swing until the screen dims. */
void poll_turn_arrows(uint32_t now)
{
    const bool show = ui.screen == Screen::Start && !ui.choosing && ui.pick < 0 && !pick_blocked();
    for (lv_obj_t *a : ui.turn_arrow) set_obj_hidden(a, !show);
    if (!show) {
        ui.turn_arrow_since = 0;
        return;
    }
    const bool awake = lv_disp_get_inactive_time(nullptr) < power_save::DIM_AFTER_MS;
    if (!ui.turn_arrow_since || (awake && now - ui.turn_arrow_since >= start_screen::SWING_CYCLE_MS)) ui.turn_arrow_since = now;
    const float deg = start_screen::swing(now - ui.turn_arrow_since);
    if (deg == ui.turn_arrow_deg) return;
    ui.turn_arrow_deg = deg;
    for (lv_obj_t *a : ui.turn_arrow) lv_obj_invalidate(a);
}

void poll_pick(uint32_t now)
{
    if (ui.pick < 0) return;
    if (ui.opening >= 0 && start_screen::pick_open(ui.opening, ui.st.workout_state)) {
        ui.start_pinned = false;
        end_pick();
    } else if (ui.choosing || (ui.opening < 0 && pick_blocked()) || ui.st.conn != ConnState::Ready) {
        end_pick();
    } else if (now - ui.pick_since >= (ui.opening >= 0 ? OPENING_MS : PICK_MS)) {
        if (ui.opening >= 0) haptics_buzz();
        end_pick();
    }
}

/** Switch between the list of Voltras, scanning meanwhile, and the link to one. */
void set_choosing(bool on)
{
    ui.choosing = on;
    if (on) VClient::instance().scanStart();
    else VClient::instance().scanStop();
    refresh_start();
}

void on_device_clicked(lv_event_t *e)
{
    const size_t idx = (size_t)(intptr_t)lv_obj_get_user_data(lv_event_get_target(e));
    haptics_click();
    if (idx >= ui.devs.size()) return;
    VClient::instance().connectTo(ui.devs[idx]);
    strncpy(ui.st.device_name, ui.devs[idx].name.c_str(), sizeof(ui.st.device_name) - 1);
    set_choosing(false);
}

void on_disconnect_clicked(lv_event_t *)
{
    haptics_click();
    ui.start_pinned = false;
    VClient::instance().disconnect();
    set_choosing(true);
}

/** A tap anywhere on the start screen but Disconnect: back to the exercise it was opened from. */
void on_start_clicked(lv_event_t *)
{
    if (!ui.start_pinned) return;
    haptics_click();
    ui.start_pinned = false;   // route() goes back to the exercise
}

void rebuild_device_list()
{
    lv_obj_clean(ui.list);
    for (size_t i = 0; i < ui.devs.size(); i++) {
        lv_obj_t *label = nullptr;
        lv_obj_t *b = make_pill_button(ui.list, 236, 50, C_TRACK, ui.devs[i].name.c_str(), &label);
        lv_obj_set_style_text_font(label, &font_poppins_18, 0);
        lv_obj_set_user_data(b, (void *)(intptr_t)i);
        lv_obj_add_event_cb(b, on_device_clicked, LV_EVENT_CLICKED, nullptr);
    }
    if (ui.devs.empty()) {
        lv_obj_t *t = make_label(ui.list, &font_poppins_16, C_MUTED, "Switch the Voltra on");
        lv_obj_set_style_pad_top(t, 40, 0);
    }
}

/**
 * The exercise while a mode is open on the Voltra, the start screen otherwise: before one is
 * chosen, back in the Voltra's menu, and without a connection.
 */
void route()
{
    if (ui.screen == Screen::Knob) {   // stays up until closed, or weight goes on
        if (!ui.st.loaded()) return;
        ui.start_pinned = false;
    }
    const bool open = start_screen::exercise_open(ui.st.conn == ConnState::Ready, ui.st.workout_state,
                                                  ui.st.loaded());
    if (!open) ui.start_pinned = false;
    const bool start = ui.choosing || ui.start_pinned || !open;
    if (start == (ui.screen == Screen::Start)) return;
    if (start) {
        if (ui.adjust_row) end_adjust();
        set_holding(false);
        show(Screen::Start);
        refresh_start();
    } else {
        show(Screen::Main);
        refresh_main();
    }
}

lv_obj_t *make_group(lv_obj_t *parent)
{
    lv_obj_t *g = lv_obj_create(parent);
    lv_obj_remove_style_all(g);
    lv_obj_set_size(g, LV_PCT(100), LV_PCT(100));
    lv_obj_clear_flag(g, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return g;
}

void style_ring(lv_obj_t *arc, lv_color_t colour)
{
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(arc, 114, 114);
    lv_obj_align(arc, LV_ALIGN_CENTER, 0, -52);
    for (lv_part_t part : {LV_PART_MAIN, LV_PART_INDICATOR}) lv_obj_set_style_arc_width(arc, 11, part);
    lv_obj_set_style_arc_color(arc, C_TRACK, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, colour, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
}

void build_start()
{
    ui.scr_start = make_screen();
    lv_obj_add_flag(ui.scr_start, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui.scr_start, on_start_clicked, LV_EVENT_CLICKED, nullptr);

    ui.grp_link = make_group(ui.scr_start);
    ui.spinner = lv_spinner_create(ui.grp_link, 1200, 60);
    style_ring(ui.spinner, C_BT);
    ui.lbl_link_bt = make_label(ui.grp_link, &lv_font_montserrat_40, C_TEXT, LV_SYMBOL_BLUETOOTH);
    lv_obj_align(ui.lbl_link_bt, LV_ALIGN_CENTER, 0, -52);
    ui.arc_vbat = lv_arc_create(ui.grp_link);
    lv_arc_set_rotation(ui.arc_vbat, 270);
    lv_arc_set_bg_angles(ui.arc_vbat, 0, 360);
    lv_arc_set_range(ui.arc_vbat, 0, 100);
    style_ring(ui.arc_vbat, C_LINK);
    ui.lbl_vbat = make_label(ui.grp_link, &font_poppins_bold_28, C_TEXT, "");
    lv_obj_align(ui.lbl_vbat, LV_ALIGN_CENTER, 0, -52);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *a = ui.turn_arrow[i] = lv_obj_create(ui.grp_link);
        lv_obj_remove_style_all(a);
        lv_obj_set_size(a, 56, 200);
        lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(a, LV_ALIGN_CENTER, i ? 146 : -146, 0);
        lv_obj_add_event_cb(a, draw_turn_arrow, LV_EVENT_DRAW_MAIN, nullptr);
        lv_obj_add_flag(a, LV_OBJ_FLAG_HIDDEN);
    }
    ui.btn_modes = make_flat_button(ui.grp_link, 130, 130);
    lv_obj_align(ui.btn_modes, LV_ALIGN_CENTER, 0, -52);
    lv_obj_add_event_cb(ui.btn_modes, [](lv_event_t *) { turn_pick(0); }, LV_EVENT_CLICKED, nullptr);
    ui.lbl_name = make_label(ui.grp_link, &font_poppins_22, C_TEXT, "");
    lv_obj_align(ui.lbl_name, LV_ALIGN_CENTER, 0, 26);
    ui.lbl_link_state = make_label(ui.grp_link, &font_poppins_16, C_MUTED, "");
    lv_obj_align(ui.lbl_link_state, LV_ALIGN_CENTER, 0, 51);
    ui.lbl_hint = make_label(ui.grp_link, &font_poppins_14, C_MUTED, "Choose a mode on the Voltra");
    lv_obj_align(ui.lbl_hint, LV_ALIGN_CENTER, 0, 74);
    lv_obj_t *label = nullptr;
    ui.btn_disconnect = make_pill_button(ui.grp_link, 150, 44, C_TRACK, "Disconnect", &label);
    lv_obj_set_style_text_font(label, &font_poppins_16, 0);
    lv_obj_set_style_text_color(label, C_DANGER, 0);
    lv_obj_align(ui.btn_disconnect, LV_ALIGN_CENTER, 0, 116);
    lv_obj_add_event_cb(ui.btn_disconnect, on_disconnect_clicked, LV_EVENT_CLICKED, nullptr);

    ui.grp_pick = make_group(ui.scr_start);
    lv_obj_t *middle = make_flat_button(ui.grp_pick, 190, 190);
    lv_obj_center(middle);
    for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_CLICKED, LV_EVENT_PRESS_LOST})
        lv_obj_add_event_cb(middle, on_pick_middle, code, nullptr);
    ui.lbl_pick_icon = make_label(ui.grp_pick, &font_icons_44, C_TEXT, "");
    lv_obj_align(ui.lbl_pick_icon, LV_ALIGN_CENTER, 0, -50);
    ui.lbl_pick_name = make_label(ui.grp_pick, &font_poppins_bold_18, C_TEXT, "");
    lv_obj_set_style_text_align(ui.lbl_pick_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(ui.lbl_pick_name, -6, 0);
    lv_obj_align(ui.lbl_pick_name, LV_ALIGN_CENTER, 0, 6);
    ui.lbl_pick_hint = make_label(ui.grp_pick, &font_poppins_bold_14, C_TEXT, "");
    lv_obj_align(ui.lbl_pick_hint, LV_ALIGN_CENTER, 0, 60);
    for (int i = 0; i < start_screen::PICK_MAX; i++) {
        const PickLook l = pick_look(start_screen::PICKS[i]);
        lv_obj_t *none = nullptr;
        lv_obj_t *b = ui.btn_pick[i] = make_pill_button(ui.grp_pick, 76, 76, C_TRACK, "", &none);
        lv_obj_add_event_cb(b, on_pick_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_center(make_label(b, &font_icons_34, l.colour, l.icon));
    }
    lv_obj_add_flag(ui.grp_pick, LV_OBJ_FLAG_HIDDEN);

    ui.grp_list = make_group(ui.scr_start);
    lv_obj_t *title = make_label(ui.grp_list, &font_poppins_bold_18, C_TEXT, "Choose your Voltra");
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -100);
    lv_obj_t *searching = make_label(ui.grp_list, &font_poppins_14, C_MUTED, "Searching...");
    lv_obj_align(searching, LV_ALIGN_CENTER, 0, -76);
    ui.list = lv_obj_create(ui.grp_list);
    lv_obj_remove_style_all(ui.list);
    lv_obj_set_size(ui.list, 240, 166);   // three rows
    lv_obj_align(ui.list, LV_ALIGN_CENTER, 0, 24);
    lv_obj_set_flex_flow(ui.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ui.list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(ui.list, 8, 0);
    lv_obj_set_scroll_dir(ui.list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(ui.list, LV_SCROLLBAR_MODE_OFF);
    rebuild_device_list();
}

// ---------------------------------------------------------------------------
// Periodic poll: knob, device state, debounced sends
// ---------------------------------------------------------------------------
void handle_knob(int delta)
{
    const int step = ui.knob_rate.step(delta, millis());

    switch (ui.screen) {
        case Screen::Main: {
            if (!can_adjust()) break;
            if (ui.set_active) break;   // as on the Voltra: nothing can be changed during a set
            const int steps = ui.knob_gate.feed(delta, millis());
            if (!steps) break;
            const bool coarse = step == knobstep::STEP_COARSE_LB;
            if (weight_mode() ? set_weight(step_weight(ui.weight, steps, step))
                              : set_mode_value(workout_mode::step(ui.mode, ui.mode_val, steps, coarse,
                                                                  weight_max(), kg()))) {
                haptics_tick();
                refresh_main();
            }
            break;
        }
        case Screen::Settings:
            if (ui.adjust_row) adjust_by(delta, step);
            break;   // otherwise nothing to turn: the modes are switched by touch
        case Screen::Iso:
            turn_iso(delta, step == knobstep::STEP_COARSE_LB);
            break;
        case Screen::Band:
            if (ui.adjust_row) adjust_by(delta, step);
            else turn_band(delta, step == knobstep::STEP_COARSE_LB);
            break;
        case Screen::Isometric:
            turn_body(delta, step == knobstep::STEP_COARSE_LB);
            break;
        case Screen::Row:
            turn_wear(delta);
            break;
        case Screen::Distance:
            turn_distance(delta);
            break;
        case Screen::Damper:
        case Screen::Knob:
            break;   // nothing to turn
        case Screen::Start:
            if (ui.choosing) lv_obj_scroll_by(ui.list, 0, -delta * 58, LV_ANIM_ON);
            else turn_pick(delta);
            break;
    }
}

/**
 * Whether the Voltra did something worth keeping the screen lit for: the cable moved, a
 * rep, a load or unload, a new weight, or the link came up or went down. Reconnection
 * attempts do not count, or a switched-off Voltra would keep the screen on.
 */
bool voltra_activity(const DeviceState &was, const DeviceState &is)
{
    const bool cable = abs(is.position_cm - ui.awake_position_cm) >= 3;
    if (cable) ui.awake_position_cm = is.position_cm;
    // In the isometric test the cable stands still and there are no reps.
    return cable || is.isom_active || is.reps != was.reps || is.sets != was.sets || is.rep_phase != was.rep_phase ||
           is.loaded() != was.loaded() || is.auto_loading() != was.auto_loading() || is.weight != was.weight ||
           (is.conn == ConnState::Ready) != (was.conn == ConnState::Ready);
}

/** Dim the screen after a while without use, then turn it off (ui/power_save.h). */
void update_backlight()
{
    const uint8_t next = power_save::step(ui.backlight,
                                          power_save::target(lv_disp_get_inactive_time(nullptr), ui.st.loaded(),
                                                             full_brightness()),
                                          full_brightness());
    if (next == ui.backlight) return;
    ui.backlight = next;
    display_set_backlight(next);
}

void poll_cb(lv_timer_t *)
{
    VClient &c = VClient::instance();
    uint32_t now = millis();

    int delta = knob_take_delta();
    if (delta) {
        lv_disp_trig_activity(nullptr);
        // As with touch, turning the knob on a dark screen only wakes it.
        if (ui.backlight > 0) handle_knob(delta);
    }

    flush_pending(now);

    bool state_changed = c.version() != ui.last_state_version;
    bool devs_changed = c.devicesVersion() != ui.last_dev_version;

    if (state_changed) {
        ui.last_state_version = c.version();
        const DeviceState was = ui.st;
        ui.st = c.state();
        ui.last_set.update(ui.st.sets, ui.st.reps);
        if (voltra_activity(was, ui.st)) lv_disp_trig_activity(nullptr);
        if (ui.st.accessory_display != ui.last_display) {
            ui.last_display = ui.st.accessory_display;
            ui.c_dirty = ui.e_dirty = ui.style_dirty = false;
            ui.editing_until = 0;
        }
        if (ui.st.workout_state != ui.mode) {
            // Another mode was opened on the Voltra. An edit not sent yet was for the old one.
            const bool was_weight = weight_mode();
            ui.mode = ui.st.workout_state;
            ui.start_pinned = false;
            ui.len_dirty = ui.unload_dirty[0] = ui.unload_dirty[1] = false;
            if (ui.adjust_row) end_adjust();
            ui.len_cm = ui.by_rom = ui.inverse = ui.log_curve = -1;
            ui.iso_dirty = false;
            ui.experience = -1;
            ui.body = ui.isom_metric = -1;
            ui.body_dirty = ui.isom_result = false;
            ui.wear = -1;
            ui.wear_dirty = ui.cardio_result = false;
            ui.dist = 0;
            if (ui.screen == Screen::Band || ui.screen == Screen::Iso || ui.screen == Screen::Damper ||
                ui.screen == Screen::Isometric || ui.screen == Screen::Row || ui.screen == Screen::Distance ||
                (ui.screen == Screen::Knob && ui.mode > 0)) show(Screen::Main);
            ui.mode_val = -1;
            ui.mv_dirty = false;
            colour_dots();
            if (was_weight != weight_mode()) {
                ui.w_dirty = ui.c_dirty = ui.e_dirty = ui.style_dirty = false;
                if (ui.adjust_row) end_adjust();
                if (ui.screen == Screen::Settings) show(Screen::Main);
            }
            ui.editing_until = 0;
            lv_disp_trig_activity(nullptr);
        }
        if (ui.st.cardio_ski != ui.ski) {
            // Row and ski each have their own level: an edit not sent yet was for the other one.
            ui.ski = ui.st.cardio_ski;
            ui.mv_dirty = ui.cardio_result = false;
            ui.editing_until = 0;
            if (ui.screen == Screen::Row) show(Screen::Main);
        }
        if (now >= ui.editing_until && !ui.mv_dirty) {
            if (workout_mode::is_started(ui.mode) && !ui.st.loaded() && ui.mode_val != ui.st.mode_value()) ui.cardio_result = false;
            if (ui.mode == workout_mode::ISOMETRIC && ui.mode_val != ui.st.mode_value()) ui.isom_result = false;
            ui.mode_val = ui.st.mode_value();
        }
        if (ui.mode == workout_mode::ISOMETRIC && ui.st.loaded() && !was.loaded()) ui.isom_result = false;
        if (now >= ui.editing_until) adopt_band();
        // Adopt device values unless the user is mid-edit on the dial.
        if (now >= ui.editing_until) {
            bool lighter = false, heavier = false;   // changed on the Voltra itself
            if (ui.st.weight >= voltra::MIN_TARGET_LB && !ui.w_dirty) {
                lighter = ui.st.weight < ui.weight;
                heavier = ui.st.weight > ui.weight;
                ui.weight = ui.st.weight;
            }
            if (!ui.st.connected()) {
                ui.c_keep.clear();
                ui.e_keep.clear();
            }
            if (lb_mode()) {
                if (!ui.c_dirty) ui.chains = ui.st.chains_lb;
                if (!ui.e_dirty) ui.ecc = ui.st.eccentric_lb;
            } else {
                if (ui.st.chains >= 0 && !ui.c_dirty) ui.chains = ui.c_keep.adopt(ui.st.chains, now);
                if (ui.st.eccentric_known && !ui.e_dirty) ui.ecc = ui.e_keep.adopt(ui.st.eccentric, now);
            }
            if (heavier) reshare_unequal();
            if (lighter) restore_modes();
            if (!ui.c_dirty) ui.style = device_style(ui.st);
        }
        if (now < ui.toggle_pending_until && ui.st.loaded() == ui.toggle_target_loaded) {
            ui.toggle_pending_until = 0;   // confirmed
        }
    }
    if (state_changed) {
        // A set is under way while the Voltra's workout status says so and the cable
        // has actually moved (the status turns "active" on loading, before any rep).
        // It ends the moment the status goes to resting or unloading. The fitness mode
        // cannot do this: it stays at 1 through every set after the first.
        const bool moving = ui.st.rep_phase >= 1 && ui.st.rep_phase <= 3;
        const int ws = ui.st.workout_status;
        if (ui.mode == workout_mode::SLED && ui.st.loaded()) ui.cardio_result = ui.st.reps > 0;
        if (!ui.st.loaded()) {
            ui.set_active = false;
        } else if (ui.mode == workout_mode::ISOMETRIC) {   // no reps: the force tells
            ui.set_active = ui.st.isom_active;
            if (ui.set_active) ui.isom_result = true;
        } else if (ui.mode == workout_mode::ROWING) {   // from start to finish, pauses included
            ui.set_active = true;
            ui.cardio_result = ui.st.cardio.distance_m > 0;
        } else if (ws >= 0) {
            if (ws != voltra::WORKOUT_STATUS_ACTIVE) ui.set_active = false;
            else if (moving) ui.set_active = true;
        } else {
            // no status seen yet: fall back to the mode, which covers the first set
            const int mode = ui.st.fitness_mode >= 0 ? (ui.st.fitness_mode & 0xFF) : -1;
            if (mode == voltra::FITNESS_MODE_STRENGTH_IDLE) ui.set_active = false;
            else if (moving) ui.set_active = true;
        }
        if (ui.screen == Screen::Distance && ui.st.loaded()) show(Screen::Main);   // started on the Voltra
        // The first pull closes the settings and shows the set, as on the Voltra.
        if (ui.set_active && (ui.screen == Screen::Settings || ui.screen == Screen::Band || ui.screen == Screen::Iso ||
                              ui.screen == Screen::Damper || ui.screen == Screen::Isometric ||
                              ui.screen == Screen::Row)) {
            if (ui.adjust_row) end_adjust();
            show(Screen::Main);
        }
    }
    if (ui.auto_load_pending_until && (ui.st.auto_loading() || ui.st.loaded())) {
        ui.auto_load_pending_until = 0;   // the Voltra has taken over
    }
    if (ui.auto_load_pending_until && now >= ui.auto_load_pending_until) {
        ui.auto_load_pending_until = 0;
        if (ui.screen == Screen::Main) refresh_main();
    }
    if (ui.check_until > 1 && now >= ui.check_until) {   // tick over
        ui.check_until = 1;   // done, but not to be shown again for this auto load
        if (ui.screen == Screen::Main) refresh_main();
    }
    if (ui.editing_until && now >= ui.editing_until) {   // done setting: back to the live number
        ui.editing_until = 0;
        adopt_band();   // also if the Voltra refused the change and nothing new was reported
        if (ui.screen == Screen::Band || ui.screen == Screen::Settings) refresh_menu();
        if (ui.screen == Screen::Iso) refresh_iso();
        if (ui.screen == Screen::Damper) refresh_damper();
        if (ui.screen == Screen::Isometric) refresh_isometric();
        if (ui.screen == Screen::Row) refresh_row();
        if (ui.screen == Screen::Main && workout_mode::has_value(ui.mode)) refresh_main();
    }
    bool pending_expired = ui.toggle_pending_until && now >= ui.toggle_pending_until;
    if (pending_expired) ui.toggle_pending_until = 0;

    if (devs_changed) {
        ui.last_dev_version = c.devicesVersion();
        ui.devs = c.devices();
    }

    poll_pick(now);
    route();
    poll_turn_arrows(now);
    poll_hold_bar(now);

    switch (ui.screen) {
        case Screen::Main:
            if (state_changed || pending_expired) refresh_main();
            break;
        case Screen::Settings:
            if (state_changed) refresh_settings();
            break;
        case Screen::Band:
            if (state_changed) refresh_band();
            break;
        case Screen::Iso:
            if (state_changed) refresh_iso();
            break;
        case Screen::Damper:
            if (state_changed) refresh_damper();
            break;
        case Screen::Isometric:
            if (state_changed) refresh_isometric();
            break;
        case Screen::Row:
            if (state_changed) refresh_row();
            break;
        case Screen::Distance:
            if (state_changed) refresh_distance();
            break;
        case Screen::Knob:
            break;   // nothing of the Voltra's
        case Screen::Start:
            if (devs_changed) rebuild_device_list();
            if (state_changed) refresh_start();
            break;
    }


    // knob battery: read every second, smoothed by battery_poll()
    if (now - ui.last_kbat_ms >= 1000) {
        ui.last_kbat_ms = now;
        const int kbat = battery_poll();
        if (kbat != ui.kbat) {
            ui.kbat = kbat;
            refresh_top();
        }
    }

    if (ui.adjust_row && (int32_t)(now - ui.adjust_until) >= 0) end_adjust();

    update_backlight();
}

}  // namespace

void ui_init()
{
    load_mode_pcts();
    load_knob_settings();
    build_main();
    build_settings();
    build_band();
    build_iso();
    build_damper();
    build_isometric();
    build_row();
    build_distance();
    build_knob();
    build_start();
    ui.st = VClient::instance().state();
    refresh_main();
    lv_obj_set_parent(ui.btn_top, ui.scr_start);
    lv_scr_load(ui.scr_start);
    set_choosing(ui.st.conn == ConnState::Idle);   // no Voltra remembered yet
    lv_timer_create(poll_cb, 25, nullptr);
}
