#!/usr/bin/env python3
"""Static contract for the Apple-host scroll-direction heuristic.

The classifier is based on the BLE link parameters recorded by the public
ZMK OS-detection hardware captures (macOS 0/72, iPhone 4/100, Windows 0/200,
Android/Linux 30/400), NOT on a Bluetooth profile/slot number. This gate
also refuses accidentally putting a slot-index check into the scroll path.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / 'config/boards/arm/bbp9981/custom_driver/trackpad_scroll_lock.h'
A320 = ROOT / 'config/boards/arm/bbp9981/custom_driver/a320_0x57.c'
SHOULDER = ROOT / 'config/boards/arm/bbp9981/custom_driver/behavior_aa_scroll_shoulder.c'


def check():
    header = HEADER.read_text(encoding='utf-8')
    assert 'latency <= 4U && timeout > 0U && timeout <= 120U' in header
    assert 'tp_scroll_apple_invert_active' in header
    assert 'zmk_ble_active_profile_conn' in header
    assert 'zmk_ble_active_profile_index' not in header, 'must not bind scroll inversion to a profile slot'
    a320 = A320.read_text(encoding='utf-8')
    assert 'scroll_apple_invert' in a320
    assert 'wheel_y = tp_scroll_negate_saturated(wheel_y)' in a320
    shoulder = SHOULDER.read_text(encoding='utf-8')
    assert 'tp_scroll_apple_invert_active' in shoulder
    print('PASS daily scroll apple static guard: link-parameter classifier, active-connection not slot index; both scroll sources wired')


if __name__ == '__main__':
    check()
