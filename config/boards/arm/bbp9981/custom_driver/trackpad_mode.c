/* SPDX-License-Identifier: Apache-2.0
 * Physical-key listener and mode publication extracted from the A320 driver.
 * Event ordering, independent atomics and the aA/SYM owner protocol deliberately
 * match v2.2.9. Sensor I/O and motion accumulation do not belong in this service.
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/logging/log.h>
#include <zmk/event_manager.h>
#include <zmk/events/position_state_changed.h>
#if IS_ENABLED(CONFIG_ZMK_BLE)
#include <zmk/ble.h>
#endif
#if IS_ENABLED(CONFIG_SETTINGS)
#include <zephyr/settings/settings.h>
#include <string.h>
#endif
#include "a320_0x57.h"
#include "trackpad_key_state.h"
#include "trackpad_scroll_lock.h"
#include "trackpad_mode.h"
#include "aa_sym_ctrl.h"

/* Retain the original logging identity as well as listener registration name. */
LOG_MODULE_DECLARE(a320, CONFIG_A320_LOG_LEVEL);

static struct tp_key_state scroll_keys;
/* Coherent mode + transition epoch, also safe for future cross-thread readers. */
static atomic_t scroll_mode_snapshot;
/* Mouse orientation is a volatile mouse-only flag; other layers ignore it. */
static atomic_t mouse_orientation_snapshot;
/* Shoulder modifiers are owned only by the conditional UPPER-layer behavior. */
static atomic_t scroll_shoulder_modifier_snapshot;

/* Bit 0 is physical Ctrl; upper bits record every speed transition.
 * Detect press+release between polls without clearing pointer state in the listener.
 */
static atomic_t cursor_speed_snapshot;
static bool sym_physically_pressed;
#define TP_SYM_POSITION 40

/* ==== position_state_changed event listener ==== */
static int ctrl_listener_cb(const zmk_event_t *eh) {
    const struct zmk_position_state_changed *ev = as_zmk_position_state_changed(eh);
    if (!ev) {
        return ZMK_EV_EVENT_BUBBLE;
    }

    if (ev->position == 37) {
        /* Keep original physical Ctrl slow-pointer behavior, separate from SYM Ctrl. */
        uint32_t speed = (uint32_t)atomic_get(&cursor_speed_snapshot);
        if (((speed & 1U) != 0) != ev->state) {
            uint32_t next = ((speed + 2U) & ~1U) | (ev->state ? 1U : 0U);
            atomic_set(&cursor_speed_snapshot, (int32_t)next);
        }
    }
    bool was_latched = scroll_keys.latched;
    tp_key_state_update(&scroll_keys, ev->position, ev->state, ev->timestamp);
    atomic_set(&scroll_mode_snapshot, scroll_keys.snapshot);
    if (was_latched != scroll_keys.latched) {
        /* Each lock session starts unrotated; a held aA override does not reset it. */
        tp_scroll_rotation_reset();
        tp_scroll_gesture_cancel();
        LOG_INF("Scroll lock %s (aA double tap)", scroll_keys.latched ? "ON" : "OFF");
    }
    if ((ev->state && ev->position != TP_BLACKBERRY_POSITION &&
         ev->position != TP_BACK_POSITION && ev->position != TP_MOUSE_TOGGLE_POSITION &&
         ev->position != TP_SCROLL_APPLE_TOGGLE_POSITION) ||
        ev->position == TP_AA_POSITION) {
        /* Other keys and either aA edge invalidate a partial gesture/shortcut. */
        tp_scroll_gesture_cancel();
    }
    if (ev->position == TP_SYM_POSITION) { sym_physically_pressed = ev->state; }
    if (ev->position == TP_AA_POSITION || ev->position == TP_SYM_POSITION) {
        if (scroll_keys.pressed && sym_physically_pressed) {
            /* SYM-first is also a chord, never an aA double-tap scroll toggle. */
            scroll_keys.interrupted = true;
            scroll_keys.tap_pending = false;
            scroll_keys.double_candidate = false;
        }
        int err = tp_sym_ctrl_update(scroll_keys.pressed, sym_physically_pressed, ev->timestamp);
        if (err < 0) {
            LOG_ERR("aA/SYM Ctrl state update failed: %d", err);
        }
    }
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(a320_ctrl_listener, ctrl_listener_cb);
ZMK_SUBSCRIPTION(a320_ctrl_listener, zmk_position_state_changed);

bool tp_scroll_mode_active(void) {
    return ((uint32_t)atomic_get(&scroll_mode_snapshot) & TP_MODE_FLAGS) != 0;
}
bool tp_scroll_lock_is_latched(void) {
    return ((uint32_t)atomic_get(&scroll_mode_snapshot) & TP_MODE_LATCHED) != 0U;
}
bool tp_scroll_aa_is_pressed(void) { return tp_aa_is_pressed(); }
bool tp_scroll_is_locked(void) {
    /* A held aA temporarily restores the original scroll mode over a latched lock. */
    return tp_scroll_lock_is_latched() && !tp_scroll_aa_is_pressed();
}
bool tp_mouse_orientation_reversed(void) {
    return atomic_get(&mouse_orientation_snapshot) != 0;
}
bool tp_mouse_orientation_toggle(void) {
    int32_t next = tp_mouse_orientation_reversed() ? 0 : 1;
    atomic_set(&mouse_orientation_snapshot, next);
    return next != 0;
}

/* Learned Apple-scroll host set: keyed by Bluetooth identity-address
 * fingerprint (never profile/slot index). Toggle is the UPPER F double-tap. */
#define TP_SCROLL_APPLE_MAX_HOSTS 8U
#define TP_SCROLL_APPLE_RECORD_VERSION 1U
#define TP_SCROLL_APPLE_SETTINGS_SUBTREE "bbp9981_scroll"
#define TP_SCROLL_APPLE_SETTINGS_LEAF "apple_hosts_v1"
struct tp_scroll_apple_record {
    uint8_t version;
    uint8_t count;
    uint32_t hosts[TP_SCROLL_APPLE_MAX_HOSTS];
};
static atomic_t scroll_apple_host_count;
static atomic_t scroll_apple_hosts[TP_SCROLL_APPLE_MAX_HOSTS];

static void scroll_apple_save(void) {
#if IS_ENABLED(CONFIG_SETTINGS)
    struct tp_scroll_apple_record record = {
        .version = TP_SCROLL_APPLE_RECORD_VERSION,
        .count = (uint8_t)atomic_get(&scroll_apple_host_count),
    };
    for (uint8_t i = 0U; i < record.count; ++i) {
        record.hosts[i] = (uint32_t)atomic_get(&scroll_apple_hosts[i]);
    }
    int ret = settings_save_one(TP_SCROLL_APPLE_SETTINGS_SUBTREE "/" TP_SCROLL_APPLE_SETTINGS_LEAF,
                                &record, sizeof(record));
    if (ret < 0) { LOG_WRN("Apple scroll host save failed: %d", ret); }
#endif
}

bool tp_scroll_apple_invert_active(void) {
#if IS_ENABLED(CONFIG_ZMK_BLE)
    int index = zmk_ble_active_profile_index();
    if (index < 0) { return false; }
    const bt_addr_le_t *addr = zmk_ble_profile_address((uint8_t)index);
    if (addr == NULL || bt_addr_le_cmp(addr, BT_ADDR_LE_ANY) == 0) { return false; }
    uint32_t fingerprint = tp_scroll_apple_addr_fingerprint(addr->a.val, addr->type);
    int count = (int)atomic_get(&scroll_apple_host_count);
    for (int i = 0; i < count; ++i) {
        if ((uint32_t)atomic_get(&scroll_apple_hosts[i]) == fingerprint) { return true; }
    }
#endif
    return false;
}

bool tp_scroll_apple_toggle_active_host(void) {
#if IS_ENABLED(CONFIG_ZMK_BLE)
    int index = zmk_ble_active_profile_index();
    if (index < 0) { return false; }
    const bt_addr_le_t *addr = zmk_ble_profile_address((uint8_t)index);
    if (addr == NULL || bt_addr_le_cmp(addr, BT_ADDR_LE_ANY) == 0) {
        LOG_WRN("Apple scroll toggle: active BLE profile is open");
        return false;
    }
    uint32_t fingerprint = tp_scroll_apple_addr_fingerprint(addr->a.val, addr->type);
    int count = (int)atomic_get(&scroll_apple_host_count);
    for (int i = 0; i < count; ++i) {
        if ((uint32_t)atomic_get(&scroll_apple_hosts[i]) == fingerprint) {
            for (int j = i + 1; j < count; ++j) {
                atomic_set(&scroll_apple_hosts[j - 1], atomic_get(&scroll_apple_hosts[j]));
            }
            atomic_set(&scroll_apple_hosts[count - 1], 0);
            atomic_set(&scroll_apple_host_count, count - 1);
            scroll_apple_save();
            LOG_INF("Apple scroll direction OFF for this host");
            return false;
        }
    }
    if (count >= (int)TP_SCROLL_APPLE_MAX_HOSTS) {
        LOG_WRN("Apple scroll host set full");
        return false;
    }
    atomic_set(&scroll_apple_hosts[count], (atomic_val_t)fingerprint);
    atomic_set(&scroll_apple_host_count, count + 1);
    scroll_apple_save();
    LOG_INF("Apple scroll direction ON for this host");
    return true;
#else
    return false;
#endif
}

#if IS_ENABLED(CONFIG_SETTINGS)
static int scroll_apple_settings_set(const char *name, size_t len,
                                     settings_read_cb read_cb, void *cb_arg) {
    if (name == NULL || strcmp(name, TP_SCROLL_APPLE_SETTINGS_LEAF) != 0) { return -ENOENT; }
    struct tp_scroll_apple_record record;
    if (len != sizeof(record) || read_cb == NULL) { return -EINVAL; }
    ssize_t n = read_cb(cb_arg, &record, sizeof(record));
    if (n != (ssize_t)sizeof(record) || record.version != TP_SCROLL_APPLE_RECORD_VERSION ||
        record.count > TP_SCROLL_APPLE_MAX_HOSTS) { return -EINVAL; }
    for (uint8_t i = 0U; i < TP_SCROLL_APPLE_MAX_HOSTS; ++i) {
        atomic_set(&scroll_apple_hosts[i], i < record.count ? (atomic_val_t)record.hosts[i] : 0);
    }
    atomic_set(&scroll_apple_host_count, record.count);
    return 0;
}
static int scroll_apple_settings_commit(void) { return 0; }
SETTINGS_STATIC_HANDLER_DEFINE(bbp9981_scroll_apple, TP_SCROLL_APPLE_SETTINGS_SUBTREE, NULL,
                               scroll_apple_settings_set, scroll_apple_settings_commit, NULL);
#endif
static uint32_t scroll_shoulder_bit(uint32_t position) {
    if (position == TP_LEFT_SHOULDER_POSITION) { return TP_SCROLL_SHOULDER_LEFT_BIT; }
    if (position == TP_RIGHT_SHOULDER_POSITION) { return TP_SCROLL_SHOULDER_RIGHT_BIT; }
    return 0U;
}
void tp_scroll_shoulder_modifier_update(uint32_t position, bool pressed) {
    uint32_t bit = scroll_shoulder_bit(position);
    if (bit == 0U) { return; }
    uint32_t current = (uint32_t)atomic_get(&scroll_shoulder_modifier_snapshot);
    uint32_t next = pressed ? (current | bit) : (current & ~bit);
    atomic_set(&scroll_shoulder_modifier_snapshot, (int32_t)next);
}
bool tp_scroll_shoulder_slow_active(void) {
    return tp_scroll_is_locked() &&
           ((uint32_t)atomic_get(&scroll_shoulder_modifier_snapshot) != 0U);
}
bool tp_aa_is_pressed(void) {
    return ((uint32_t)atomic_get(&scroll_mode_snapshot) & TP_MODE_PRESSED) != 0;
}

uint32_t tp_mode_scroll_snapshot(void) {
    return (uint32_t)atomic_get(&scroll_mode_snapshot);
}
uint32_t tp_mode_speed_snapshot(void) {
    return (uint32_t)atomic_get(&cursor_speed_snapshot);
}
uint32_t tp_mode_shoulder_snapshot(void) {
    return (uint32_t)atomic_get(&scroll_shoulder_modifier_snapshot);
}
void tp_mode_init(void) {
    atomic_set(&scroll_shoulder_modifier_snapshot, 0);
}
