#!/usr/bin/env python3
"""Static contract for the learned Apple-host scroll-direction toggle (v2.3.7).

v2.3.6's BLE link-parameter heuristic was reported ineffective on the user's
Mac/iPad. v2.3.7 removes that guess: the user double-taps UPPER F on the host
to add/remove its Bluetooth identity-address fingerprint in a persistent
8-host set. No profile/slot index is used.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRIVER = ROOT / 'config/boards/arm/bbp9981/custom_driver'
HEADER = DRIVER / 'trackpad_scroll_lock.h'
MODE = DRIVER / 'trackpad_mode.c'
GESTURE = DRIVER / 'behavior_aa_scroll_gesture_key.c'
A320 = DRIVER / 'a320_0x57.c'
SHOULDER = DRIVER / 'behavior_aa_scroll_shoulder.c'


def check():
    header = HEADER.read_text(encoding='utf-8')
    assert 'tp_scroll_apple_addr_fingerprint' in header
    assert 'tp_scroll_apple_toggle_active_host' in header
    assert 'tp_scroll_apple_from_link_params' not in header, 'v2.3.6 guess must be gone'
    assert 'TP_SCROLL_APPLE_TOGGLE_POSITION 20u' in header
    mode = MODE.read_text(encoding='utf-8')
    assert 'zmk_ble_profile_address' in mode, 'must key learned set by host identity address'
    assert 'zmk_ble_active_profile_index' in mode, 'only used to obtain the active address, never stored'
    assert 'scroll_apple_hosts' in mode and 'settings_save_one' in mode
    gesture = GESTURE.read_text(encoding='utf-8')
    assert 'GESTURE_APPLE_TOGGLE' not in gesture and 'tp_scroll_apple_toggle_active_host' in gesture and 'event.position == TP_SCROLL_APPLE_TOGGLE_POSITION' in gesture
    a320 = A320.read_text(encoding='utf-8')
    assert 'scroll_apple_invert' in a320
    assert 'wheel_y = tp_scroll_negate_saturated(wheel_y)' in a320
    assert 'tp_scroll_apple_invert_active' in SHOULDER.read_text(encoding='utf-8')
    # The UPPER F/P20 key must actually invoke the gesture behavior, not &none.
    import re as _re
    for kp in [ROOT / 'config/bbp9981.keymap', ROOT / 'config/boards/arm/bbp9981/bbp9981.keymap']:
        text = kp.read_text(encoding='utf-8')
        block = _re.search(r'upper_layer\s*\{.*?bindings\s*=\s*<(.*?)>;', text, _re.S).group(1)
        items = [' '.join(x.split()) for x in _re.findall(r'&[^&]+', block)]
        assert len(items) == 42 and items[20] == '&aa_scroll_gesture_key', (kp, items[20])
    print('PASS daily scroll apple static guard: v2.3.8 direct single-press per-identity toggle, no link-param guess, both scroll sources wired, UPPER P20 bound')


if __name__ == '__main__':
    check()
