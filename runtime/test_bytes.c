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

static void test_json_decode_bytes(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitBytes out;
    static const unsigned char want_nul[] = { 'a', 0, 'b' };
    static const unsigned char want_e9[] = { 'c', 'a', 'f', 0xC3, 0xA9, '!' };
    static const unsigned char want_emoji[] = { 'x', 0xF0, 0x9F, 0x98, 0x80, 'y' };
    assert(arena != NULL);
    assert(orbit_json_decode_string_bytes(arena, "\"a\\u0000b\"", &out));
    assert(out.len == sizeof(want_nul));
    assert(memcmp(out.data, want_nul, sizeof(want_nul)) == 0);
    assert(orbit_json_decode_string_bytes(arena, "\"caf\\u00e9!\"", &out));
    assert(out.len == sizeof(want_e9));
    assert(memcmp(out.data, want_e9, sizeof(want_e9)) == 0);
    assert(orbit_json_decode_string_bytes(arena, "\"x\\ud83d\\ude00y\"", &out));
    assert(out.len == sizeof(want_emoji));
    assert(memcmp(out.data, want_emoji, sizeof(want_emoji)) == 0);
    assert(!orbit_json_decode_string_bytes(arena, "\"a\\u00xz\"", &out));
    assert(out.len == 0);
    assert(!orbit_json_decode_string_bytes(arena, "\"abc", &out));
    assert(!orbit_json_decode_string_bytes(arena, "\"a\" junk", &out));
}

static void test_json_field_bytes(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    static const char* json = "{\"v\":\"a\\u0000b\",\"n\":1}";
    static const unsigned char want[] = { 'a', 0, 'b' };
    OrbitBytes out;
    assert(arena != NULL);
    assert(orbit_json_field_bytes(arena, json, "v", &out));
    assert(out.len == sizeof(want));
    assert(memcmp(out.data, want, sizeof(want)) == 0);
    assert(!orbit_json_field_bytes(arena, json, "n", &out));
    assert(!orbit_json_field_bytes(arena, json, "absent", &out));
}

static void test_upload_part_nul_roundtrip(void) {
    static const char* headers =
        "Content-Type: multipart/form-data; boundary=----orbitest123\r\n";
    static const unsigned char payload[] = { 'a', 0, 'b', 0xFF };
    char body[512];
    size_t blen = 0;
    int n;
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitRequest req;
    const char* saved;
    OrbitBytes got;
    assert(arena != NULL);
    n = snprintf(body + blen, sizeof(body) - blen,
                 "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"blob.bin\"\r\n\r\n",
                 "----orbitest123");
    assert(n > 0);
    blen += (size_t)n;
    memcpy(body + blen, payload, sizeof(payload));
    blen += sizeof(payload);
    n = snprintf(body + blen, sizeof(body) - blen, "\r\n--%s--\r\n", "----orbitest123");
    assert(n > 0);
    blen += (size_t)n;
    memset(&req, 0, sizeof(req));
    req.headers = (char*)headers;
    req.headers_len = strlen(headers);
    req.body = body;
    req.body_len = blen;
    remove("./blob.bin");
    saved = orbit_file_upload_save(arena, &req, "file", ".");
    assert(saved != NULL && *saved != '\0');
    assert(orbit_file_read_bytes(arena, saved, &got));
    assert(got.len == sizeof(payload));
    assert(memcmp(got.data, payload, sizeof(payload)) == 0);
    remove(saved);
}

/* An arena whose allocation now fails through alloc_try: a low ceiling
 * makes the next segment commit fail, so the result variants answer
 * Err(OUT_OF_MEMORY) instead of aborting through the OOM handler. */
static OrbitArena* exhausted_arena(void) {
    OrbitArena* a = orbit_arena_create(1024);
    assert(a != NULL);
    a->max_rule = 8192;
    while (orbit_alloc_try(a, 64) != NULL) {
    }
    return a;
}

static void test_result_variants_ok_and_guards(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitResult r;
    assert(arena != NULL);
    r = orbit_string_slice_result(arena, "hello", 1, 4);
    assert(r.ok && strcmp((const char*)r.value, "ell") == 0);
    r = orbit_string_slice_result(arena, "hello", 2, 2);
    assert(r.ok && strcmp((const char*)r.value, "") == 0);
    r = orbit_string_slice_result(arena, NULL, 0, 1);
    assert(!r.ok && r.error_code == ORBIT_ERR_NULL_PTR);
    r = orbit_string_concat_result(arena, "ab", "cd");
    assert(r.ok && strcmp((const char*)r.value, "abcd") == 0);
    r = orbit_string_concat_result(arena, "ab", NULL);
    assert(!r.ok && r.error_code == ORBIT_ERR_NULL_PTR);
    r = orbit_int_to_string_result(arena, 42);
    assert(r.ok && strcmp((const char*)r.value, "42") == 0);
    r = orbit_int_to_string_result(NULL, 42);
    assert(!r.ok && r.error_code == ORBIT_ERR_NULL_PTR);
}

static void test_result_variants_oom(void) {
    OrbitArena* a = exhausted_arena();
    OrbitResult r;
    r = orbit_string_slice_result(a, "hello world, this is long", 0, 20);
    assert(!r.ok && r.error_code == ORBIT_ERR_OUT_OF_MEMORY);
    r = orbit_string_concat_result(a, "hello ", "world");
    assert(!r.ok && r.error_code == ORBIT_ERR_OUT_OF_MEMORY);
    r = orbit_int_to_string_result(a, 42);
    assert(!r.ok && r.error_code == ORBIT_ERR_OUT_OF_MEMORY);
    orbit_arena_destroy(a);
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
    RUN_TEST(test_json_decode_bytes);
    RUN_TEST(test_json_field_bytes);
    RUN_TEST(test_upload_part_nul_roundtrip);
    RUN_TEST(test_result_variants_ok_and_guards);
    RUN_TEST(test_result_variants_oom);
    printf("All 10 Orbit runtime bytes tests PASSED successfully!\n");
    return 0;
}
