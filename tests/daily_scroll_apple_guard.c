/* SPDX-License-Identifier: MIT
 * Host contract for the Apple-host scroll-direction heuristic.
 * These are the link-parameter samples documented by the public ZMK OS
 * detection hardware captures: macOS 0/72, iPhone 4/100, Windows 0/200,
 * Android/Linux 30/400. The classifier is a heuristic, not OS identity.
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "trackpad_scroll_lock.h"

int main(void)
{
    assert(tp_scroll_apple_from_link_params(0U, 72U));
    assert(tp_scroll_apple_from_link_params(4U, 100U));
    assert(!tp_scroll_apple_from_link_params(0U, 200U));
    assert(!tp_scroll_apple_from_link_params(30U, 400U));
    assert(!tp_scroll_apple_from_link_params(0U, 0U));
    assert(!tp_scroll_apple_from_link_params(5U, 72U));
    assert(!tp_scroll_apple_from_link_params(4U, 121U));
    /* Host build has no CONFIG_ZMK_BLE: the active-link query must fall back
     * to false, so every existing host oracle keeps the non-Apple direction. */
    assert(!tp_scroll_apple_invert_active());
    puts("PASS daily scroll apple guard: Apple-link samples match; Windows/Android samples do not");
    return 0;
}
