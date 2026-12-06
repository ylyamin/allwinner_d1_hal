# Contributing

## Code style
- C only, no libc: standard headers from `src/libc/include`
- Builds with `-Wall` and no warnings
- Register maps only in `src/awh_f133`
- File header `/* File: name.c */`, include guard `NAME_H_`
- `#include "..."` for project headers, `#include <...>` only for libc headers
- Tabs for indentation, short comments

## Driver template
Example: [dmac.c](src/awh_lib/dmac.c), [twi.c](src/awh_lib/twi.c), [timer.c](src/awh_lib/timer.c)
1. One peripheral per file `name.c` / `name.h`, API `name_verb()`. With several instances the first argument is the instance from `device.h`: `uart_init(UART0, 115200)`, `twi_read_reg(TWI0, ...)`
2. `name_init()` does everything: clock gate and reset through `ccu_xxx_enable()`, pins, registers. Callers never touch CCU or GPIO for a driver
3. Registers only through `device.h` structs: no raw addresses, no private struct copies
4. Named bits: `#define CNTR_M_STA BV(5)` in the `.c` file, no bare numbers
5. Return `0` on success, `-1` on error. Every wait loop has a timeout
6. Polling first, then interrupts with `irq_assign()`, then DMA with `dmac`
7. Header: `// SPDX-License-Identifier: GPL-3.0-or-later`, `File:`, `Author:`, one line what it is
