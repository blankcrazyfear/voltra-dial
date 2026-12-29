#pragma once
/*
 * BLE client for the Beyond Power Voltra (NimBLE, runs in its own FreeRTOS task).
 *
 * The UI talks to it through "desired state" requests that are coalesced, so a
 * fast-turning dial never floods the link; the task paces writes at ~90 ms like
 * the official app and reads the device state back after every write.
 */
#include <stdint.h>

#include <atomic>
#include <string>
#include <vector>

#include "ui/workout_mode.h"
#include "voltra_protocol.h"
#include "isometric_test.h"
#include "pulled_distance.h"

namespace voltra {

enum class ConnState : uint8_t {
    Idle,          // no target, not scanning
    Scanning,      // looking for Voltras
    Connecting,    // GATT connect + discovery
    Handshaking,   // bootstrap sent, waiting for first parsed response
    Ready,         // connected and validated
    Reconnecting,  // link lost, retrying
};

struct FoundDevice {
    std::string name;
    std::string address;
    uint8_t addr_type = 0;
    int rssi = 0;
    uint32_t last_seen_ms = 0;
};

struct DeviceState {
    ConnState conn = ConnState::Idle;
    char device_name[24] = {0};
    char address[20] = {0};
    char status[40] = {0};
    bool protocol_ok = false;

    int battery = -1;          // %
    int weight = -1;           // base weight lb (-1 unknown)
    // Chains and eccentric exist in both units. Which pair is authoritative follows the
    // Voltra's lb/% setting (accessory_display); the device derives the other pair.
    int chains = -1;           // percent of the base weight
    int eccentric = 0;         // percent of the base weight, +/-
    int chains_lb = 0;         // pounds
    int eccentric_lb = 0;      // pounds, +/-
    bool eccentric_known = false;
    int inverse_chains = -1;   // 1/0, -1 unknown
    int mountain = -1;         // 1 on / 0 off / -1 unknown
    /** The Voltra's lb/% display setting for accessories: 1 = percent, 0 = pounds, -1 unknown. */
    int accessory_display = -1;
    /** The Voltra's lb/kg setting: 1 = kg, 0 = lb, -1 unknown (shown as lb). */
    int weight_unit_kg = -1;
    int max_weight = DEFAULT_MAX_TARGET_LB;   // the Voltra's max-weight setting, lb
    int max_chains_pct = 100;  // device limit when in percent mode
    int max_ecc_pct = 60;      // device limit when in percent mode
    int fitness_mode = -1;     // raw PARAM_BP_SET_FITNESS_MODE
    int direct_load_countdown_ms = 0;   // auto load: time left before it loads, 0 = none
    int direct_load_status = -1;        // auto load progress (DIRECT_LOAD_ST_*), -1 unknown
    int workout_state = -1;    // raw PARAM_FITNESS_WORKOUT_STATE
    int band_lb = -1;          // main setting of the other modes, -1 not read yet
    int band_rom = -1;         // resistance band: 1 stretch set by the first rep, 0 by band_len_cm
    int band_len_cm = -1;
    int band_inverse = -1;
    int band_log = -1;         // resistance curve: 1 logarithm, 0 power law
    int damper_level = -1;     // 0 to 9, -1 unknown
    int unload[UNLOAD_KINDS] = {-1, -1};   // weight and band, by AutoUnload: reps and seconds, 0 off, -1 unknown
    int holding = 0;           // HOLDING_*, read while loaded with the holding time on
    int holding_ms = 0;
    uint32_t holding_at = 0;   // when that was read, millis()
    int experience = -1;       // damper: 1 standard, 0 intense, -1 unknown
    int pull_peak_w = 0;       // peak power of the pull under way, or of the last one
    // Isometric test: its settings, -1 unknown, then the test under way or the last one
    int isom_lb = -1;          // force range
    int isom_s = -1;           // time limit
    int isom_metric = -1;      // 1 weight, 0 force in newtons
    int body_100g = -1;        // body weight, 0.1 kg; 0 not set
    bool voltra_settings = false;   // something is open over the mode on the Voltra, or it is being left: nothing to load
    bool voltra_window = false;     // the former, for certain
    bool isom_active = false;
    int isom_force = 0, isom_peak = 0;   // 0.1 lb
    int isom_ms = 0;
    // Cardio: its settings, -1 unknown, then the session under way or the last one
    int cardio_ski = -1;       // 1 ski, 0 row
    int row_level = -1, ski_level = -1;   // 0 to 9
    int row_wear = -1;         // 0 to 9, rowing only
    CardioTelemetry cardio;
    int cardio_level() const { return cardio_ski < 0 ? -1 : cardio_ski ? ski_level : row_level; }
    int target_tenths = -1;    // band, isokinetic: resistance right now, 0.1 lb
    int iso[ISO_SETTINGS] = {-1, -1, -1, -1, -1, -1};   // isokinetic: its settings, by IsoSetting
    int isokinetic_mm_s = -1;
    int sled_distance = -1;    // sled pull: its custom distance, 0.1 m, 0 = none, -1 = not read
    int sled_lb = -1;          // sled pull: its custom weight
    int sled_preset = 0;       // or a preset (workout_mode::SLED_PRESETS), 0 = custom
    int pulled_mm = 0;         // cable pulled out since loading, added up
    int sled_goal_mm = 0;      // sled pull's distance goal, 0 = none; see sled_goal()
    /** The goal while it is run. The next start from the knob is Just Pull, so none at rest. */
    int sled_goal() const { return loaded() ? sled_goal_mm : 0; }
    /** Sled pull: metres done, or with a goal those left, as on the Voltra (in 0.1 m steps). */
    int sled_distance_mm() const
    {
        const int done = pulled_mm / 100 * 100;
        const int goal = sled_goal();
        return goal <= 0 ? done : done >= goal ? 0 : goal - done;
    }
    /** The open mode's main setting, -1 if unknown (or weight training: see weight). */
    int mode_value() const
    {
        return workout_state == WORKOUT_STATE_BAND         ? band_lb
               : workout_state == WORKOUT_STATE_ISOKINETIC ? isokinetic_mm_s
               : workout_state == WORKOUT_STATE_DAMPER     ? damper_level
               : workout_state == WORKOUT_STATE_ISOMETRIC  ? isom_lb
               : workout_state == WORKOUT_STATE_CARDIO     ? cardio_level()
               : workout_state == WORKOUT_STATE_SLED       ? workout_mode::sled_weight(sled_lb, sled_preset)
                                                           : -1;
    }
    int activation = -1;       // 1 activated / 0 / -1 unknown
    int force_lb = 0;
    bool force_known = false;
    int position_cm = 0;
    int cable_rest_cm = -1;   // the Voltra's cable length setting; -1 not read yet
    uint16_t reps = 0;
    uint8_t sets = 0;
    uint8_t rep_phase = 0;
    int live_force_tenths = -1;   // live resistance from rep telemetry, 0.1 lb; -1 unknown
    int workout_status = -1;   // WORKOUT_STATUS_*, -1 not seen yet
    uint32_t last_rx_ms = 0;

    bool connected() const { return conn == ConnState::Handshaking || conn == ConnState::Ready; }
    /** The Voltra's auto load is running: waiting for the cable pull, or counting down. */
    bool auto_loading() const { return voltra_auto_loading(fitness_mode, direct_load_status); }
    /** Auto load has counted down and the weight is coming on. */
    bool engaging() const
    {
        return voltra::fitness_mode_is_auto_load(fitness_mode) &&
               direct_load_status == voltra::DIRECT_LOAD_ST_ENGAGING;
    }
    /** Weight on: a set active, idle/resting between sets, or loaded by auto load. */
    bool loaded() const { return voltra_loaded(fitness_mode, direct_load_status); }
    /**
     * True when the Voltra is set to pounds for accessories. In that mode the pound
     * registers hold the setting and the percentages are derived; in percent mode it is
     * the other way round, and a write to the derived pair is reverted within ~100 ms.
     */
    bool accessory_lb() const { return accessory_display == 0; }
    const char *accessory_unit() const { return accessory_lb() ? "lb" : "%"; }
    bool weight_kg() const { return weight_unit_kg == 1; }
};

class Client {
public:
    static Client &instance();

    /** Initialise NimBLE and start the worker task. Auto-connects to the saved device if any. */
    void begin();

    // --- requests (safe from any task) ---------------------------------------
    void scanStart();
    void scanStop();
    void connectTo(const FoundDevice &dev);
    void disconnect();                 // user initiated; disables auto-reconnect
    void forgetSavedDevice();

    void setWeight(int lb);
    /** Open a workout mode on the Voltra (WORKOUT_STATE_*), 0 for its menu. Dropped while anything is loaded. */
    void openMode(int workout_state);
    /** Main setting of a mode other than weight training; dropped if the Voltra has left it. */
    void setModeValue(int workout_state, int value);
    /**
     * Resistance band settings. Dropped unless the band is open. Under load they
     * take effect at once, as on the Voltra itself.
     * Setting a length also makes the band use it.
     */
    void setBandLength(int cm);
    void setBandByRom(bool on);
    void setBandInverse(bool on);
    /** Weight training and band: let go of the weight after so many reps or seconds, 0 = never. */
    void setAutoUnload(voltra::AutoUnload kind, int value);
    void setBandLogCurve(bool on);
    /** Isokinetic: one of its settings. Dropped unless that mode is open. */
    void setIsokinetic(IsoSetting which, int value);
    /** Damper: Resistance Experience. Dropped unless that mode is open. */
    void setIntense(bool on);
    /** Isometric test: body weight in 0.1 kg, and newtons or weight. Dropped unless that mode is open. */
    void setBodyWeight(int hundred_g);
    void setIsometricMetric(bool weight);
    /** Cardio, rowing: the simulated wear level, 0 to 9. Dropped unless that mode is open. */
    void setRowWear(int level);
    /** Cardio: ski or row, not during a session. */
    void setSki(bool ski);
    /** Amounts are in pounds when `lb` is true, else percent of the base weight. */
    void setChains(int value, bool lb);
    void setEccentric(int value, bool lb);
    void setInverseChains(bool on);
    void setMountain(bool on);
    void load();
    /** Cardio and sled pull: start a distance, by its place in the list (workout_mode::distance). */
    void startDistance(int index);
    void unload();
    /** Start the Voltra's auto load: it loads once the cable is pulled out and held. */
    void autoLoad();
    /**
     * Load straight away with the cable already pulled out (the Voltra's "direct load").
     * A plain load is refused then, so this starts an auto load and bypasses its countdown.
     * If the bypass does not take, it is an auto load. load() picks this by itself.
     */
    void directLoad();
    void refresh();

    // --- state --------------------------------------------------------------
    DeviceState state() const;
    uint32_t version() const { return version_.load(std::memory_order_relaxed); }
    std::vector<FoundDevice> devices() const;
    uint32_t devicesVersion() const { return devices_version_.load(std::memory_order_relaxed); }
    bool hasSavedDevice() const { return !saved_addr_.empty(); }
    std::string savedDeviceName() const;

    // internal (public for the static callbacks)
    void onScanResult(const std::string &name, const std::string &addr, uint8_t addr_type, int rssi, bool is_voltra);
    void onScanEnd();
    void onDisconnected(int reason);
    void onNotify(uint8_t slot, const uint8_t *data, size_t len);
    void task();

private:
    Client() = default;

    struct Requests {
        bool scan_start = false;
        bool scan_stop = false;
        bool connect = false;
        bool disconnect = false;
        bool refresh = false;
        bool load = false;
        bool unload = false;
        bool auto_load = false;
        bool direct_load = false;   // with auto_load: bypass the countdown
        bool has_weight = false;
        bool has_chains = false;
        bool has_eccentric = false;
        bool has_inverse = false;
        bool has_mountain = false;
        int weight = 0;
        int value_mode = 0;          // workout state mode_value is for, 0 = none
        int mode_value = 0;
        int band_len = -1;           // -1 = not requested
        int band_rom = -1;
        int band_inverse = -1;
        int band_log = -1;
        int intense = -1;
        int auto_unload[UNLOAD_KINDS] = {-1, -1};
        int body = -1;
        int isom_metric = -1;
        int row_wear = -1;
        int ski = -1;
        int distance = -1;           // with load: -1 = none
        int open_mode = -1;          // -1 = not requested, 0 = the menu
        int iso[ISO_SETTINGS] = {-1, -1, -1, -1, -1, -1};
        int chains = 0;
        int eccentric = 0;
        bool inverse = false;
        bool mountain = false;
        bool chains_lb = false;      // chains/eccentric given in pounds rather than percent
        bool eccentric_lb = false;
        FoundDevice target;
    };

    struct Frame {
        uint8_t data[64];
        uint8_t len;
    };

    void lockState() const;
    void unlockState() const;
    void bump() { version_++; }

    bool takeRequests(Requests &out);
    void handleFrame(const uint8_t *frame, size_t len);

    void startScan();
    void stopScan();
    bool doConnect(const std::string &addr, uint8_t addr_type);
    void teardown();
    void enqueue(const uint8_t *data, size_t len);
    /** Queue a frame ahead of everything waiting, for reads a user action is blocked on. */
    void enqueueFront(const uint8_t *data, size_t len);
    void enqueueFrontInOrder(Frame *frames, size_t count);
    bool queueEmpty() const { return q_head_ == q_tail_; }
    size_t queueDepth() const
    {
        const size_t cap = sizeof(queue_) / sizeof(queue_[0]);
        return (q_tail_ + cap - q_head_) % cap;
    }
    void queueBootstrap();
    void queueStatusRead();
    void queueParamWriteU16(uint16_t param, uint16_t value);
    void queueParamWriteU8(uint16_t param, uint8_t value);
    void queueParamWriteI32(uint16_t param, int32_t value);
    bool writeNext();
    uint16_t nextSeq() { return seq_++; }

    /** Start the window in which async fitness-mode echoes are ignored. */
    void guardModeEcho();

    /** Last unfiltered fitness mode reported by the device. */
    int reportedMode() const;

    void loadSaved();
    void saveDevice(const std::string &addr, uint8_t type, const std::string &name);
    void setStatus(const char *s);

    // state (protected by mutex_)
    mutable void *mutex_ = nullptr;
    DeviceState state_;
    std::atomic<uint32_t> version_{0};
    std::vector<FoundDevice> devices_;
    std::atomic<uint32_t> devices_version_{0};
    Requests req_;
    // Guards against the device echoing a stale fitness mode after a settings write.
    uint32_t mode_guard_until_ = 0;
    // The Voltra steps 0 -> 1 -> 5 rather than jumping straight to loaded, so a single
    // write often lands on an intermediate state. Re-issue until the target is reached.
    bool load_intent_ = false;
    bool load_intent_target_ = false;   // true = want loaded
    bool load_held_ = false, load_reassert_ = false;   // see load_lost()
    uint8_t load_retries_ = 0;
    uint32_t load_next_retry_ms_ = 0;
    /**
     * Last fitness mode the device actually reported. `state_.fitness_mode` is the
     * UI-facing value and is held at "loaded" while a re-assert is in flight, so the
     * retry logic needs the unfiltered one to know whether it is done.
     */
    int reported_mode_ = -1;
    /** While set, poll the auto-load countdown quickly so the screen can count along. */
    uint32_t auto_load_watch_until_ = 0;
    uint32_t auto_load_started_ms_ = 0;
    // Direct load: bypass the auto-load countdown once the Voltra reports it is waiting.
    bool bypass_pending_ = false;
    PulledDistance pulled_;     // guarded by the state lock
    IsometricTest isom_test_;
    void applyMode(uint32_t now, bool &changed);
    int reported_state_ = -1;     // PARAM_FITNESS_WORKOUT_STATE as read
    int screen_id_ = -1;          // -1 = not read since the workout state went to 0
    int ongoing_ui_ = -1;         // PARAM_ONGOING_UI, -1 = not read since the workout state changed
    uint32_t state_change_ms_ = 0;
    uint32_t state_zero_ms_ = 0;  // when the workout state went to 0
    uint32_t last_screen_poll_ms_ = 0;
    bool cardio_subscribed_ = false;   // asked for the cardio telemetry since connecting
    uint32_t last_cardio_poll_ms_ = 0;
    uint32_t last_holding_poll_ms_ = 0;
    bool let_go_ = false;         // the workout status said unloaded: a mode read of "loaded" is stale
    void queueCardioRead();
    // A load waits for a fresh cable position to choose a plain or a direct load.
    bool load_choosing_ = false;
    uint32_t load_choose_deadline_ = 0;
    uint32_t position_read_ms_ = 0;   // when BP_RUNTIME_POSITION_CM was last read
    void startPlainLoad(uint32_t now);
    void startAutoLoad(uint32_t now, bool bypass_countdown);
    uint32_t last_auto_load_poll_ms_ = 0;
    void queueDirectLoadRead();

    // diagnostic register sweep (VOLTRA_DIAG builds only)
    bool sweep_active_ = false;
    size_t sweep_pos_ = 0;
    uint32_t sweep_next_ms_ = 0;

    // worker-task-private
    void *client_ = nullptr;        // NimBLEClient*
    void *write_chr_ = nullptr;     // NimBLERemoteCharacteristic*
    FrameAssembler assemblers_[3];
    Frame queue_[32];
    uint8_t q_head_ = 0, q_tail_ = 0;
    uint16_t seq_ = 7;
    uint32_t last_write_ms_ = 0;
    uint32_t last_poll_ms_ = 0;
    uint32_t handshake_started_ms_ = 0;
    uint32_t reconnect_at_ms_ = 0;
    uint32_t reconnect_delay_ms_ = 0;
    bool scanning_ = false;
    bool want_scan_ = false;
    bool auto_reconnect_ = false;
    std::atomic<bool> disconnected_flag_{false};
    std::atomic<bool> scan_ended_flag_{false};
    std::string target_addr_;
    uint8_t target_type_ = 0;
    std::string target_name_;
    std::string saved_addr_;
    uint8_t saved_type_ = 0;
    std::string saved_name_;
};

}  // namespace voltra
