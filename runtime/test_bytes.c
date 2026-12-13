/**
 * @file  test_bytes.c
 * @brief Phase A of the representation change (docs/internals/REPRESENTATION.md):
 *        length-delimited byte values that carry embedded NULs, and a file
 *        read whose failure is distinguishable from an empty file.
 *
 * Conventions follow runtime/test_file.c.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "crt_compat.h"
#include <stdint.h>

#include "runtime.h"

/* See RUN_TEST in test_file.c: flush so a crash names its test in the log. */
#define RUN_TEST(name) \
    do { \
        printf("Running test: %s... ", #name); \
        fflush(stdout); \
        name(); \
        printf("PASSED\n"); \
        fflush(stdout); \
    } while (0)

static const char* TEST_PATH = "test_bytes_tmp.bin";

static void test_view_and_equal(void) {
    static const unsigned char a[] = { 'a', 0, 'b', 0 };
    static const unsigned char b[] = { 'a', 0, 'b', 0 };
    static const unsigned char c[] = { 'a', 0, 'c', 0 };
    OrbitBytes va = orbit_bytes_from(a, sizeof(a));
    OrbitBytes vb = orbit_bytes_from(b, sizeof(b));
    OrbitBytes vc = orbit_bytes_from(c, sizeof(c));
    OrbitBytes empty = orbit_bytes_from(NULL, 9);
    assert(empty.data == NULL);
    assert(empty.len == 0);
    assert(orbit_bytes_equal(va, vb));
    assert(!orbit_bytes_equal(va, vc));
    assert(!orbit_bytes_equal(va, empty));
    assert(orbit_bytes_equal(empty, orbit_bytes_from(NULL, 0)));
}

static void test_copy_preserves_nuls(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    unsigned char src[] = { 'a', 0, 'b', 0, 0xff, 0 };
    OrbitBytes copy;
    assert(arena != NULL);
    assert(orbit_bytes_copy(arena, src, sizeof(src), &copy));
    assert(copy.len == sizeof(src));
    assert(memcmp(copy.data, src, sizeof(src)) == 0);
    src[0] = 'z';
    assert(copy.data[0] == 'a');
    assert(!orbit_bytes_copy(arena, NULL, 3, &copy));
    assert(!orbit_bytes_copy(arena, src, sizeof(src), NULL));
    assert(orbit_bytes_copy(arena, NULL, 0, &copy));
    assert(copy.len == 0);
}

static void test_file_roundtrip_nuls(void) {
    static const unsigned char payload[] = { 'a', 0, 'b', 0, 0xff, 0, 'z' };
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitBytes got;
    FILE* f;
    assert(arena != NULL);
    f = orbit_fopen(TEST_PATH, "wb");
    assert(f != NULL);
    assert(fwrite(payload, 1, sizeof(payload), f) == sizeof(payload));
    fclose(f);
    assert(orbit_file_read_bytes(arena, TEST_PATH, &got));
    assert(got.len == sizeof(payload));
    assert(memcmp(got.data, payload, sizeof(payload)) == 0);
    remove(TEST_PATH);
}

static void test_file_empty_is_success(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitBytes got;
    FILE* f;
    assert(arena != NULL);
    f = orbit_fopen(TEST_PATH, "wb");
    assert(f != NULL);
    fclose(f);
    assert(orbit_file_read_bytes(arena, TEST_PATH, &got));
    assert(got.len == 0);
    remove(TEST_PATH);
}

static void test_file_missing_is_failure(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitBytes got;
    assert(arena != NULL);
    assert(!orbit_file_read_bytes(arena, "definitely_not_here_bytes.bin", &got));
    assert(got.len == 0);
}

int main(void) {
    printf("=== Orbit runtime bytes tests ===\n");
    fflush(stdout);
    RUN_TEST(test_view_and_equal);
    RUN_TEST(test_copy_preserves_nuls);
    RUN_TEST(test_file_roundtrip_nuls);
    RUN_TEST(test_file_empty_is_success);
    RUN_TEST(test_file_missing_is_failure);
    printf("All 5 Orbit runtime bytes tests PASSED successfully!\n");
    return 0;
}
