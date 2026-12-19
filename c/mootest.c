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

#if defined(__MINGW32__) && !defined(__USE_MINGW_ANSI_STDIO)
#define __USE_MINGW_ANSI_STDIO 1
#endif
#include "mooreader.h"
#include <errno.h>
#include <inttypes.h>

static void print_bytes(moo_bytes bytes)
{
    size_t byte_index;

    for (byte_index = 0; byte_index < bytes.size; ++byte_index) {
        printf(" %02X", bytes.data[byte_index]);
    }

    putchar('\n');
}

static void print_regs(moo_cpu cpu, const char *label, const moo_registers *regs)
{
    static const char *const names16[] = {
        "AX","BX","CX","DX","CS","SS","DS","ES","SP","BP","SI","DI","IP","FLAGS"
    };
    static const char *const names32[] = {
        "CR0","CR3","EAX","EBX","ECX","EDX","ESI","EDI","EBP","ESP",
        "CS","DS","ES","FS","GS","SS","EIP","EFLAGS","DR6","DR7"
    };
    unsigned register_index;
    printf("  %s", label);

    for (register_index = 0; register_index < moo_register_count(cpu); ++register_index) {
        if (!moo_has_register(regs, register_index)) {
            continue;
        }

        int is_segment = cpu == MOO_386EX && register_index >= MOO_CS32 && register_index <= MOO_SS32;
        uint32_t value = is_segment ? (regs->value[register_index] & UINT16_MAX) : regs->value[register_index];
        int width = (cpu == MOO_386EX && !is_segment) ? 8 : 4;
        printf(" %s=%0*" PRIX32, cpu == MOO_386EX ? names32[register_index] : names16[register_index],
               width, value);
    }

    if (!regs->present) {
        printf(" (none)");
    }

    putchar('\n');
}

static void print_state(moo_cpu cpu, const char *label, const moo_state *state)
{
    uint32_t ram_index;
    puts(label);
    print_regs(cpu, cpu == MOO_386EX ? "RG32" : "REGS", &state->regs);

    if (state->masks.present) {
        print_regs(cpu, cpu == MOO_386EX ? "RM32" : "RMSK", &state->masks);
    }

    if (state->has_ea) {
        const moo_effective_address *effective_address = &state->ea;
        printf("  EA32 segment=%u selector=%04X base=%08" PRIX32 " limit=%08" PRIX32
               " offset=%08" PRIX32 " linear=%08" PRIX32 " physical=%08" PRIX32 "\n",
               effective_address->segment, effective_address->selector, effective_address->base,
               effective_address->limit, effective_address->offset, effective_address->linear,
               effective_address->physical);
    }

    if (state->queue.data) {
        printf("  QUEU");
        print_bytes(state->queue);
    }

    printf("  RAM ");

    for (ram_index = 0; ram_index < state->ram_count; ++ram_index) {
        moo_ram_entry entry;
        moo_ram_at(state, ram_index, &entry);

        if (ram_index && ram_index % 8 == 0) {
            printf("\n      ");
        }

        printf(" %08" PRIX32 "=%02X", entry.address, entry.value);
    }

    putchar('\n');
}

static void print_test(const moo_test *test)
{
    printf("\nTest #%" PRIu32 "  ", test->index);
    fwrite(test->name.data, 1, test->name.size, stdout);
    putchar('\n');

    if (test->has_gmet) {
        printf("GMET seed=%016" PRIX64 " gen_count=%u\n", test->seed, test->gen_count);
    }

    printf("BYTS");
    print_bytes(test->bytes);
    print_state(test->cpu, "INIT", &test->initial);
    print_state(test->cpu, "FINA", &test->final);

    if (test->has_exception) {
        printf("EXCP vector=%02X flags_address=%08" PRIX32 "\n", test->exception, test->flags_address);
    }

    if (test->hash) {
        printf("HASH ");

        for (uint32_t hash_index = 0; hash_index < MOO_HASH_SIZE; ++hash_index) {
            printf("%02x", test->hash[hash_index]);
        }

        putchar('\n');
    }

    printf("CYCL %" PRIu32 "\n", test->cycle_count);
    puts(" Clock   Address Data Bus  T  Seg Mem IO ALE BHE READY LOCK INTR NMI BUSY QS Byte");

    for (uint32_t cycle_index = 0; cycle_index < test->cycle_count; ++cycle_index) {
        moo_cycle cycle;
        moo_cycle_at(test, cycle_index, &cycle);
        printf("%6" PRIu32 "  %08" PRIX32 " %04X %-4s %-2s %3u  %02X %02X"
               "   %d   %d     %d    %d    %d   %d    %d  %c   %02X\n",
               cycle_index, cycle.address, cycle.data,
               moo_bus_name(test->cpu, cycle.bus), moo_t_state_name(test->cpu, cycle.t_state),
               cycle.segment, cycle.memory, cycle.io, !!(cycle.pins0 & MOO_ALE), moo_bhe(test->cpu, &cycle),
               !!(cycle.pins0 & MOO_READY), !!(cycle.pins0 & MOO_LOCK), !!(cycle.pins0 & MOO_INTR),
               !!(cycle.pins0 & MOO_NMI), !!(cycle.pins0 & MOO_BUSY),
               cycle.queue_op < 4 ? "-FES"[cycle.queue_op] : '?', cycle.queue_byte);
    }
}

static int parse_number(const char *text, uint32_t *value)
{
    char *end;
    unsigned long number;

    if (*text < '0' || *text > '9') {
        return 0;
    }

    errno = 0;
    number = strtoul(text, &end, 10);

    if (errno || *end || number > UINT32_MAX) {
        return 0;
    }

    *value = (uint32_t)number;
    return 1;
}

static void usage(FILE *out)
{
    fputs("Usage: mootest [-index=N | -limit=N | --summary] FILE\n"
          "  -index=N   Show test index N (zero-based)\n"
          "  -limit=N   Show the first N tests\n"
          "  --summary  Read the whole file and report test and cycle totals\n", out);
}

int main(int argc, char **argv)
{
    const char *path = NULL;
    enum { ALL, INDEX, LIMIT, SUMMARY } mode = ALL;
    uint32_t option_value = 0;
    uint64_t clocks = 0;
    int arg_index, found = 0, options_ended = 0;
    moo_reader reader;
    moo_test test;

    for (arg_index = 1; arg_index < argc; ++arg_index) {
        const char *argument = argv[arg_index];

        if (!options_ended && !strcmp(argument, "--")) {
            options_ended = 1;
        } else if (!options_ended && (!strcmp(argument, "--help") || !strcmp(argument, "-h"))) {
            usage(stdout);
            return 0;
        } else if ((options_ended || *argument != '-') && !path) {
            path = argument;
        } else if (!options_ended && mode == ALL && !strncmp(argument, "-index=", 7) &&
                   parse_number(argument + 7, &option_value)) {
            mode = INDEX;
        } else if (!options_ended && mode == ALL && !strncmp(argument, "-limit=", 7) &&
                   parse_number(argument + 7, &option_value)) {
            mode = LIMIT;
        } else if (!options_ended && mode == ALL && !strcmp(argument, "--summary")) {
            mode = SUMMARY;
        } else {
            usage(stderr);
            return 1;
        }
    }

    if (!path) {
        usage(stderr);
        return 1;
    }

    if (!moo_open_file(&reader, path)) {
        fprintf(stderr, "%s: %s\n", path, reader.error);
        return 1;
    }

    printf("MOO %u.%u  CPU %.4s  Tests %" PRIu32 "\n",
           reader.header.major, reader.header.minor, reader.header.cpu_id, reader.header.test_count);

    if (reader.has_meta) {
        const moo_metadata *metadata = &reader.meta;
        printf("META suite=%u.%u cpu=%u mode=%u opcode=%08" PRIX32,
               metadata->major, metadata->minor, metadata->cpu_type, metadata->cpu_mode, metadata->opcode);

        if (metadata->extension != 0xff) {
            printf("/%u", metadata->extension);
        }

        printf(" mnemonic=%.8s seed=%016" PRIX64 "\n", metadata->mnemonic, metadata->file_seed);
    }

    if (reader.masks.present) {
        print_regs(reader.header.cpu, "File masks", &reader.masks);
    }

    while ((mode != LIMIT || reader.tests_read < option_value) && moo_next(&reader, &test)) {
        if (mode == INDEX && test.index != option_value) {
            continue;
        }

        if (mode == SUMMARY) {
            clocks += test.cycle_count;
        } else {
            print_test(&test);
        }

        found = 1;

        if (mode == INDEX) {
            break;
        }
    }

    if (reader.error) {
        fprintf(stderr, "%s: after %" PRIu32 " tests: %s\n", path, reader.tests_read, reader.error);
    } else if (mode == INDEX && !found) {
        fprintf(stderr, "%s: test index %" PRIu32 " not found\n", path, option_value);
    } else {
        if (mode == SUMMARY) {
            printf("Read %" PRIu32 " tests, %" PRIu64 " cycles\n", reader.tests_read, clocks);
        }

        moo_close(&reader);
        return 0;
    }

    moo_close(&reader);
    return 1;
}
