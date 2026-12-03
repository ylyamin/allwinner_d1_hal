#pragma once

/* Failed assert -> illegal instruction -> trap handler */
#define assert(expr) ((expr) ? (void)0 : __builtin_trap())
