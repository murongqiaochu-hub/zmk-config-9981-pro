#!/usr/bin/env python3
"""Host contract for the nRF52840 BLE late-prepare assertion fix.

Pinned ZMK v0.3.0 uses Zephyr v3.5.0+zmk-fixes. In that tree
`CONFIG_BT_CTLR_ASSERT_OVERHEAD_START` defaults to y, but the symbol lives in
Zephyr's hidden "Advanced features" menu. Setting it to n is silently ignored
unless CONFIG_BT_CTLR_ADVANCED_FEATURES is also y. When it remains y, a late
Radio Event Prepare calls LL_ASSERT_OVERHEAD() -> fatal assert and halts the
MCU. When n, the same path returns -ECANCELED and lll.c turns that into a
graceful skipped radio event.

This test is a software contract only. It does not prove physical BLE,
flash timing, radio scheduling or device behavior.
"""
from pathlib import Path
import json


ROOT = Path(__file__).resolve().parents[1]
CONF = ROOT / 'config/bbp9981.conf'
BASELINE = ROOT / 'tools/daily_baseline/assigned_config.json'


def assigned(text):
    result = {}
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        key, sep, value = line.partition('=')
        assert sep and key.startswith('CONFIG_'), ('bad config line', line)
        assert key not in result, ('duplicate config', key)
        result[key] = value
    return result


def effective_assert(conf):
    """Model the pinned ZMK Kconfig visibility rule for this one symbol."""
    if conf.get('CONFIG_BT_CTLR_ADVANCED_FEATURES') != 'y':
        # Hidden menu: the controller Kconfig default y wins; an explicit n
        # written without ADVANCED_FEATURES is discarded.
        return 'y'
    return conf.get('CONFIG_BT_CTLR_ASSERT_OVERHEAD_START', 'y')


def late_prepare(would_be_late, assert_enabled):
    """Model lll_peripheral.c / lll.c for a late prepare callback."""
    if not would_be_late:
        return 'ok'
    if assert_enabled:
        return 'fatal_assert'
    # LL_ASSERT_OVERHEAD() compiles to ARG_UNUSED; lll.c converts -ECANCELED to 0.
    return 'skipped_event'


def check():
    conf = assigned(CONF.read_text(encoding='utf-8'))
    assert conf.get('CONFIG_BT_CTLR_ADVANCED_FEATURES') == 'y', 'advanced features must expose the assertion switch'
    assert conf.get('CONFIG_BT_CTLR_ASSERT_OVERHEAD_START') == 'n', 'late prepare must not assert'
    assert conf.get('CONFIG_SOC_FLASH_NRF_PARTIAL_ERASE') == 'y', 'NVS page erase must be sliced for BLE radio'

    # Prove the checked-in daily baseline actually had the vulnerable value.
    baseline = json.loads(BASELINE.read_text(encoding='utf-8'))
    assert baseline.get('CONFIG_BT_CTLR_ASSERT_OVERHEAD_START') == 'y', 'baseline fixture no longer documents the bug'
    assert 'CONFIG_SOC_FLASH_NRF_PARTIAL_ERASE' not in baseline, 'baseline unexpectedly enabled partial erase'
    assert 'CONFIG_BT_CTLR_ADVANCED_FEATURES' not in baseline, 'baseline unexpectedly exposed advanced features'

    # Counterfactuals: old baseline aborts on a late prepare; fixed config skips.
    assert effective_assert(baseline) == 'y'
    assert late_prepare(True, effective_assert(baseline) == 'y') == 'fatal_assert'
    assert effective_assert(conf) == 'n'
    assert late_prepare(True, effective_assert(conf) == 'y') == 'skipped_event'
    assert late_prepare(False, True) == 'ok'
    print('PASS daily BLE overhead guard: baseline assert=y -> fatal; v2.3.5 advanced+y + assert=n -> skipped; partial erase=y')


if __name__ == '__main__':
    check()
