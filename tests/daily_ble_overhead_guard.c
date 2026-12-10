/* SPDX-License-Identifier: MIT
 * Host-side model of Zephyr v3.5 lll_peripheral.c late-prepare handling.
 *
 * This is intentionally small and has no Zephyr dependency. It does not
 * replace a real nRF radio test; it locks the two observable outcomes:
 *   - assertion enabled: late prepare is a fatal assert;
 *   - assertion disabled: late prepare becomes a skipped event (lll.c maps
 *     -ECANCELED to 0), never a fatal assert.
 */
#include <assert.h>
#include <stdio.h>

static int fatal_asserts;

static int late_prepare(int would_be_late, int assert_overhead_start)
{
    if (!would_be_late) {
        return 0;
    }
    if (assert_overhead_start) {
        /* LL_ASSERT_OVERHEAD() -> LL_ASSERT_MSG(false, ...) */
        ++fatal_asserts;
        return -1; /* firmware halted */
    }
    /* LL_ASSERT_OVERHEAD() is ARG_UNUSED; lll.c maps -ECANCELED to 0. */
    return 0;
}

int main(void)
{
    assert(late_prepare(1, 1) == -1);
    assert(fatal_asserts == 1);
    assert(late_prepare(1, 0) == 0);
    assert(fatal_asserts == 1);
    assert(late_prepare(0, 1) == 0);
    assert(fatal_asserts == 1);
    puts("PASS daily BLE overhead host model: assert=y halts late prepare; assert=n skips without fatal");
    return 0;
}
