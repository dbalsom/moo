![moo_reading_01](../img/cow_reading_01.png)

# C99 MOO Parser

[`mooreader.h`](mooreader.h) is a single-header C99 parser for [MOO versions 1.0, 1.1, and 1.2](../doc/moo_format_v1.md).
Copy the header into your project and include it directly. It depends only on the C standard library, uses borrowed byte views (`moo_bytes`) without packed structs or host-endian assumptions, and provides optional gzip support via `#define MOO_USE_ZLIB` and `-lz`.

This reader does not support MOO 2.0 files. See [available 2.0 tools](../doc/v2/tools.md).

## Quick start

```c
#include "mooreader.h"
#include <inttypes.h>

int main(int argc, char **argv)
{
    moo_reader reader;
    moo_test test;

    if (argc != 2) {
        return 1;
    }

    if (!moo_open_file(&reader, argv[1])) {
        fprintf(stderr, "%s\n", reader.error);
        return 1;
    }

    while (moo_next(&reader, &test)) {
        printf("#%" PRIu32 " ", test.index);
        fwrite(test.name.data, 1, test.name.size, stdout);
        printf(" (%" PRIu32 " cycles)\n", test.cycle_count);
    }

    if (reader.error) {
        fprintf(stderr, "%s\n", reader.error);
        moo_close(&reader);
        return 1;
    }

    moo_close(&reader);
    return 0;
}
```

### Lifecycle and ownership

- `moo_open_file(&reader, path)` loads the entire file (decompressing `.MOO.gz` when `MOO_USE_ZLIB` is defined) into a single heap buffer owned by `reader`, then parses the header, optional `META`, and optional file-level masks. On failure it frees its buffer and sets `reader.error`.
- `moo_open_memory(&reader, data, size)` borrows an uncompressed buffer without copying. Keep `data` alive and unchanged while reading.
- `moo_next(&reader, &test)` returns `1` for each test, or `0` on EOF (`reader.error == NULL`) or error (`reader.error != NULL`). Reading to EOF validates the declared test count.
- `moo_close(&reader)` frees any owned buffer and resets `reader`. Test views remain valid across calls to `moo_next` while the backing buffer lives. Do not copy a `moo_reader` that owns a file buffer.

`reader.header.major` and `reader.header.minor` identify the file format version. When `reader.has_meta` is non-zero, `reader.meta.major` and `reader.meta.minor` identify the test suite version (for example, a V3 suite can use MOO 1.2).

Unknown chunks are skipped by declared length. Chunks reserved for MOO 2.0 (including descriptor caches and masks) are rejected. `RMSK`, `RG32`, `RM32`, and `EA32` require MOO 1.1 or later; in 1.1 and 1.2, `META.extension` must be `0–7` or `0xFF`, and `EA32.segment` must be `0–5`.

## API overview

All public functions are `static inline` and documented with Doxygen comments in [`mooreader.h`](mooreader.h).

| Group             | Function                                  | Summary                                                                                                   |
| ----------------- | ----------------------------------------- | --------------------------------------------------------------------------------------------------------- |
| Lifecycle         | `moo_open_file(reader, path)`             | Load a `.MOO` (or `.MOO.gz` with `MOO_USE_ZLIB`) file into an owned buffer and parse the preamble.        |
|                   | `moo_open_memory(reader, data, size)`     | Borrow an uncompressed in-memory buffer and parse the preamble.                                           |
|                   | `moo_next(reader, test)`                  | Read the next `TEST` chunk; returns `0` on EOF or sticky error (`reader.error`).                          |
|                   | `moo_close(reader)`                       | Free any owned buffer and zero `reader`. Safe to call multiple times or after failure.                    |
| Registers & masks | `moo_register_count(cpu)`                 | Return register count (`MOO_REG32_COUNT` for `MOO_386EX`, `MOO_REG16_COUNT` otherwise).                   |
|                   | `moo_has_register(regs, reg)`             | Check whether register slot `reg` is present in `regs->present`.                                          |
|                   | `moo_final_register(test, reg)`           | Expected final value of `reg` (`FINA` falling back to `INIT`; 386EX segment registers masked to 16 bits). |
|                   | `moo_register_mask(test, reg)`            | Effective comparison mask (`FINA` mask, then file mask, then full register width).                        |
|                   | `moo_register_matches(test, reg, actual)` | Compare `actual` against `moo_final_register` under `moo_register_mask`.                                  |
| RAM & cycles      | `moo_ram_at(state, index, out)`           | Decode the `index`-th `RAM ` entry from `test.initial` or `test.final`.                                   |
|                   | `moo_cycle_at(test, index, out)`          | Decode the `index`-th bus cycle (translating legacy 1.0/1.1 808x bus status values).                      |
|                   | `moo_bus_name(cpu, bus)`                  | Return the mnemonic string (e.g. `"INTA"`, `"MEMR"`) for a CPU-specific bus status code.                  |
|                   | `moo_t_state_name(cpu, phase)`            | Return the T-state name (`"Ti"`, `"T1"`–`"T4"`, `"Tw"`, or `"Ti"`/`"Ts"`/`"Tc"` on 286).                  |
|                   | `moo_bhe(cpu, cycle)`                     | Read the raw active-low BHE pin level (`0` = asserted, `1` = inactive).                                   |

Core types: `moo_reader` (stream state, header, optional metadata, file masks, `error`), `moo_test` (parsed test and borrowed pointers), `moo_state` (`INIT`/`FINA` snapshot), `moo_cycle` (decoded 15-byte cycle record), `moo_ram_entry` (address/byte pair), and `moo_bytes` (non-NUL-terminated borrowed slice).

## Compare CPU state

`test.initial` and `test.final` expose the registers, RAM, and queue saved in `INIT` and `FINA`. Use `moo_has_register(&test.final.regs, MOO_AX)` to check whether a register was explicitly stored; `moo_final_register(&test, MOO_AX)` falls back to the initial value for unchanged registers. Use `enum moo_reg32` indices for `MOO_386EX`.

`moo_register_mask` selects the per-test mask when present, then the file mask, then the register width. `moo_register_matches` applies that mask to both values:

```c
if (!moo_register_matches(&test, MOO_FLAGS, actual_flags)) {
    fprintf(stderr, "FLAGS mismatch\n");
}
```

For an exception, `test.exception` gives the vector and `test.flags_address` locates the saved flags on the stack. Apply the flags mask to that copy when comparing RAM.

| Data                           | Access                                                                                                                                              |
| ------------------------------ | --------------------------------------------------------------------------------------------------------------------------------------------------- |
| Name, instruction bytes, queue | `test.name`, `test.bytes`, and `test.initial.queue` are `moo_bytes` views (`.data` and `.size`) with no terminating NUL.                            |
| RAM                            | Iterate `0..test.initial.ram_count` with `moo_ram_at(&test.initial, ram_index, &entry)`. Use `test.final` for recorded changes.                     |
| Optional records               | Check `test.has_gmet`, `test.has_exception`, and `test.initial.has_ea` before reading generator metadata, exception info, or the effective address. |
| Hash                           | `test.hash` points to the stored 20-byte SHA-1 identifier (may be `NULL` in MOO 1.0). The reader does not recompute it.                             |

## Read bus cycles

```c
moo_cycle cycle;

for (uint32_t cycle_index = 0; cycle_index < test.cycle_count; ++cycle_index) {
    moo_cycle_at(&test, cycle_index, &cycle);
    printf("%" PRIu32 " %s %s READY=%d\n", cycle_index,
           moo_bus_name(test.cpu, cycle.bus),
           moo_t_state_name(test.cpu, cycle.t_state),
           !!(cycle.pins0 & MOO_READY));
}
```

For 8088, 8086, V20, and V30, `moo_cycle_at` translates legacy MOO 1.0/1.1 bus status values to the MOO 1.2 S2/S1/S0 encoding while preserving upper bits. The 286 and 386 retain their own encodings. `moo_bhe(test.cpu, &cycle)` reads the CPU-appropriate raw electrical BHE pin bit (active-low: `0` = asserted, `1` = inactive).

In MOO 1.2, `cycle.pins0` includes `MOO_INTR`, `MOO_NMI`, and `MOO_BUSY`. These are sampled levels; compare successive cycles to detect an edge. Both `moo_cycle_at` and `moo_ram_at` return `0` for out-of-range indices.

## Example CLI (`mootest.c`)

[`mootest.c`](mootest.c) is a small inspector built on top of `mooreader.h`. Compile it from the repository root with any C99 compiler:

```sh
cc -std=c99 -O2 c/mootest.c -o mootest
./mootest -index=0 crates/moo/tests/test_data/v1_2_8086.MOO
./mootest --summary crates/moo/tests/test_data/00.MOO
```

To read both `.MOO` and `.MOO.gz` files, define `MOO_USE_ZLIB` and link against zlib:

```sh
cc -std=c99 -O2 -DMOO_USE_ZLIB c/mootest.c -o mootest -lz
./mootest -index=573 acid88.MOO.gz
```

With no option, `mootest` prints every test. Options:

- `-index=N` — display the test with zero-based index `N`.
- `-limit=N` — display the first `N` tests.
- `--summary` — read the entire file and report total test and cycle counts.
- `--` — stop option parsing (allows filenames starting with `-`).

## Build and test with CMake

```sh
cmake -S c -B target/c
cmake --build target/c
ctest --test-dir target/c --output-on-failure
```

Add `-DMOO_USE_ZLIB=ON` to the configure command for gzip support. The tests reuse the [shared MOO fixtures](../crates/moo/tests/test_data).
