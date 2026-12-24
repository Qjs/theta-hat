#pragma once

#include "q_util.h"

/* Helpers that do refits of a bootstrap in the background. In the browser they are web workers, which
 * need no shared memory. The desktop app has none: its refits are done between frames. */

/* Send a job, from pe_session_boot_share, with the bootstrap's number. False: there are no helpers. */
bool pe_helpers_start(const u8 *job, size_t len, int id);
/* Whatever they are doing is no longer wanted. */
void pe_helpers_stop(void);

/* Given by the app; see the functions of the session with the same names. */
int pe_app_boot_claim(int id, int most, int *from);
bool pe_app_boot_put(int id, int from, int n, const f64 *results, size_t len);
void pe_app_boot_alone(void);
