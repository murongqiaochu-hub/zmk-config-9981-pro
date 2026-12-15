/* SPDX-License-Identifier: MIT
 * Host contract for the learned Apple-host scroll-direction set.
 * v2.3.6's link-parameter guess did not match the user's Mac/iPad in
 * practice (reported 2026-12-15), so v2.3.7 uses an explicit per-host toggle
 * keyed by Bluetooth identity-address fingerprint (never by slot index).
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "trackpad_scroll_lock.h"

int main(void)
{
    const uint8_t a[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    const uint8_t b[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x07};
    assert(tp_scroll_apple_addr_fingerprint(a, 0U) ==
           tp_scroll_apple_addr_fingerprint(a, 0U));
    assert(tp_scroll_apple_addr_fingerprint(a, 0U) !=
           tp_scroll_apple_addr_fingerprint(b, 0U));
    assert(tp_scroll_apple_addr_fingerprint(a, 0U) !=
           tp_scroll_apple_addr_fingerprint(a, 1U));
    assert(TP_SCROLL_APPLE_TOGGLE_POSITION == 20U);
    puts("PASS daily scroll apple host guard: identity fingerprint stable/distinct, UPPER-F toggle position 20");
    return 0;
}
