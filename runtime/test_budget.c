/**
 * @file  test_budget.c
 * @brief Source-declared route budgets (REPRESENTATION.md Phase B):
 *        registration caps the request lease, and the ledger records
 *        declared vs consumed with a breach count.
 *
 * The deterministic admission clock (ORBIT_ADMISSION_TEST) makes the
 * deadline assertion exact. Conventions follow runtime/test_admission.c.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "crt_compat.h"
#include <stdint.h>

#include "runtime.h"

uint64_t orbit_admission_test_now_ns = 1000000000ULL; /* t0 = 1s */

#define RUN_TEST(name) \
    do { \
        printf("Running test: %s... ", #name); \
        fflush(stdout); \
        name(); \
        printf("PASSED\n"); \
        fflush(stdout); \
    } while (0)

static OrbitAdmissionConfig make_cfg(void) {
    OrbitAdmissionConfig c;
    memset(&c, 0, sizeof(c));
    c.pool_size = 512;
    c.rate_limit = 1000000;
    c.window_ms = 1000;
    c.burst = 1000000;
    c.ban_threshold = 200;
    c.score_increment = 10;
    c.score_decay = 1;
    c.enabled = true;
    return c;
}

static OrbitLedgerEntry* find_slot(const char* method, const char* path) {
    int i = 0;
    while (i < ORBIT_LEDGER_MAX) {
        if (orbit_ledger_table[i].used &&
            strcmp(orbit_ledger_table[i].method, method) == 0 &&
            strcmp(orbit_ledger_table[i].path, path) == 0) {
            return &orbit_ledger_table[i];
        }
        i++;
    }
    return NULL;
}

static void test_budget_caps_the_lease(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitAdmissionLease* lease;
    assert(arena != NULL);
    orbit_admission_reset();
    orbit_admission_init(make_cfg());
    orbit_admission_register_route_budget("GET", "/items/:id", 5000, 4096, 2);
    lease = orbit_admission_lease_create_for_route("/items/42", "GET", arena);
    assert(lease != NULL);
    assert(lease->arena_limit == 4096);
    assert(lease->db_queries_limit == 2);
    assert(lease->deadline_ns == orbit_admission_test_now_ns + 5000ULL * 1000ULL);
    orbit_admission_lease_destroy(lease);
    /* An unbudgeted route keeps the default lease shape. */
    lease = orbit_admission_lease_create_for_route("/other", "GET", arena);
    assert(lease != NULL);
    assert(lease->arena_limit == 16 * 1024 * 1024);
    assert(lease->db_queries_limit == 10);
    orbit_admission_lease_destroy(lease);
    orbit_arena_destroy(arena);
}

/* An unset kind (-1) leaves that lease dimension at its default. */
static void test_budget_unset_kinds_keep_defaults(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitAdmissionLease* lease;
    assert(arena != NULL);
    orbit_admission_reset();
    orbit_admission_init(make_cfg());
    orbit_admission_register_route_budget("GET", "/partial", -1, 8192, -1);
    lease = orbit_admission_lease_create_for_route("/partial", "GET", arena);
    assert(lease != NULL);
    assert(lease->arena_limit == 8192);
    assert(lease->db_queries_limit == 10);
    assert(lease->deadline_ns == orbit_admission_test_now_ns + 500ULL * 1000000ULL);
    orbit_admission_lease_destroy(lease);
    orbit_arena_destroy(arena);
}

static void test_ledger_records_breach(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitLedgerEntry* e;
    orbit_string json;
    uint64_t t0;
    int idx;
    assert(arena != NULL);
    orbit_admission_reset();
    orbit_admission_init(make_cfg());
    orbit_admission_register_route_budget("GET", "/ledger-items/:id", 5000, 4096, 2);
    idx = orbit_ledger_enter("GET", "/ledger-items/7");
    assert(idx >= 0);
    e = find_slot("GET", "/ledger-items/7");
    assert(e != NULL);
    assert(e->budget_time_us == 5000);
    assert(e->budget_mem_bytes == 4096);
    assert(e->budget_db_ops == 2);
    t0 = orbit_ledger_db_begin();
    orbit_ledger_db_end(t0);
    t0 = orbit_ledger_db_begin();
    orbit_ledger_db_end(t0);
    t0 = orbit_ledger_db_begin();
    orbit_ledger_db_end(t0);
    /* 6000 us on the 2.5 GHz basis (cycles / 2500) over a 5000 us budget,
     * and 3 begun DB operations over a budget of 2: one request, one
     * breach, however many kinds it broke. */
    orbit_ledger_exit(idx, 6000ULL * 2500ULL, arena);
    assert(e->db_ops == 3);
    assert(e->breaches == 1);
    json = orbit_ledger_json(arena);
    assert(json != NULL);
    assert(strstr(json, "\"budget_time_us\":5000") != NULL);
    assert(strstr(json, "\"budget_mem_bytes\":4096") != NULL);
    assert(strstr(json, "\"budget_db_ops\":2") != NULL);
    assert(strstr(json, "\"db_ops\":3") != NULL);
    assert(strstr(json, "\"breaches\":1") != NULL);
    orbit_arena_destroy(arena);
}

static void test_ledger_no_budget_no_breach(void) {
    OrbitArena* arena = orbit_arena_create(65536);
    OrbitLedgerEntry* e;
    uint64_t t0;
    int idx;
    assert(arena != NULL);
    orbit_admission_reset();
    orbit_admission_init(make_cfg());
    idx = orbit_ledger_enter("GET", "/free");
    assert(idx >= 0);
    t0 = orbit_ledger_db_begin();
    orbit_ledger_db_end(t0);
    orbit_ledger_exit(idx, 6000ULL * 2500ULL, arena);
    e = find_slot("GET", "/free");
    assert(e != NULL);
    assert(e->budget_db_ops == -1);
    assert(e->db_ops == 1);
    assert(e->breaches == 0);
    orbit_arena_destroy(arena);
}

int main(void) {
    printf("=== Orbit runtime route-budget tests ===\n");
    fflush(stdout);
    RUN_TEST(test_budget_caps_the_lease);
    RUN_TEST(test_budget_unset_kinds_keep_defaults);
    RUN_TEST(test_ledger_records_breach);
    RUN_TEST(test_ledger_no_budget_no_breach);
    printf("All 4 Orbit runtime route-budget tests PASSED successfully!\n");
    return 0;
}
