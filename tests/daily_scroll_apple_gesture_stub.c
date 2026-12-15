/* SPDX-License-Identifier: MIT
 * Frozen test_aa_scroll_gesture_key.c predates the v2.3.7 Apple toggle and
 * includes only the gesture behavior (not trackpad_mode.c). Supply the one
 * new symbol it references; real builds use the trackpad_mode.c definition.
 */
#include <stdbool.h>

bool tp_scroll_apple_toggle_active_host(void) { return false; }
