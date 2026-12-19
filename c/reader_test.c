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

/* Compatibility checks using the fixtures shared with Rust and C++. */
#include "mooreader.h"

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expr); \
        return 1; \
    } \
} while (0)

static int check_8086(const char *path)
{
    static const char *const buses[] = {"INTA","IOR","IOW","HALT","CODE","MEMR","MEMW","PASV"};
    moo_reader reader;
    moo_test test;
    moo_cycle cycle;
    uint32_t cycle_index;

    CHECK(moo_open_file(&reader, path));
    CHECK(reader.header.cpu == MOO_8086 && reader.header.major == 1 && reader.header.minor == 2);
    CHECK(reader.header.test_count == 1 && !reader.has_meta);

    CHECK(moo_next(&reader, &test) && test.index == 0 && test.hash);
    CHECK(test.name.size == 3 && !memcmp(test.name.data, "sti", 3));
    CHECK(test.bytes.size == 1 && test.bytes.data[0] == 0xfb);
    CHECK(test.initial.queue.size == 2 && !memcmp(test.initial.queue.data, "\xfb\x90", 2));
    CHECK(test.final.queue.size == 1 && test.final.queue.data[0] == 0x90);

    CHECK(!moo_has_register(&test.final.regs, MOO_AX) && moo_final_register(&test, MOO_AX) == 0x1234);
    CHECK(moo_register_mask(&test, MOO_FLAGS) == 0x0fd5);
    CHECK(moo_register_matches(&test, MOO_FLAGS, 0x0200));
    CHECK(!moo_register_matches(&test, MOO_FLAGS, 0x0201));

    CHECK(test.cycle_count == 128);

    for (cycle_index = 0; cycle_index < test.cycle_count; ++cycle_index) {
        CHECK(moo_cycle_at(&test, cycle_index, &cycle));
        CHECK(((unsigned)cycle.pins0 & (MOO_INTR | MOO_NMI | MOO_BUSY)) == (cycle_index & 0x70u));
        CHECK(cycle.bus == cycle_index % 8 && !strcmp(moo_bus_name(test.cpu, cycle.bus), buses[cycle_index % 8]));
    }

    CHECK(!moo_cycle_at(&test, test.cycle_count, &cycle));
    CHECK(!moo_next(&reader, &test) && !reader.error);

    moo_close(&reader);
    return 0;
}

static int check_386(const char *path)
{
    moo_reader reader, invalid_reader;
    moo_test test;
    moo_ram_entry ram;
    uint32_t clocks = 0, exceptions = 0;
    size_t size;

    CHECK(moo_open_file(&reader, path));
    CHECK(reader.header.cpu == MOO_386EX && reader.header.minor == 1);
    CHECK(reader.has_meta && reader.meta.test_count == 500 && reader.meta.file_seed == 0xdeadbeef);
    CHECK(reader.meta.major == 1 && reader.meta.minor == 0);
    CHECK(reader.meta.opcode == 0 && reader.meta.extension == 0xff);
    CHECK(!strcmp(reader.meta.mnemonic, "add     "));

    /* The original fixture mislabeled RG32 data as MOO 1.0. */
    size = (size_t)(reader.rest.data - reader.owned) + reader.rest.size;
    reader.owned[9] = 0;
    CHECK(moo_open_memory(&invalid_reader, reader.owned, size));
    CHECK(!moo_next(&invalid_reader, &test));
    CHECK(invalid_reader.error && strstr(invalid_reader.error, "32-bit registers"));
    moo_close(&invalid_reader);
    reader.owned[9] = 1;

    CHECK(moo_next(&reader, &test));
    CHECK(test.has_gmet && test.seed == UINT64_C(0x922ad30ed379d55f) && test.gen_count == 0);
    CHECK(test.initial.has_ea && test.initial.ea.selector == 0xf7ec && test.initial.ea.physical == 0xf7f21);
    CHECK(test.cycle_count == 24 && test.hash && test.hash[0] == 0x43);
    CHECK(moo_final_register(&test, MOO_EAX) == 0x02cbe622 && moo_final_register(&test, MOO_EIP) == 0x72a4);
    CHECK(moo_register_matches(&test, MOO_CS32, 0xffff1f22));
    CHECK(moo_ram_at(&test.final, 0, &ram) && ram.address == 0xf7f21 && ram.value == 0xb3);
    CHECK(!moo_ram_at(&test.final, 1, &ram));

    do {
        clocks += test.cycle_count;

        if (test.has_exception) {
            ++exceptions;
        }
    } while (moo_next(&reader, &test));

    CHECK(!reader.error && reader.tests_read == 500 && clocks == 11495 && exceptions == 2);

    moo_close(&reader);
    return 0;
}

static int check_memory(const char *path)
{
    static const uint8_t legacy[] = {MOO_INTA, MOO_IOR, MOO_IOW, MOO_MEMR,
                                     MOO_MEMW, MOO_HALT, MOO_CODE, MOO_PASV};
    static const uint8_t extra[] = {
        'X','T','R','A', 1,0,0,0, 42,
        'R','M','S','K', 6,0,0,0, 1,0x20, 0xff,0, 0xff,0xff
    };

    moo_reader file, reader;
    moo_test test;
    moo_cycle cycle;
    size_t size, header_size, cycles_offset;
    uint8_t *data;

    CHECK(moo_open_file(&file, path));

    header_size = (size_t)(file.rest.data - file.owned);
    size = header_size + file.rest.size;
    data = (uint8_t *)malloc(size + sizeof(extra));
    CHECK(data);

    memcpy(data, file.owned, header_size);
    memcpy(data + header_size, extra, sizeof(extra));
    memcpy(data + header_size + sizeof(extra), file.rest.data, file.rest.size);

    moo_close(&file);

    /* Skip an unknown chunk and override only the file's FLAGS mask. */
    CHECK(moo_open_memory(&reader, data, size + sizeof(extra)) && moo_next(&reader, &test));
    CHECK(moo_register_mask(&test, MOO_AX) == 0xff && moo_register_mask(&test, MOO_FLAGS) == 0x0fd5);
    CHECK(moo_register_matches(&test, MOO_AX, 0x5634));
    CHECK(!moo_register_matches(&test, MOO_AX, 0x5635));
    cycles_offset = (size_t)(test.cycles - data) - sizeof(extra);
    CHECK(test.cycle_count == 128 && cycles_offset + 128 * MOO_CYCLE_SIZE <= size);

    moo_close(&reader);

    /* The same masks are invalid in 1.0, both at file level and in FINA. */
    data[9] = 0;
    CHECK(!moo_open_memory(&reader, data, size + sizeof(extra)) && reader.error && strstr(reader.error, "RMSK"));
    moo_close(&reader);

    memmove(data + header_size, data + header_size + sizeof(extra), size - header_size);
    CHECK(moo_open_memory(&reader, data, size));
    CHECK(!moo_next(&reader, &test) && reader.error && strstr(reader.error, "RMSK"));
    moo_close(&reader);

    /* A 2.0 mask in FINA cannot replace the 1.x RMSK. */
    data[9] = 2;

    for (size_t offset = header_size; offset + 4 <= cycles_offset; ++offset) {
        if (!memcmp(data + offset, "RMSK", 4)) {
            memcpy(data + offset, "RM16", 4);
            CHECK(moo_open_memory(&reader, data, size));
            CHECK(!moo_next(&reader, &test) && reader.error && strstr(reader.error, "2.0"));
            moo_close(&reader);
            memcpy(data + offset, "SKIP", 4);
            break;
        }
    }

    /* With the mask hidden, clear the pins introduced in 1.2. */
    for (size_t cycle_index = 0; cycle_index < 128; ++cycle_index) {
        data[cycles_offset + cycle_index * MOO_CYCLE_SIZE] &= 0x0f;
    }

    for (size_t minor_version = 0; minor_version < 2; ++minor_version) {
        unsigned bus_index;
        data[9] = (uint8_t)minor_version;
        CHECK(moo_open_memory(&reader, data, size) && moo_next(&reader, &test));

        for (bus_index = 0; bus_index < 8; ++bus_index) {
            CHECK(moo_cycle_at(&test, bus_index, &cycle) && cycle.bus == legacy[bus_index]);
        }

        cycle.pins0 = 0;
        cycle.pins1 = 1;

        CHECK(moo_bhe(test.cpu, &cycle) == 1);

        moo_close(&reader);
    }

    /* Preserve the outer TEST length while corrupting the nested CYCL count. */
    data[9] = 2;
    memset(data + cycles_offset - 4, 0xff, 4);
    CHECK(moo_open_memory(&reader, data, size) && !moo_next(&reader, &test) && reader.error);
    moo_close(&reader);

    memset(data + cycles_offset - 4, 0, 4);
    data[cycles_offset - 4] = 128;
    CHECK(moo_open_memory(&reader, data, size - 1) && !moo_next(&reader, &test) && reader.error);
    moo_close(&reader);

    data[12] = 2;
    CHECK(moo_open_memory(&reader, data, size) && moo_next(&reader, &test));
    CHECK(!moo_next(&reader, &test) && reader.error);
    moo_close(&reader);

    data[12] = 1;
    data[8] = 2;
    CHECK(!moo_open_memory(&reader, data, size) && reader.error);
    moo_close(&reader);

    /* A 1.0 test may end without HASH. No later version may do so. */
    data[8] = 1;
    memcpy(data + 16, "88  ", 4);
    CHECK(!memcmp(data + size - 28, "HASH", 4));
    size -= 28;

    for (size_t byte_index = 0; byte_index < 4; ++byte_index) {
        data[header_size + 4 + byte_index] = (uint8_t)((size - header_size - 8) >> (byte_index * 8));
    }

    data[9] = 1;
    CHECK(moo_open_memory(&reader, data, size) && !moo_next(&reader, &test) && reader.error);
    moo_close(&reader);

    data[9] = 0;
    CHECK(moo_open_memory(&reader, data, size) && reader.header.cpu == MOO_8088);
    CHECK(moo_next(&reader, &test) && !test.hash && !moo_next(&reader, &test) && !reader.error);
    moo_close(&reader);

    free(data);
    return 0;
}

static int check_shared_fixture(const char *path)
{
    moo_reader reader;
    moo_test test;
    uint32_t cycle_index;

    CHECK(moo_open_file(&reader, path) && moo_next(&reader, &test));
    CHECK(test.cpu == MOO_8088);
    CHECK(reader.masks.value[MOO_FLAGS] == 0x0fff && moo_register_mask(&test, MOO_FLAGS) == 0xff);
    CHECK(moo_final_register(&test, MOO_AX) == 0x5678);
    CHECK(test.cycle_count == (test.minor == 2 ? 64u : 0u));

    for (cycle_index = 0; cycle_index < test.cycle_count; ++cycle_index) {
        moo_cycle cycle;
        CHECK(moo_cycle_at(&test, cycle_index, &cycle) && cycle.pins0 == cycle_index);
        CHECK(cycle.address == 0x12345678 + cycle_index && cycle.data == 0xa5c3 && cycle.bus == MOO_PASV);
    }

    CHECK(!moo_next(&reader, &test) && !reader.error);

    moo_close(&reader);
    return 0;
}

typedef struct {
    uint8_t data[2048];
    size_t len;
} test_buf;

static void buf_reset(test_buf *buffer)
{
    buffer->len = 0;
}

static void buf_bytes(test_buf *buffer, const void *source, size_t size)
{
    if (buffer->len + size <= sizeof(buffer->data)) {
        memcpy(buffer->data + buffer->len, source, size);
        buffer->len += size;
    }
}

static void buf_u32(test_buf *buffer, uint32_t value)
{
    uint8_t raw[4];
    raw[0] = (uint8_t)(value & 0xffu);
    raw[1] = (uint8_t)((value >> 8) & 0xffu);
    raw[2] = (uint8_t)((value >> 16) & 0xffu);
    raw[3] = (uint8_t)((value >> 24) & 0xffu);
    buf_bytes(buffer, raw, sizeof(raw));
}

static void buf_chunk(test_buf *buffer, const char tag[4], const void *payload, size_t payload_size)
{
    buf_bytes(buffer, tag, 4);
    buf_u32(buffer, (uint32_t)payload_size);

    if (payload_size) {
        buf_bytes(buffer, payload, payload_size);
    }
}

static void build_header(test_buf *buffer, uint8_t minor, uint32_t test_count, const char cpu_id[4])
{
    uint8_t header[12];
    memset(header, 0, sizeof(header));
    header[0] = 1;
    header[1] = minor;
    header[4] = (uint8_t)(test_count & 0xffu);
    header[5] = (uint8_t)((test_count >> 8) & 0xffu);
    header[6] = (uint8_t)((test_count >> 16) & 0xffu);
    header[7] = (uint8_t)((test_count >> 24) & 0xffu);
    memcpy(header + 8, cpu_id, 4);
    buf_chunk(buffer, "MOO ", header, sizeof(header));
}

typedef struct {
    int use_32_bit_regs;
    int omit_initial_ram;
    int omit_final_ram;
    int duplicate_regs;
    int duplicate_initial;
    int duplicate_final;
    int duplicate_cycles;
    int duplicate_hash;
    const char *extra_init_tag;
    const void *extra_init_data;
    size_t extra_init_size;
    const char *extra_test_tag;
    const uint8_t *cycle_data;
    uint32_t cycle_count;
} test_options;

static void build_minimal_test(test_buf *buffer, test_options options)
{
    test_buf body, initial_state, final_state, cycles;
    const uint8_t name_payload[] = {4, 0, 0, 0, 't', 'e', 's', 't'};
    const uint8_t bytes_payload[] = {1, 0, 0, 0, 0x90};
    const uint8_t empty_ram[4] = {0};
    const uint8_t regs16[2] = {0};
    const uint8_t initial_regs32[] = {0, 0x04, 0, 0, 0x22, 0x1f, 0xfe, 0xca}; /* CS32 = 0xCAFE1F22 */
    const uint8_t final_regs32[4] = {0};
    uint8_t hash_payload[MOO_HASH_SIZE];

    memset(hash_payload, 0xab, sizeof(hash_payload));
    buf_reset(&body);
    buf_reset(&initial_state);
    buf_reset(&final_state);
    buf_reset(&cycles);

    if (options.use_32_bit_regs) {
        buf_chunk(&initial_state, "RG32", initial_regs32, sizeof(initial_regs32));
        buf_chunk(&final_state, "RG32", final_regs32, sizeof(final_regs32));
    } else {
        buf_chunk(&initial_state, "REGS", regs16, sizeof(regs16));
        buf_chunk(&final_state, "REGS", regs16, sizeof(regs16));

        if (options.duplicate_regs) {
            buf_chunk(&initial_state, "REGS", regs16, sizeof(regs16));
        }
    }

    if (options.extra_init_tag) {
        buf_chunk(&initial_state, options.extra_init_tag, options.extra_init_data, options.extra_init_size);
    }

    if (!options.omit_initial_ram) {
        buf_chunk(&initial_state, "RAM ", empty_ram, sizeof(empty_ram));
    }

    if (!options.omit_final_ram) {
        buf_chunk(&final_state, "RAM ", empty_ram, sizeof(empty_ram));
    }

    buf_u32(&cycles, options.cycle_count);

    if (options.cycle_count) {
        buf_bytes(&cycles, options.cycle_data, (size_t)options.cycle_count * MOO_CYCLE_SIZE);
    }

    buf_u32(&body, 0);
    buf_chunk(&body, "NAME", name_payload, sizeof(name_payload));
    buf_chunk(&body, "BYTS", bytes_payload, sizeof(bytes_payload));
    buf_chunk(&body, "INIT", initial_state.data, initial_state.len);

    if (options.duplicate_initial) {
        buf_chunk(&body, "INIT", initial_state.data, initial_state.len);
    }

    buf_chunk(&body, "FINA", final_state.data, final_state.len);

    if (options.duplicate_final) {
        buf_chunk(&body, "FINA", final_state.data, final_state.len);
    }

    buf_chunk(&body, "CYCL", cycles.data, cycles.len);

    if (options.duplicate_cycles) {
        buf_chunk(&body, "CYCL", cycles.data, cycles.len);
    }

    buf_chunk(&body, "HASH", hash_payload, sizeof(hash_payload));

    if (options.duplicate_hash) {
        buf_chunk(&body, "HASH", hash_payload, sizeof(hash_payload));
    }

    if (options.extra_test_tag) {
        buf_chunk(&body, options.extra_test_tag, NULL, 0);
    }

    buf_chunk(buffer, "TEST", body.data, body.len);
}

static int expect_open_fail(const test_buf *buffer)
{
    moo_reader reader;
    int opened = moo_open_memory(&reader, buffer->data, buffer->len);
    const char *error = reader.error;
    moo_close(&reader);
    CHECK(!opened && error);
    return 0;
}

static int expect_next_fail(const test_buf *buffer)
{
    moo_reader reader;
    moo_test test;
    int read_test;
    CHECK(moo_open_memory(&reader, buffer->data, buffer->len));
    read_test = moo_next(&reader, &test);
    CHECK(!read_test && reader.error);
    moo_close(&reader);
    return 0;
}

static int check_chunk_versions(void)
{
    static const char *const state_tags[] = {"DC16", "DC32", "DM16", "DM32", "RG16", "RM16", "FR16", "FR32"};
    static const char *const file_tags[] = {"ELEC", "CPUS", "RM16", "DM16", "DM32", "JSON"};
    static const char *const test_tags[] = {"CYC2", "CAPT", "SM32", "TXID", "THSH", "DESC", "LIST", "JSON"};
    const uint8_t empty_bitmap[4] = {0};
    uint8_t ea_payload[23] = {0};
    moo_reader reader;
    moo_test test;
    test_buf buffer;

    for (size_t tag_index = 0; tag_index < sizeof(state_tags) / sizeof(state_tags[0]); ++tag_index) {
        const char *tag = state_tags[tag_index];
        int use_32_bit_regs = tag[2] == '3';

        buf_reset(&buffer);
        build_header(&buffer, 2, 1, use_32_bit_regs ? "386E" : "C286");
        build_minimal_test(&buffer, (test_options){
            .use_32_bit_regs = use_32_bit_regs,
            .extra_init_tag = tag,
            .extra_init_data = empty_bitmap,
            .extra_init_size = sizeof(empty_bitmap)
        });
        CHECK(!expect_next_fail(&buffer));
    }

    for (size_t tag_index = 0; tag_index < sizeof(file_tags) / sizeof(file_tags[0]); ++tag_index) {
        buf_reset(&buffer);
        build_header(&buffer, 2, 0, "8086");
        buf_chunk(&buffer, file_tags[tag_index], empty_bitmap, sizeof(empty_bitmap));
        CHECK(!expect_open_fail(&buffer));
    }

    for (size_t tag_index = 0; tag_index < sizeof(test_tags) / sizeof(test_tags[0]); ++tag_index) {
        buf_reset(&buffer);
        build_header(&buffer, 2, 1, "8086");
        build_minimal_test(&buffer, (test_options){.extra_test_tag = test_tags[tag_index]});
        CHECK(!expect_next_fail(&buffer));
    }

    /* A 2.0 tag after the last test must still be reported on the next read. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){0});
    buf_chunk(&buffer, "RM16", empty_bitmap, sizeof(empty_bitmap));
    CHECK(moo_open_memory(&reader, buffer.data, buffer.len) && moo_next(&reader, &test));
    CHECK(!moo_next(&reader, &test) && reader.error && strstr(reader.error, "2.0"));
    moo_close(&reader);

    /* Unknown extensions are still skippable at each level. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    buf_chunk(&buffer, "XTRA", NULL, 0);
    build_minimal_test(&buffer, (test_options){
        .extra_init_tag = "XTRA",
        .extra_init_data = empty_bitmap,
        .extra_init_size = sizeof(empty_bitmap),
        .extra_test_tag = "XTRA"
    });
    buf_chunk(&buffer, "XTRA", NULL, 0);
    CHECK(moo_open_memory(&reader, buffer.data, buffer.len) && moo_next(&reader, &test));
    CHECK(!moo_next(&reader, &test) && !reader.error);
    moo_close(&reader);

    /* EA32 was introduced in 1.1, including for CPUs with 16-bit registers. */
    buf_reset(&buffer);
    build_header(&buffer, 0, 1, "8086");
    build_minimal_test(&buffer, (test_options){
        .extra_init_tag = "EA32",
        .extra_init_data = ea_payload,
        .extra_init_size = sizeof(ea_payload)
    });
    CHECK(!expect_next_fail(&buffer));

    for (size_t segment = 0; segment <= 6; ++segment) {
        ea_payload[0] = (uint8_t)segment;
        buf_reset(&buffer);
        build_header(&buffer, 1, 1, "8086");
        build_minimal_test(&buffer, (test_options){
            .extra_init_tag = "EA32",
            .extra_init_data = ea_payload,
            .extra_init_size = sizeof(ea_payload)
        });

        if (segment == 6) {
            CHECK(!expect_next_fail(&buffer));
        } else {
            CHECK(moo_open_memory(&reader, buffer.data, buffer.len) && moo_next(&reader, &test));
            CHECK(test.initial.has_ea && test.initial.ea.segment == segment);
            moo_close(&reader);
        }
    }

    return 0;
}

static int check_edge_cases(void)
{
    static const struct {
        const char *id;
        moo_cpu cpu;
        const char *bus3;
        const char *bus4;
        const char *t1;
        const char *t3;
    } cpus[] = {
        {"188 ", MOO_80188, "HALT", "CODE", "T1", "T3"},
        {"186 ", MOO_80186, "HALT", "CODE", "T1", "T3"},
        {"286 ", MOO_80286, "PASV", "HALT", "Ts", "?"},
        {"C286", MOO_C286,  "PASV", "HALT", "Ts", "?"},
        {"V20 ", MOO_V20,   "HALT", "CODE", "T1", "T3"},
        {"V30 ", MOO_V30,   "HALT", "CODE", "T1", "T3"},
    };
    test_buf buffer;
    moo_reader reader;
    moo_test test;
    moo_cycle cycle;
    uint8_t meta[31];
    uint8_t rmsk[4] = {1,0,0xff,0};
    uint8_t bad_bitmap[2] = {0,0x40};
    uint8_t cycle_data[MOO_CYCLE_SIZE];
    uint8_t gzip_magic[4] = {0x1f,0x8b,0x08,0x00};

    /* NULL / empty / gzip-in-memory checks. */
    CHECK(!moo_open_file(&reader, NULL) && reader.error);
    moo_close(&reader);
    CHECK(!moo_open_memory(&reader, NULL, 0) && reader.error);
    moo_close(&reader);
    CHECK(!moo_open_memory(&reader, gzip_magic, 0) && reader.error);
    moo_close(&reader);
    CHECK(!moo_open_memory(&reader, gzip_magic, sizeof(gzip_magic)) && reader.error);
    moo_close(&reader);

    /* Valid 0-test file. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 0, "8086");
    CHECK(moo_open_memory(&reader, buffer.data, buffer.len));
    CHECK(!moo_next(&reader, &test) && !reader.error && reader.tests_read == 0);
    moo_close(&reader);

    /* CPU IDs, bus/t-state names, BHE, and upper-bit masking. */
    for (size_t cpu_index = 0; cpu_index < sizeof(cpus) / sizeof(cpus[0]); ++cpu_index) {
        memset(cycle_data, 0, sizeof(cycle_data));
        cycle_data[0] = MOO_BHE;
        cycle_data[8] = 0;
        cycle_data[11] = (uint8_t)(0xf0u | 5u); /* legacy MEMR=3 on V20/V30; raw 5 on 18x/286 */
        cycle_data[12] = (uint8_t)(0xf8u | 1u); /* T1/Ts with upper bits set */

        buf_reset(&buffer);
        build_header(&buffer, 1, 1, cpus[cpu_index].id);
        build_minimal_test(&buffer, (test_options){.cycle_data = cycle_data, .cycle_count = 1});
        CHECK(moo_open_memory(&reader, buffer.data, buffer.len));
        CHECK(reader.header.cpu == cpus[cpu_index].cpu);
        CHECK(!strcmp(moo_bus_name(reader.header.cpu, 3), cpus[cpu_index].bus3));
        CHECK(!strcmp(moo_bus_name(reader.header.cpu, 4), cpus[cpu_index].bus4));
        CHECK(!strcmp(moo_bus_name(reader.header.cpu, 0xf0u | 3u), cpus[cpu_index].bus3));
        CHECK(!strcmp(moo_t_state_name(reader.header.cpu, 0xf8u | 1u), cpus[cpu_index].t1));
        CHECK(!strcmp(moo_t_state_name(reader.header.cpu, 0xf8u | 3u), cpus[cpu_index].t3));
        CHECK(moo_next(&reader, &test) && moo_cycle_at(&test, 0, &cycle));

        if (cpus[cpu_index].cpu == MOO_V30) {
            CHECK(moo_bhe(test.cpu, &cycle) == 0);
        } else {
            CHECK(moo_bhe(test.cpu, &cycle) == 1);
        }

        if (cpus[cpu_index].cpu == MOO_V20 || cpus[cpu_index].cpu == MOO_V30) {
            CHECK((cycle.bus & 7u) == MOO_HALT && (cycle.bus & 0xf8u) == 0xf0u);
        } else {
            CHECK((cycle.bus & 7u) == 5u);
        }

        moo_close(&reader);
    }

    /* 386 segment register masking in moo_final_register. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "386E");
    build_minimal_test(&buffer, (test_options){.use_32_bit_regs = 1});
    CHECK(moo_open_memory(&reader, buffer.data, buffer.len) && moo_next(&reader, &test));
    CHECK(moo_final_register(&test, MOO_CS32) == 0x1f22u);
    CHECK(moo_register_matches(&test, MOO_CS32, 0x12341f22u));
    moo_close(&reader);

    /* Reject RMSK inside INIT. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){
        .extra_init_tag = "RMSK",
        .extra_init_data = rmsk,
        .extra_init_size = sizeof(rmsk)
    });
    CHECK(!expect_next_fail(&buffer));

    /* Reject missing RAM in INIT and FINA. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){.omit_initial_ram = 1});
    CHECK(!expect_next_fail(&buffer));

    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){.omit_final_ram = 1});
    CHECK(!expect_next_fail(&buffer));

    /* Reject invalid register bitmap. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){0});

    /* Corrupt INIT REGS bitmap high byte to 0x40 (bit 14 >= 14). */
    for (size_t offset = 0; offset + 10 < buffer.len; ++offset) {
        if (!memcmp(buffer.data + offset, "REGS", 4)) {
            buffer.data[offset + 9] = bad_bitmap[1];
            break;
        }
    }

    CHECK(!expect_next_fail(&buffer));

    /* Reject truncated META (29 and 30 bytes) in 1.1+, bad cpu_type, bad cpu_mode. */
    memset(meta, 0, sizeof(meta));
    meta[0] = 1;
    meta[2] = (uint8_t)MOO_8086;
    meta[27] = 0;
    meta[28] = 0xff;

    for (size_t meta_length = 29; meta_length <= 30; ++meta_length) {
        buf_reset(&buffer);
        build_header(&buffer, 2, 0, "8086");
        buf_chunk(&buffer, "META", meta, meta_length);
        CHECK(!expect_open_fail(&buffer));
    }

    meta[2] = 99;
    buf_reset(&buffer);
    build_header(&buffer, 2, 0, "8086");
    buf_chunk(&buffer, "META", meta, sizeof(meta));
    CHECK(!expect_open_fail(&buffer));

    meta[2] = (uint8_t)MOO_8086;
    meta[27] = 4;
    buf_reset(&buffer);
    build_header(&buffer, 2, 0, "8086");
    buf_chunk(&buffer, "META", meta, sizeof(meta));
    CHECK(!expect_open_fail(&buffer));

    meta[27] = 0;

    /* A 1.0 META ends before the extension byte. */
    buf_reset(&buffer);
    build_header(&buffer, 0, 0, "8086");
    buf_chunk(&buffer, "META", meta, 28);
    CHECK(moo_open_memory(&reader, buffer.data, buffer.len) && reader.meta.extension == 0xff);
    moo_close(&reader);

    for (size_t extension = 0; extension <= 255; ++extension) {
        meta[28] = (uint8_t)extension;
        buf_reset(&buffer);
        build_header(&buffer, 2, 0, "8086");
        buf_chunk(&buffer, "META", meta, sizeof(meta));

        if (extension <= 7 || extension == 0xff) {
            CHECK(moo_open_memory(&reader, buffer.data, buffer.len) && reader.meta.extension == extension);
            moo_close(&reader);
        } else {
            CHECK(!expect_open_fail(&buffer));
        }
    }

    /* Duplicate MOO / META / after-TEST metadata. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 0, "8086");
    build_header(&buffer, 2, 0, "8086");
    CHECK(!expect_open_fail(&buffer));

    buf_reset(&buffer);
    build_header(&buffer, 2, 0, "8086");
    buf_chunk(&buffer, "META", meta, sizeof(meta));
    buf_chunk(&buffer, "META", meta, sizeof(meta));
    CHECK(!expect_open_fail(&buffer));

    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){0});
    buf_chunk(&buffer, "META", meta, sizeof(meta));
    CHECK(moo_open_memory(&reader, buffer.data, buffer.len));
    CHECK(moo_next(&reader, &test));
    CHECK(!moo_next(&reader, &test) && reader.error);
    moo_close(&reader);

    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){0});
    buf_chunk(&buffer, "RMSK", rmsk, sizeof(rmsk));
    CHECK(moo_open_memory(&reader, buffer.data, buffer.len));
    CHECK(moo_next(&reader, &test));
    CHECK(!moo_next(&reader, &test) && reader.error);
    moo_close(&reader);

    /* Duplicate REGS / CYCL / HASH inside TEST. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){.duplicate_regs = 1});
    CHECK(!expect_next_fail(&buffer));

    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){.duplicate_cycles = 1});
    CHECK(!expect_next_fail(&buffer));

    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){.duplicate_hash = 1});
    CHECK(!expect_next_fail(&buffer));

    /* Too many tests. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 0, "8086");
    build_minimal_test(&buffer, (test_options){0});
    CHECK(!expect_next_fail(&buffer));

    /* 0xFFFFFFFF chunk length. */
    buf_reset(&buffer);
    buf_bytes(&buffer, "MOO \xff\xff\xff\xff", 8);
    CHECK(!expect_open_fail(&buffer));

    /* Duplicate INIT and FINA. */
    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){.duplicate_initial = 1});
    CHECK(!expect_next_fail(&buffer));

    buf_reset(&buffer);
    build_header(&buffer, 2, 1, "8086");
    build_minimal_test(&buffer, (test_options){.duplicate_final = 1});
    CHECK(!expect_next_fail(&buffer));

    return 0;
}

#ifdef MOO_USE_ZLIB
static int rejects_gzip(const char *path, const uint8_t *data, size_t size)
{
    moo_reader reader;
    FILE *file = moo_fopen(path, "wb");
    size_t written;
    int rejected;

    if (!file) {
        return 0;
    }

    written = fwrite(data, 1, size, file);

    if (fclose(file) != 0 || written != size) {
        return 0;
    }

    rejected = !moo_open_file(&reader, path) && reader.error != NULL;
    moo_close(&reader);
    return rejected;
}

static int check_gzip(const char *path)
{
    char temp_path[64];
    moo_reader source, reader;
    moo_test test;
    gzFile compressed = NULL;
    FILE *file = NULL;
    uint8_t *compressed_bytes = NULL;
    size_t source_size, compressed_size;
    long file_length;
    int written;
    int result = 1;

    if (!moo_open_file(&source, path)) {
        return 1;
    }

    /* Exclusive creation reserves one path for all three cases in this run. */
    for (unsigned attempt = 0; attempt < 128; ++attempt) {
        snprintf(temp_path, sizeof(temp_path), "moo_reader_test_%u.MOO.gz", attempt);
        compressed = gzopen(temp_path, "wbx");

        if (compressed) {
            break;
        }
    }

    if (!compressed) {
        moo_close(&source);
        return 1;
    }

    source_size = (size_t)(source.rest.data - source.owned) + source.rest.size;
    written = gzwrite(compressed, source.owned, (unsigned)source_size);
    moo_close(&source);

    if (gzclose(compressed) != Z_OK || written != (int)source_size) {
        goto cleanup;
    }

    if (!moo_open_file(&reader, temp_path) || !moo_next(&reader, &test) || moo_next(&reader, &test) || reader.error) {
        moo_close(&reader);
        goto cleanup;
    }

    moo_close(&reader);
    file = moo_fopen(temp_path, "rb");

    if (!file || fseek(file, 0, SEEK_END) != 0) {
        goto cleanup;
    }

    file_length = ftell(file);

    if (file_length <= 8 || fseek(file, 0, SEEK_SET) != 0) {
        goto cleanup;
    }

    compressed_size = (size_t)file_length;
    compressed_bytes = (uint8_t *)malloc(compressed_size);

    if (!compressed_bytes || fread(compressed_bytes, 1, compressed_size, file) != compressed_size) {
        goto cleanup;
    }

    fclose(file);
    file = NULL;

    /* Truncated stream, then a complete stream with a corrupted CRC. */
    if (!rejects_gzip(temp_path, compressed_bytes, compressed_size - 4)) {
        goto cleanup;
    }

    compressed_bytes[compressed_size - 8] ^= 0xffu;

    if (!rejects_gzip(temp_path, compressed_bytes, compressed_size)) {
        goto cleanup;
    }

    result = 0;

cleanup:
    if (file) {
        fclose(file);
    }

    free(compressed_bytes);
    return remove(temp_path) == 0 ? result : 1;
}
#endif

int main(int argc, char **argv)
{
    if (argc == 2) {
        return check_shared_fixture(argv[1]);
    }

    CHECK(argc == 3);
    CHECK(!check_8086(argv[1]));
    CHECK(!check_memory(argv[1]));
    CHECK(!check_386(argv[2]));
    CHECK(!check_chunk_versions());
    CHECK(!check_edge_cases());
#ifdef MOO_USE_ZLIB
    CHECK(!check_gzip(argv[1]));
#endif
    return 0;
}
