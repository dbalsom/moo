/*
MIT License

Copyright (c) 2025-2027 Daniel Balsom

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#ifndef MOO_READER_C_H
#define MOO_READER_C_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Define MOO_USE_ZLIB before including to enable gzip files. */
#ifdef MOO_USE_ZLIB
#include <zlib.h>
#endif

/**
 * @brief CPU model identifiers matching the `MOO ` header ID and `META.cpu_type` (0-8).
 */
typedef enum {
    MOO_8088,  /**< Intel 8088 (`"8088"`, or legacy `"88  "`). */
    MOO_8086,  /**< Intel 8086 (`"8086"`). */
    MOO_V20,   /**< NEC V20 (`"V20 "`). */
    MOO_V30,   /**< NEC V30 (`"V30 "`). */
    MOO_80188, /**< Intel 80188 (`"188 "`). */
    MOO_80186, /**< Intel 80186 (`"186 "`). */
    MOO_C286,  /**< Harris 80C286 (`"C286"`). */
    MOO_386EX, /**< Intel 386 (`"386E"`). */
    MOO_80286  /**< Intel 80286 (`"286 "`). */
} moo_cpu;

/**
 * @brief Register indices for 16-bit `REGS` and `RMSK` chunks.
 */
enum moo_reg16 {
    MOO_AX,
    MOO_BX,
    MOO_CX,
    MOO_DX,
    MOO_CS,
    MOO_SS,
    MOO_DS,
    MOO_ES,
    MOO_SP,
    MOO_BP,
    MOO_SI,
    MOO_DI,
    MOO_IP,
    MOO_FLAGS,
    MOO_REG16_COUNT /**< Number of registers in the 16-bit register file (14). */
};

/**
 * @brief Register indices for 32-bit 386 `RG32` and `RM32` chunks.
 *
 * @note Segment registers (`MOO_CS32` through `MOO_SS32`) are 16 bits wide;
 *       their upper 16 bits are ignored during comparison.
 */
enum moo_reg32 {
    MOO_CR0,
    MOO_CR3,
    MOO_EAX,
    MOO_EBX,
    MOO_ECX,
    MOO_EDX,
    MOO_ESI,
    MOO_EDI,
    MOO_EBP,
    MOO_ESP,
    MOO_CS32,
    MOO_DS32,
    MOO_ES32,
    MOO_FS32,
    MOO_GS32,
    MOO_SS32,
    MOO_EIP,
    MOO_EFLAGS,
    MOO_DR6,
    MOO_DR7,
    MOO_REG32_COUNT /**< Number of registers in the 32-bit register file (20). */
};

/**
 * @brief Bitmasks for `moo_cycle.pins0`.
 *
 * @note `MOO_INTR`, `MOO_NMI`, and `MOO_BUSY` were added in MOO 1.2 and are reserved
 *       in MOO 1.0/1.1. They store sampled pin levels; compare successive cycles to detect edges.
 */
enum moo_pin {
    MOO_ALE = 1,   /**< Address Latch Enable (synthesized from inverted ADS# on the 386). */
    MOO_BHE = 2,   /**< Bus High Enable (active-low; prefer moo_bhe() for 8086/V30). */
    MOO_READY = 4, /**< READY pin level. */
    MOO_LOCK = 8,  /**< LOCK pin level. */
    MOO_INTR = 16, /**< Sampled active-high INTR level (MOO 1.2+). */
    MOO_NMI = 32,  /**< Sampled active-high NMI level (MOO 1.2+). */
    MOO_BUSY = 64  /**< Sampled BUSY level for WAIT tests (MOO 1.2+). */
};

/**
 * @brief Bus status codes (S2/S1/S0) for 8088, 8086, V20, V30, 80188, and 80186 in MOO 1.2.
 *
 * For MOO 1.0/1.1 808x files, moo_cycle_at() translates legacy wire values into this encoding.
 */
enum moo_bus_808x {
    MOO_INTA, /**< Interrupt acknowledge (`000`). */
    MOO_IOR,  /**< I/O read (`001`). */
    MOO_IOW,  /**< I/O write (`010`). */
    MOO_HALT, /**< Halt (`011`). */
    MOO_CODE, /**< Code fetch (`100`). */
    MOO_MEMR, /**< Memory read (`101`). */
    MOO_MEMW, /**< Memory write (`110`). */
    MOO_PASV  /**< Passive / idle (`111`). */
};

/**
 * @brief Bus cycle T-state phase values for 808x/8018x CPUs.
 *
 * On 80286/C286, values 0-2 correspond to `Ti`, `Ts`, and `Tc`.
 * On the 386, only values 0-2 (`Ti`, `T1`, `T2`) are used.
 */
enum moo_phase_808x {
    MOO_TI, /**< Idle state. */
    MOO_T1, /**< First cycle phase (`Ts` on 286). */
    MOO_T2, /**< Second cycle phase (`Tc` on 286). */
    MOO_T3, /**< Third cycle phase (808x/8018x only). */
    MOO_T4, /**< Fourth cycle phase (808x/8018x only). */
    MOO_TW  /**< Wait state (808x/8018x only). */
};

/**
 * @brief Instruction prefetch queue operation status (QS1:QS0) for 808x CPUs.
 */
enum moo_queue_op {
    MOO_Q_NONE,      /**< No queue operation. */
    MOO_Q_FIRST,     /**< First byte of an instruction read from queue. */
    MOO_Q_FLUSH,     /**< Queue emptied (flushed). */
    MOO_Q_SUBSEQUENT /**< Subsequent byte read from queue. */
};

/**
 * @brief Fixed wire record sizes in bytes.
 */
enum {
    MOO_CYCLE_SIZE = 15, /**< Size of one serialized `CYCL` record. */
    MOO_RAM_SIZE = 5,    /**< Size of one serialized `RAM ` entry (`uint32` address + `uint8` value). */
    MOO_HASH_SIZE = 20   /**< Size of a SHA-1 `HASH` payload. */
};

/**
 * @brief Borrowed byte slice pointing into the reader's backing buffer.
 *
 * @note Views returned by the parser are not NUL-terminated.
 */
typedef struct {
    const uint8_t *data; /**< Pointer to the first byte, or NULL when absent. */
    size_t size;         /**< Number of valid bytes starting at @c data. */
} moo_bytes;

/**
 * @brief Parsed `MOO ` file header.
 */
typedef struct {
    uint8_t major;       /**< Wire format major version (always 1). */
    uint8_t minor;       /**< Wire format minor version (0, 1, or 2). */
    uint32_t test_count; /**< Declared number of `TEST` chunks in the file. */
    char cpu_id[5];      /**< Space-padded 4-byte ASCII CPU ID with NUL terminator. */
    moo_cpu cpu;         /**< Decoded CPU model corresponding to @c cpu_id. */
} moo_header;

/**
 * @brief Parsed optional `META` test-suite metadata chunk.
 */
typedef struct {
    uint8_t major;      /**< Test suite major version (may differ from file format version). */
    uint8_t minor;      /**< Test suite minor version. */
    uint8_t cpu_type;   /**< Numeric CPU model (matches `moo_cpu` values 0-8). */
    uint32_t opcode;    /**< Raw opcode being tested, or `0xFFFFFFFF` if mixed. */
    char mnemonic[9];   /**< Space-padded 8-byte ASCII instruction mnemonic with NUL terminator. */
    uint32_t test_count;/**< Metadata test count (expected to match `moo_header.test_count`). */
    uint64_t file_seed; /**< Base generator seed for the file. */
    uint8_t cpu_mode;   /**< CPU mode (0 = real, 1 = protected, 2 = V8086, 3 = unreal). */
    uint8_t extension;  /**< ModR/M group extension 0-7, or `0xFF` if none (0xFF in MOO 1.0). */
} moo_metadata;

/**
 * @brief Sparse register value or comparison mask set.
 *
 * Indexed by `enum moo_reg16` on 16-bit CPUs or `enum moo_reg32` on the 386.
 */
typedef struct {
    uint32_t present;               /**< Bitmask indicating which slots in @c value are populated. */
    uint32_t value[MOO_REG32_COUNT];/**< Register values or mask bits indexed by register ID. */
} moo_registers;

/**
 * @brief Parsed optional `EA32` calculated effective address record.
 */
typedef struct {
    uint8_t segment;   /**< Segment register enum (0=CS, 1=SS, 2=DS, 3=ES, 4=FS, 5=GS). */
    uint16_t selector; /**< Segment selector value. */
    uint32_t base;     /**< Segment base address. */
    uint32_t limit;    /**< Segment limit. */
    uint32_t offset;   /**< Calculated offset/index. */
    uint32_t linear;   /**< Calculated linear address. */
    uint32_t physical; /**< Calculated physical address. */
} moo_effective_address;

/**
 * @brief Decoded `RAM ` memory entry returned by moo_ram_at().
 */
typedef struct {
    uint32_t address; /**< Linear/physical memory address of the byte. */
    uint8_t value;    /**< Byte value stored at @c address. */
} moo_ram_entry;

/**
 * @brief CPU state snapshot from an `INIT` or `FINA` chunk.
 */
typedef struct {
    moo_registers regs;       /**< Stored registers (`INIT` holds baseline; `FINA` holds deltas). */
    moo_registers masks;      /**< Per-test register masks (`FINA` only). */
    uint32_t ram_count;       /**< Number of serialized RAM entries accessible via moo_ram_at(). */
    const uint8_t *ram;       /**< Borrowed raw `RAM ` entry bytes (stride `MOO_RAM_SIZE`). */
    moo_bytes queue;          /**< Optional instruction queue contents (`data` is NULL if absent). */
    int has_ea;               /**< Non-zero when @c ea is populated from an `EA32` chunk. */
    moo_effective_address ea; /**< Effective address information, valid when @c has_ea is non-zero. */
} moo_state;

/**
 * @brief Decoded bus cycle record returned by moo_cycle_at().
 */
typedef struct {
    uint8_t pins0;      /**< Primary pin bitfield (see `enum moo_pin`). */
    uint8_t pins1;      /**< Secondary pin bitfield (bit 0 holds BHE on 8086/V30). */
    uint32_t address;   /**< Address bus / latch value. */
    uint16_t data;      /**< Data bus value (low 8 bits on 8-bit buses). */
    uint8_t segment;    /**< Segment status enum (808x only: 0=ES, 1=SS, 2=CS/none, 3=DS, 4=invalid). */
    uint8_t memory;     /**< Memory status bitfield (bit 0=write, 1=advanced write, 2=read). */
    uint8_t io;         /**< I/O status bitfield (bit 0=write, 1=advanced write, 2=read). */
    uint8_t bus;        /**< CPU-specific bus status (translated to MOO 1.2 encoding on 808x). */
    uint8_t t_state;    /**< Raw T-state phase (pass to moo_t_state_name()). */
    uint8_t queue_op;   /**< Queue operation status (see `enum moo_queue_op`). */
    uint8_t queue_byte; /**< Byte read from the instruction queue, if applicable. */
} moo_cycle;

/**
 * @brief Parsed `TEST` case holding state snapshots, metadata, and borrowed views.
 */
typedef struct {
    uint32_t index;         /**< Zero-based test index stored in the `TEST` chunk. */
    moo_bytes name;         /**< Test name bytes (not NUL-terminated). */
    moo_bytes bytes;        /**< Raw instruction bytes (not NUL-terminated). */
    moo_state initial;      /**< Initial CPU state (`INIT`). */
    moo_state final;        /**< Final CPU state (`FINA`). */
    moo_registers masks;    /**< Effective register masks (file defaults overridden by `FINA`). */
    int has_gmet;           /**< Non-zero when generator metadata (`GMET`) is present. */
    uint64_t seed;          /**< Per-test generator seed, valid when @c has_gmet is non-zero. */
    uint16_t gen_count;     /**< Generation attempt count, valid when @c has_gmet is non-zero. */
    int has_exception;      /**< Non-zero when exception info (`EXCP`) is present. */
    uint8_t exception;      /**< Exception/interrupt vector, valid when @c has_exception is non-zero. */
    uint32_t flags_address; /**< Address of saved flags on the stack (mask with FLAGS mask when comparing). */
    const uint8_t *hash;    /**< Borrowed 20-byte SHA-1 identifier; may be NULL in MOO 1.0. */
    uint32_t cycle_count;   /**< Number of bus cycles accessible via moo_cycle_at(). */
    const uint8_t *cycles;  /**< Borrowed raw `CYCL` record bytes (stride `MOO_CYCLE_SIZE`). */
    moo_cpu cpu;            /**< CPU model copied from the file header. */
    uint8_t minor;          /**< MOO format minor version copied from the file header. */
} moo_test;

/**
 * @brief MOO 1.0-1.2 file/memory stream reader state.
 *
 * Open with moo_open_file() or moo_open_memory(), iterate tests with moo_next(),
 * and release resources with moo_close().
 */
typedef struct {
    moo_header header;   /**< Parsed `MOO ` file header. */
    int has_meta;        /**< Non-zero when @c meta is populated from a `META` chunk. */
    moo_metadata meta;   /**< File-level suite metadata, valid when @c has_meta is non-zero. */
    moo_registers masks; /**< File-level default register comparison masks. */
    uint32_t tests_read; /**< Count of `TEST` chunks returned by moo_next() so far. */
    const char *error;   /**< Static sticky error message, or NULL if no error occurred. */
    moo_bytes rest;      /**< Internal unread remainder of the backing buffer. */
    uint8_t *owned;      /**< Internal heap buffer owned by moo_open_file(), or NULL when borrowing. */
} moo_reader;

/* The caller checks the containing record before any fixed-width reads. */
static inline uint16_t moo_u16(const uint8_t *data)
{
    return (uint16_t)(data[0] | ((uint16_t)data[1] << 8));
}

static inline uint32_t moo_u32(const uint8_t *data)
{
    return moo_u16(data) | ((uint32_t)moo_u16(data + 2) << 16);
}

static inline uint64_t moo_u64(const uint8_t *data)
{
    return moo_u32(data) | ((uint64_t)moo_u32(data + 4) << 32);
}

static inline int moo_is_808x(moo_cpu cpu)
{
    return cpu == MOO_8088 || cpu == MOO_8086 || cpu == MOO_V20 || cpu == MOO_V30;
}

/**
 * @brief Return the mnemonic name for a CPU-specific bus status code.
 *
 * Uses `bus & 7` for 808x, 8018x, and 386 CPUs, and `bus & 15` for 80286/C286 CPUs.
 *
 * @param cpu CPU model identifying the bus status encoding.
 * @param bus Raw bus status byte (for MOO 1.0/1.1 808x files, use the translated value
 *            returned by moo_cycle_at()).
 * @return Static NUL-terminated mnemonic (e.g. `"INTA"`, `"MEMR"`), or `"?"` if @p cpu is unknown.
 */
static inline const char *moo_bus_name(moo_cpu cpu, uint8_t bus)
{
    static const char *const x86[] = {"INTA","IOR","IOW","HALT","CODE","MEMR","MEMW","PASV"};
    static const char *const x286[] = {"INTA","PASV","PASV","PASV","HALT","MEMR","MEMW","PASV",
                                      "PASV","IOR","IOW","PASV","PASV","CODE","PASV","PASV"};
    static const char *const x386[] = {"INTA","PASV","IOR","IOW","CODE","HALT","MEMR","MEMW"};

    if (moo_is_808x(cpu) || cpu == MOO_80188 || cpu == MOO_80186) {
        return x86[bus & 7u];
    }

    if (cpu == MOO_80286 || cpu == MOO_C286) {
        return x286[bus & 15u];
    }

    if (cpu == MOO_386EX) {
        return x386[bus & 7u];
    }

    return "?";
}

/**
 * @brief Return the display name for a cycle T-state phase.
 *
 * Inspects the lower 3 bits of @p phase. The 80286 and C286 report `"Ti"`, `"Ts"`, or `"Tc"`.
 * The 386 reports `"Ti"`, `"T1"`, or `"T2"`. The 808x and 8018x report `"Ti"`, `"T1"`..`"T4"`,
 * or `"Tw"`.
 *
 * @param cpu CPU model identifying the T-state naming convention.
 * @param phase Raw T-state byte from a cycle record.
 * @return Static NUL-terminated T-state name, or `"?"` if the phase is invalid for @p cpu.
 */
static inline const char *moo_t_state_name(moo_cpu cpu, uint8_t phase)
{
    static const char *const states[] = {"Ti","T1","T2","T3","T4","Tw"};
    static const char *const x286[] = {"Ti","Ts","Tc"};

    phase &= 7u;

    if (cpu == MOO_80286 || cpu == MOO_C286) {
        return phase < 3 ? x286[phase] : "?";
    }

    if (cpu == MOO_386EX && phase >= 3) {
        return "?";
    }

    return phase < 6 ? states[phase] : "?";
}

/**
 * @brief Decode a RAM entry from a CPU state snapshot.
 *
 * @param state State containing the RAM record (`test.initial` or `test.final`).
 * @param ram_index Zero-based entry index.
 * @param[out] out Receives the decoded address and byte value when successful.
 * @return 1 on success, or 0 if @p ram_index is out of range (`ram_index >= state->ram_count`).
 */
static inline int moo_ram_at(const moo_state *state, uint32_t ram_index, moo_ram_entry *out)
{
    const uint8_t *entry_data;

    if (ram_index >= state->ram_count) {
        return 0;
    }

    entry_data = state->ram + (size_t)ram_index * MOO_RAM_SIZE;
    out->address = moo_u32(entry_data);
    out->value = entry_data[4];
    return 1;
}

/**
 * @brief Decode a bus cycle record from a test.
 *
 * For MOO 1.0 and 1.1 files targeting 8088, 8086, V20, or V30, the lower 3 bits of
 * `out->bus` are translated from the legacy encoding to the MOO 1.2 S2/S1/S0 encoding
 * while preserving any upper bits.
 *
 * @param test Test containing the `CYCL` records.
 * @param cycle_index Zero-based cycle index.
 * @param[out] out Receives the decoded cycle fields when successful.
 * @return 1 on success, or 0 if @p cycle_index is out of range (`cycle_index >= test->cycle_count`).
 */
static inline int moo_cycle_at(const moo_test *test, uint32_t cycle_index, moo_cycle *out)
{
    static const uint8_t legacy[] = {0,1,2,5,6,3,4,7};
    const uint8_t *cycle_data;

    if (cycle_index >= test->cycle_count) {
        return 0;
    }

    cycle_data = test->cycles + (size_t)cycle_index * MOO_CYCLE_SIZE;
    out->pins0 = cycle_data[0];
    out->address = moo_u32(cycle_data + 1);
    out->segment = cycle_data[5];
    out->memory = cycle_data[6];
    out->io = cycle_data[7];
    out->pins1 = cycle_data[8];
    out->data = moo_u16(cycle_data + 9);
    out->bus = cycle_data[11];

    if (test->minor < 2 && moo_is_808x(test->cpu)) {
        out->bus = (uint8_t)((out->bus & ~7u) | legacy[out->bus & 7u]);
    }

    out->t_state = cycle_data[12];
    out->queue_op = cycle_data[13];
    out->queue_byte = cycle_data[14];
    return 1;
}

/**
 * @brief Read the sampled BHE pin level for a cycle.
 *
 * Selects `cycle->pins1` bit 0 on 8086 and V30, and `MOO_BHE` in `cycle->pins0` on all
 * other CPUs.
 *
 * @param cpu CPU model identifying where the BHE pin is stored.
 * @param cycle Decoded bus cycle.
 * @return Raw electrical BHE pin bit (active-low: 0 = asserted, 1 = inactive).
 */
static inline int moo_bhe(moo_cpu cpu, const moo_cycle *cycle)
{
    if (cpu == MOO_8086 || cpu == MOO_V30) {
        return cycle->pins1 & 1;
    }

    return (cycle->pins0 & MOO_BHE) != 0;
}

/**
 * @brief Return the number of architectural registers in the register file for @p cpu.
 *
 * @param cpu CPU model.
 * @return `MOO_REG32_COUNT` for the 386, or `MOO_REG16_COUNT` otherwise.
 */
static inline unsigned moo_register_count(moo_cpu cpu)
{
    return cpu == MOO_386EX ? (unsigned)MOO_REG32_COUNT : (unsigned)MOO_REG16_COUNT;
}

/**
 * @brief Check whether a register slot is marked present in @p regs.
 *
 * @param regs Register or mask set.
 * @param register_index Register index (`enum moo_reg16` or `enum moo_reg32`).
 * @return 1 if @p register_index is in range and its presence bit is set, or 0 otherwise.
 */
static inline int moo_has_register(const moo_registers *regs, unsigned register_index)
{
    return register_index < MOO_REG32_COUNT && (regs->present & (UINT32_C(1) << register_index)) != 0;
}

/**
 * @brief Return the expected final value of a register for @p test.
 *
 * Uses `test->final.regs` when present, otherwise falls back to `test->initial.regs`.
 * On the 386, segment registers (`MOO_CS32` through `MOO_SS32`) are masked to 16 bits.
 *
 * @param test Test whose initial and final states are queried.
 * @param register_index Register index (`enum moo_reg16` or `enum moo_reg32`).
 * @return Expected final register value, or 0 if @p register_index is out of range for `test->cpu`.
 */
static inline uint32_t moo_final_register(const moo_test *test, unsigned register_index)
{
    uint32_t value;

    if (register_index >= moo_register_count(test->cpu)) {
        return 0;
    }

    value = moo_has_register(&test->final.regs, register_index)
        ? test->final.regs.value[register_index] : test->initial.regs.value[register_index];

    if (test->cpu == MOO_386EX && register_index >= MOO_CS32 && register_index <= MOO_SS32) {
        return value & UINT16_MAX;
    }

    return value;
}

/**
 * @brief Return the effective comparison mask for a register in @p test.
 *
 * Prefers the per-test `FINA` mask when present, then the file-level mask, and otherwise
 * returns the full register width (16 bits for 16-bit CPUs and 386 segment registers,
 * 32 bits for all other 386 registers).
 *
 * @param test Test providing merged file/per-test masks and CPU type.
 * @param register_index Register index (`enum moo_reg16` or `enum moo_reg32`).
 * @return Comparison bitmask (1 = compare bit, 0 = ignore bit), or 0 if @p register_index is out of range.
 */
static inline uint32_t moo_register_mask(const moo_test *test, unsigned register_index)
{
    uint32_t width;

    if (register_index >= moo_register_count(test->cpu)) {
        return 0;
    }

    width = test->cpu == MOO_386EX && (register_index < MOO_CS32 || register_index > MOO_SS32)
        ? UINT32_MAX : UINT16_MAX;
    return moo_has_register(&test->masks, register_index) ? test->masks.value[register_index] & width : width;
}

/**
 * @brief Compare an observed register value against the expected final value under its mask.
 *
 * Applies moo_register_mask() to both @p actual and moo_final_register().
 *
 * @param test Test containing expected state and comparison masks.
 * @param register_index Register index (`enum moo_reg16` or `enum moo_reg32`).
 * @param actual Observed register value to verify.
 * @return 1 if @p register_index is valid, stored in `INIT` or `FINA`, and matches under its mask; 0 otherwise.
 */
static inline int moo_register_matches(const moo_test *test, unsigned register_index, uint32_t actual)
{
    return register_index < moo_register_count(test->cpu) &&
        (moo_has_register(&test->initial.regs, register_index) ||
         moo_has_register(&test->final.regs, register_index)) &&
        ((moo_final_register(test, register_index) ^ actual) & moo_register_mask(test, register_index)) == 0;
}

/* All subreaders work on a slice bounded by its parent chunk. */
typedef struct {
    char tag[5];
    moo_bytes payload;
} moo_chunk;

static inline int moo_fail(moo_reader *reader, const char *message)
{
    reader->error = message;
    return 0;
}

static inline int moo_chunk_next(moo_reader *reader, moo_bytes *input, moo_chunk *chunk)
{
    uint32_t length;

    if (input->size < 8) {
        return moo_fail(reader, "truncated chunk header");
    }

    length = moo_u32(input->data + 4);

    if (length > input->size - 8) {
        return moo_fail(reader, "chunk extends beyond its parent");
    }

    memcpy(chunk->tag, input->data, 4);
    chunk->tag[4] = 0;
    chunk->payload.data = input->data + 8;
    chunk->payload.size = length;
    input->data = chunk->payload.data + length;
    input->size -= (size_t)length + 8;
    return 1;
}

static inline int moo_is(const moo_chunk *chunk, const char *tag)
{
    return memcmp(chunk->tag, tag, 4) == 0;
}

/* Only unhandled tags need this check. Unknown extensions can still be skipped. */
static inline int moo_skip_extension(moo_reader *reader, const moo_chunk *chunk)
{
    static const char v2_tags[][5] = {
        "ELEC", "CPUS", "RG16", "RM16", "DC16", "DC32", "DM16", "DM32",
        "FR16", "FR32", "CYC2", "CAPT", "SM32", "TXID", "THSH", "DESC", "LIST", "JSON"
    };
    size_t tag_index;

    for (tag_index = 0; tag_index < sizeof(v2_tags) / sizeof(v2_tags[0]); ++tag_index) {
        if (moo_is(chunk, v2_tags[tag_index])) {
            return moo_fail(reader, "chunk requires MOO 2.0");
        }
    }

    return 1;
}

static inline int moo_counted(moo_reader *reader, moo_bytes payload, size_t stride,
                              const uint8_t **data, uint32_t *count)
{
    if (*data) {
        return moo_fail(reader, "duplicate counted record");
    }

    if (payload.size < 4) {
        return moo_fail(reader, "missing array count");
    }

    *count = moo_u32(payload.data);

    if (*count > (payload.size - 4) / stride) {
        return moo_fail(reader, "array exceeds chunk size");
    }

    *data = payload.data + 4;
    return 1;
}

static inline int moo_string(moo_reader *reader, moo_bytes payload, moo_bytes *value)
{
    uint32_t count;

    if (!moo_counted(reader, payload, 1, &value->data, &count)) {
        return 0;
    }

    value->size = count;
    return 1;
}

static inline int moo_read_regs(moo_reader *reader, const moo_chunk *chunk, moo_registers *regs)
{
    int wide = moo_is(chunk, "RG32") || moo_is(chunk, "RM32");
    size_t width = wide ? 4 : 2;
    moo_bytes payload = chunk->payload;
    unsigned register_index, register_count = moo_register_count(reader->header.cpu);

    if (wide && !reader->header.minor) {
        return moo_fail(reader, "32-bit registers require MOO 1.1 or later");
    }

    if (!reader->header.minor && moo_is(chunk, "RMSK")) {
        return moo_fail(reader, "RMSK requires MOO 1.1 or later");
    }

    if (wide != (reader->header.cpu == MOO_386EX)) {
        return moo_fail(reader, "wrong register width for CPU");
    }

    if (payload.size < width) {
        return moo_fail(reader, "missing register bitmap");
    }

    regs->present = wide ? moo_u32(payload.data) : moo_u16(payload.data);

    if (regs->present >> register_count) {
        return moo_fail(reader, "invalid register bitmap");
    }

    payload.data += width;
    payload.size -= width;

    for (register_index = 0; register_index < register_count; ++register_index) {
        if (!moo_has_register(regs, register_index)) {
            continue;
        }

        if (payload.size < width) {
            return moo_fail(reader, "truncated register data");
        }

        regs->value[register_index] = wide ? moo_u32(payload.data) : moo_u16(payload.data);
        payload.data += width;
        payload.size -= width;
    }

    return 1;
}

static inline int moo_read_state(moo_reader *reader, moo_bytes state_data, moo_state *state, int is_final)
{
    int regs_seen = 0, masks_seen = 0;

    while (state_data.size) {
        moo_chunk chunk;

        if (!moo_chunk_next(reader, &state_data, &chunk)) {
            return 0;
        }

        if (moo_is(&chunk, "REGS") || moo_is(&chunk, "RG32")) {
            if (regs_seen) {
                return moo_fail(reader, "duplicate register state");
            }

            if (!moo_read_regs(reader, &chunk, &state->regs)) {
                return 0;
            }

            regs_seen = 1;
        } else if (moo_is(&chunk, "RMSK") || moo_is(&chunk, "RM32")) {
            if (!is_final) {
                return moo_fail(reader, "register masks are only valid in FINA");
            }

            if (masks_seen) {
                return moo_fail(reader, "duplicate register masks");
            }

            if (!moo_read_regs(reader, &chunk, &state->masks)) {
                return 0;
            }

            masks_seen = 1;
        } else if (moo_is(&chunk, "RAM ")) {
            if (!moo_counted(reader, chunk.payload, MOO_RAM_SIZE, &state->ram, &state->ram_count)) {
                return 0;
            }
        } else if (moo_is(&chunk, "QUEU")) {
            if (!moo_string(reader, chunk.payload, &state->queue)) {
                return 0;
            }
        } else if (moo_is(&chunk, "EA32")) {
            const uint8_t *ea_data = chunk.payload.data;

            if (!reader->header.minor) {
                return moo_fail(reader, "EA32 requires MOO 1.1 or later");
            }

            if (state->has_ea || chunk.payload.size < 23) {
                return moo_fail(reader, "invalid EA32");
            }

            if (ea_data[0] > 5) {
                return moo_fail(reader, "invalid EA32 segment");
            }

            state->has_ea = 1;
            state->ea.segment = ea_data[0];
            state->ea.selector = moo_u16(ea_data + 1);
            state->ea.base = moo_u32(ea_data + 3);
            state->ea.limit = moo_u32(ea_data + 7);
            state->ea.offset = moo_u32(ea_data + 11);
            state->ea.linear = moo_u32(ea_data + 15);
            state->ea.physical = moo_u32(ea_data + 19);
        } else if (!moo_skip_extension(reader, &chunk)) {
            return 0;
        }
    }

    if (!regs_seen) {
        return moo_fail(reader, "missing register state");
    }

    if (!state->ram) {
        return moo_fail(reader, "missing RAM state");
    }

    return 1;
}

static inline int moo_read_test(moo_reader *reader, moo_bytes test_data, moo_test *test)
{
    int have_initial = 0, have_final = 0;
    unsigned register_index;

    if (test_data.size < 4) {
        return moo_fail(reader, "missing test index");
    }

    memset(test, 0, sizeof(*test));
    test->index = moo_u32(test_data.data);
    test->cpu = reader->header.cpu;
    test->minor = reader->header.minor;
    test_data.data += 4;
    test_data.size -= 4;

    while (test_data.size) {
        moo_chunk chunk;

        if (!moo_chunk_next(reader, &test_data, &chunk)) {
            return 0;
        }

        if (moo_is(&chunk, "NAME")) {
            if (!moo_string(reader, chunk.payload, &test->name)) {
                return 0;
            }
        } else if (moo_is(&chunk, "BYTS")) {
            if (!moo_string(reader, chunk.payload, &test->bytes)) {
                return 0;
            }
        } else if (moo_is(&chunk, "INIT")) {
            if (have_initial) {
                return moo_fail(reader, "duplicate INIT");
            }

            if (!moo_read_state(reader, chunk.payload, &test->initial, 0)) {
                return 0;
            }

            have_initial = 1;
        } else if (moo_is(&chunk, "FINA")) {
            if (have_final) {
                return moo_fail(reader, "duplicate FINA");
            }

            if (!moo_read_state(reader, chunk.payload, &test->final, 1)) {
                return 0;
            }

            have_final = 1;
        } else if (moo_is(&chunk, "CYCL")) {
            if (!moo_counted(reader, chunk.payload, MOO_CYCLE_SIZE, &test->cycles, &test->cycle_count)) {
                return 0;
            }
        } else if (moo_is(&chunk, "GMET")) {
            if (test->has_gmet || chunk.payload.size < 10) {
                return moo_fail(reader, "invalid GMET");
            }

            test->has_gmet = 1;
            test->seed = moo_u64(chunk.payload.data);
            test->gen_count = moo_u16(chunk.payload.data + 8);
        } else if (moo_is(&chunk, "EXCP")) {
            if (test->has_exception || chunk.payload.size < 5) {
                return moo_fail(reader, "invalid EXCP");
            }

            test->has_exception = 1;
            test->exception = chunk.payload.data[0];
            test->flags_address = moo_u32(chunk.payload.data + 1);
        } else if (moo_is(&chunk, "HASH")) {
            if (test->hash || chunk.payload.size < MOO_HASH_SIZE) {
                return moo_fail(reader, "invalid HASH");
            }

            test->hash = chunk.payload.data;
        } else if (!moo_skip_extension(reader, &chunk)) {
            return 0;
        }
    }

    if (!have_initial || !have_final || !test->name.data || !test->bytes.data || !test->cycles) {
        return moo_fail(reader, "incomplete TEST");
    }

    if (test->minor >= 1 && !test->hash) {
        return moo_fail(reader, "missing required HASH");
    }

    test->masks = reader->masks;

    for (register_index = 0; register_index < moo_register_count(test->cpu); ++register_index) {
        if (moo_has_register(&test->final.masks, register_index)) {
            test->masks.value[register_index] = test->final.masks.value[register_index];
        }
    }

    test->masks.present |= test->final.masks.present;
    return 1;
}

static inline int moo_read_header(moo_reader *reader, const moo_chunk *chunk)
{
    static const char cpu_ids[][5] = {
        "8088", "8086", "V20 ", "V30 ", "188 ", "186 ", "C286", "386E", "286 "
    };
    const uint8_t *data = chunk->payload.data;
    size_t cpu_index;

    if (!moo_is(chunk, "MOO ") || chunk->payload.size < 12) {
        return moo_fail(reader, "invalid MOO header");
    }

    reader->header.major = data[0];
    reader->header.minor = data[1];

    if (data[0] != 1 || data[1] > 2) {
        return moo_fail(reader, "unsupported MOO version (expected 1.0-1.2)");
    }

    reader->header.test_count = moo_u32(data + 4);
    memcpy(reader->header.cpu_id, data + 8, 4);

    if (!memcmp(data + 8, "88  ", 4)) {
        reader->header.cpu = MOO_8088;
        return 1;
    }

    for (cpu_index = 0; cpu_index < sizeof(cpu_ids) / sizeof(cpu_ids[0]); ++cpu_index) {
        if (!memcmp(data + 8, cpu_ids[cpu_index], 4)) {
            reader->header.cpu = (moo_cpu)cpu_index;
            return 1;
        }
    }

    return moo_fail(reader, "unknown CPU ID");
}

static inline int moo_read_meta(moo_reader *reader, moo_bytes payload)
{
    moo_metadata *metadata = &reader->meta;
    const uint8_t *data = payload.data;

    if (reader->has_meta || payload.size < (reader->header.minor ? 31u : 28u)) {
        return moo_fail(reader, "invalid META");
    }

    if (data[2] > (uint8_t)MOO_80286) {
        return moo_fail(reader, "invalid META cpu_type");
    }

    if (data[27] > 3u) {
        return moo_fail(reader, "invalid META cpu_mode");
    }

    if (reader->header.minor != 0 && data[28] > 7 && data[28] != 0xff) {
        return moo_fail(reader, "invalid META extension");
    }

    reader->has_meta = 1;
    metadata->major = data[0];
    metadata->minor = data[1];
    metadata->cpu_type = data[2];
    metadata->opcode = moo_u32(data + 3);
    memcpy(metadata->mnemonic, data + 7, 8);
    metadata->test_count = moo_u32(data + 15);
    metadata->file_seed = moo_u64(data + 19);
    metadata->cpu_mode = data[27];
    metadata->extension = reader->header.minor ? data[28] : 0xff;
    return 1;
}

/**
 * @brief Initialize a reader from an uncompressed in-memory MOO 1.0-1.2 buffer.
 *
 * Parses the `MOO ` header, optional `META` chunk, and optional file-level `RMSK`/`RM32`
 * chunk. The buffer is borrowed, not copied.
 *
 * @param[out] reader Reader to initialize.
 * @param data Pointer to uncompressed MOO bytes. Must not be NULL.
 * @param size Length of @p data in bytes.
 * @return 1 on success, or 0 on error (with `reader->error` set to a static message).
 * @note Keep @p data alive and unmodified until all returned moo_test views are discarded.
 */
static inline int moo_open_memory(moo_reader *reader, const void *data, size_t size)
{
    moo_chunk chunk;
    int masks_seen = 0;
    memset(reader, 0, sizeof(*reader));
    reader->rest.data = (const uint8_t *)data;
    reader->rest.size = size;

    if (!data) {
        return moo_fail(reader, "missing MOO data");
    }

    if (size >= 2 && !memcmp(data, "\x1f\x8b", 2)) {
        return moo_fail(reader, "gzip data requires moo_open_file with MOO_USE_ZLIB or prior decompression");
    }

    if (!moo_chunk_next(reader, &reader->rest, &chunk) || !moo_read_header(reader, &chunk)) {
        return 0;
    }

    while (reader->rest.size) {
        if (reader->rest.size >= 4 && !memcmp(reader->rest.data, "TEST", 4)) {
            break;
        }

        if (!moo_chunk_next(reader, &reader->rest, &chunk)) {
            return 0;
        }

        if (moo_is(&chunk, "META")) {
            if (!moo_read_meta(reader, chunk.payload)) {
                return 0;
            }
        } else if (moo_is(&chunk, "RMSK") || moo_is(&chunk, "RM32")) {
            if (masks_seen) {
                return moo_fail(reader, "duplicate file masks");
            }

            if (!moo_read_regs(reader, &chunk, &reader->masks)) {
                return 0;
            }

            masks_seen = 1;
        } else if (moo_is(&chunk, "MOO ")) {
            return moo_fail(reader, "duplicate MOO header");
        } else if (!moo_skip_extension(reader, &chunk)) {
            return 0;
        }
    }

    return 1;
}

/**
 * @brief Read the next `TEST` chunk from @p reader.
 *
 * Unknown top-level chunks between tests are skipped by declared length. When the end of
 * the buffer is reached, the number of tests read is verified against `reader->header.test_count`.
 * Once an error occurs, `reader->error` remains set and subsequent calls return 0 immediately.
 *
 * @param reader Reader previously opened with moo_open_file() or moo_open_memory().
 * @param[out] test Receives the parsed test and borrowed views into the backing buffer.
 * @return 1 if a test was read, or 0 on EOF (`reader->error == NULL`) or error (`reader->error != NULL`).
 * @note Views inside @p test remain valid across calls to moo_next() while the backing buffer lives.
 */
static inline int moo_next(moo_reader *reader, moo_test *test)
{
    if (reader->error) {
        return 0;
    }

    while (reader->rest.size) {
        moo_chunk chunk;

        if (!moo_chunk_next(reader, &reader->rest, &chunk)) {
            return 0;
        }

        if (!moo_is(&chunk, "TEST")) {
            if (moo_is(&chunk, "META") || moo_is(&chunk, "RMSK") ||
                moo_is(&chunk, "RM32") || moo_is(&chunk, "MOO ")) {
                return moo_fail(reader, "file header or metadata after TEST");
            }

            if (!moo_skip_extension(reader, &chunk)) {
                return 0;
            }

            continue;
        }

        if (reader->tests_read == reader->header.test_count) {
            return moo_fail(reader, "too many tests");
        }

        if (!moo_read_test(reader, chunk.payload, test)) {
            return 0;
        }

        ++reader->tests_read;
        return 1;
    }

    if (reader->tests_read != reader->header.test_count) {
        return moo_fail(reader, "too few tests");
    }

    return 0;
}

static inline FILE *moo_fopen(const char *path, const char *mode)
{
#ifdef _MSC_VER
    FILE *file;
    return fopen_s(&file, path, mode) == 0 ? file : NULL;
#else
    return fopen(path, mode);
#endif
}

/**
 * @brief Load a MOO 1.0-1.2 file into memory and initialize @p reader.
 *
 * Reads the entire file into a buffer owned by @p reader, then parses the header, optional
 * `META`, and optional file-level masks via moo_open_memory(). When `MOO_USE_ZLIB` is
 * defined, gzip-compressed `.MOO.gz` files are decompressed transparently.
 *
 * @param[out] reader Reader to initialize.
 * @param path Path to a `.MOO` (or `.MOO.gz` with `MOO_USE_ZLIB`) file. Must not be NULL.
 * @return 1 on success, or 0 on error (releasing any allocated buffer and setting `reader->error`).
 * @note Call moo_close() when finished to free the owned buffer. Avoid copying an owning reader.
 */
static inline int moo_open_file(moo_reader *reader, const char *path)
{
    uint8_t *data = NULL;
    size_t size = 0, capacity = 0;
#ifdef MOO_USE_ZLIB
    gzFile file;
#else
    FILE *file;
#endif
    memset(reader, 0, sizeof(*reader));

    if (!path) {
        return moo_fail(reader, "missing file path");
    }

#ifdef MOO_USE_ZLIB
    file = gzopen(path, "rb");
#else
    file = moo_fopen(path, "rb");
#endif

    if (!file) {
        return moo_fail(reader, "cannot open file");
    }

    for (;;) {
        size_t bytes_read, available;

        if (capacity == size) {
            size_t next_capacity = capacity ? capacity * 2 : 65536;
            uint8_t *buffer = next_capacity > capacity ? (uint8_t *)realloc(data, next_capacity) : NULL;

            if (!buffer) {
                moo_fail(reader, "not enough memory for MOO file");
                break;
            }

            data = buffer;
            capacity = next_capacity;
        }

        available = capacity - size;

        if (available > 65536) {
            available = 65536;
        }

#ifdef MOO_USE_ZLIB
        {
            int result = gzread(file, data + size, (unsigned)available);

            if (result < 0) {
                moo_fail(reader, "error reading compressed file");
                break;
            }

            bytes_read = (size_t)result;
        }
#else
        bytes_read = fread(data + size, 1, available, file);

        if (ferror(file)) {
            moo_fail(reader, "error reading file");
            break;
        }

        if (!size && bytes_read >= 2 && !memcmp(data, "\x1f\x8b", 2)) {
            moo_fail(reader, "gzip input requires MOO_USE_ZLIB or prior decompression");
            break;
        }
#endif

        if (!bytes_read) {
            break;
        }

        size += bytes_read;
    }

#ifdef MOO_USE_ZLIB
    if (gzclose(file) != Z_OK && !reader->error) {
        moo_fail(reader, "incomplete compressed file");
    }
#else
    if (fclose(file) && !reader->error) {
        moo_fail(reader, "error closing file");
    }
#endif

    if (!reader->error && size > 0 && size < capacity) {
        uint8_t *shrunk = (uint8_t *)realloc(data, size);

        if (shrunk) {
            data = shrunk;
        }
    }

    if (reader->error || !moo_open_memory(reader, data, size)) {
        free(data);
        reader->rest.data = NULL;
        reader->rest.size = 0;
        return 0;
    }

    reader->owned = data;
    return 1;
}

/**
 * @brief Release any buffer owned by @p reader and zero the reader structure.
 *
 * Safe to call multiple times, after a failed open, or on a reader opened with
 * moo_open_memory().
 *
 * @param reader Reader to close and reset.
 */
static inline void moo_close(moo_reader *reader)
{
    free(reader->owned);
    memset(reader, 0, sizeof(*reader));
}

#endif /* MOO_READER_C_H */
