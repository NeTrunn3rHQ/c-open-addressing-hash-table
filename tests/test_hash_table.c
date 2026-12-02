#include "hash_table.h"

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "  FAIL at %s:%d: %s\n", __FILE__, __LINE__,      \
                    #condition);                                               \
            return false;                                                      \
        }                                                                       \
    } while (0)

static uint64_t test_fnv1a(const char *key)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    const unsigned char *cursor = (const unsigned char *)key;

    while (*cursor != '\0') {
        hash ^= (uint64_t)*cursor;
        hash *= UINT64_C(1099511628211);
        ++cursor;
    }

    return hash;
}

static bool test_basic_operations(void)
{
    HashTable *table = ht_create(8);
    int value = -1;

    CHECK(table != NULL);
    CHECK(ht_capacity(table) == 8U);
    CHECK(ht_size(table) == 0U);
    CHECK(ht_insert(table, "alpha", 10) == HT_STATUS_OK);
    CHECK(ht_insert(table, "beta", 20) == HT_STATUS_OK);
    CHECK(ht_size(table) == 2U);
    CHECK(ht_get(table, "alpha", &value) == HT_STATUS_OK);
    CHECK(value == 10);
    CHECK(ht_insert(table, "alpha", 99) == HT_STATUS_DUPLICATE_KEY);
    CHECK(ht_get(table, "alpha", &value) == HT_STATUS_OK);
    CHECK(value == 10);
    CHECK(ht_remove(table, "alpha") == HT_STATUS_OK);
    CHECK(ht_get(table, "alpha", &value) == HT_STATUS_NOT_FOUND);
    CHECK(ht_remove(table, "alpha") == HT_STATUS_NOT_FOUND);
    CHECK(ht_size(table) == 1U);

    /* A duplicate at the threshold must not trigger an unnecessary resize. */
    for (size_t i = 0; i < 5U; ++i) {
        char key[24];
        (void)snprintf(key, sizeof(key), "threshold-%zu", i);
        CHECK(ht_insert(table, key, (int)i) == HT_STATUS_OK);
    }
    CHECK(ht_capacity(table) == 8U);
    CHECK(ht_insert(table, "threshold-0", 999) == HT_STATUS_DUPLICATE_KEY);
    CHECK(ht_capacity(table) == 8U);

    ht_destroy(table);
    return true;
}

static bool test_key_copy_and_edge_values(void)
{
    HashTable *table = ht_create(4);
    char mutable_key[32] = "owned-copy";
    int value = 0;

    CHECK(table != NULL);
    CHECK(ht_capacity(table) >= 8U);
    CHECK(ht_insert(table, mutable_key, INT_MIN) == HT_STATUS_OK);
    strcpy(mutable_key, "overwritten");
    CHECK(ht_get(table, "owned-copy", &value) == HT_STATUS_OK);
    CHECK(value == INT_MIN);
    CHECK(ht_insert(table, "", INT_MAX) == HT_STATUS_OK);
    CHECK(ht_get(table, "", &value) == HT_STATUS_OK);
    CHECK(value == INT_MAX);

    ht_destroy(table);
    return true;
}

static bool test_collision_wraparound_and_tombstones(void)
{
    enum { CAPACITY = 64, COLLISION_COUNT = 4 };
    HashTable *table = ht_create(CAPACITY);
    char colliding_keys[COLLISION_COUNT][32];
    size_t matches = 0;
    int value = 0;

    CHECK(table != NULL);

    /* Find four keys whose initial bucket is the final slot (63). */
    for (size_t candidate = 0; matches < COLLISION_COUNT; ++candidate) {
        char key[32];
        (void)snprintf(key, sizeof(key), "collision-%zu", candidate);

        if ((size_t)(test_fnv1a(key) % CAPACITY) == CAPACITY - 1U) {
            (void)snprintf(colliding_keys[matches],
                           sizeof(colliding_keys[matches]), "%s", key);
            ++matches;
        }

        CHECK(candidate < 100000U);
    }

    for (size_t i = 0; i < 3U; ++i) {
        CHECK(ht_insert(table, colliding_keys[i], (int)(100U + i)) ==
              HT_STATUS_OK);
    }

    /* The three keys share bucket 63, probing across 63 -> 0 -> 1. */
    CHECK(ht_get(table, colliding_keys[0], &value) == HT_STATUS_OK);
    CHECK(value == 100);
    CHECK(ht_get(table, colliding_keys[1], &value) == HT_STATUS_OK);
    CHECK(value == 101);
    CHECK(ht_get(table, colliding_keys[2], &value) == HT_STATUS_OK);
    CHECK(value == 102);

    CHECK(ht_remove(table, colliding_keys[1]) == HT_STATUS_OK);
    CHECK(ht_tombstones(table) == 1U);

    /* A duplicate beyond a tombstone must still be detected. */
    CHECK(ht_insert(table, colliding_keys[2], 999) ==
          HT_STATUS_DUPLICATE_KEY);
    CHECK(ht_tombstones(table) == 1U);

    /* This colliding key reuses the first tombstone in the probe chain. */
    CHECK(ht_insert(table, colliding_keys[3], 777) == HT_STATUS_OK);
    CHECK(ht_tombstones(table) == 0U);
    CHECK(ht_get(table, colliding_keys[2], &value) == HT_STATUS_OK);
    CHECK(value == 102);
    CHECK(ht_get(table, colliding_keys[3], &value) == HT_STATUS_OK);
    CHECK(value == 777);

    ht_destroy(table);
    return true;
}

static bool test_automatic_growth_and_data_preservation(void)
{
    enum { ITEM_COUNT = 1500 };
    HashTable *table = ht_create(8);
    char key[40];
    int value = 0;

    CHECK(table != NULL);

    for (size_t i = 0; i < ITEM_COUNT; ++i) {
        (void)snprintf(key, sizeof(key), "record-%zu", i);
        CHECK(ht_insert(table, key, (int)(i * 3U)) == HT_STATUS_OK);
    }

    CHECK(ht_size(table) == ITEM_COUNT);
    CHECK(ht_capacity(table) > 8U);

    for (size_t i = 0; i < ITEM_COUNT; ++i) {
        (void)snprintf(key, sizeof(key), "record-%zu", i);
        CHECK(ht_get(table, key, &value) == HT_STATUS_OK);
        CHECK(value == (int)(i * 3U));
    }

    CHECK(ht_load_factor(table) < 0.76);

    ht_destroy(table);
    return true;
}

static bool test_tombstone_cleanup_during_growth(void)
{
    HashTable *table = ht_create(8);
    char key[40];
    int value = 0;

    CHECK(table != NULL);

    for (size_t i = 0; i < 6U; ++i) {
        (void)snprintf(key, sizeof(key), "cleanup-%zu", i);
        CHECK(ht_insert(table, key, (int)i) == HT_STATUS_OK);
    }

    CHECK(ht_capacity(table) == 8U);

    for (size_t i = 0; i < 3U; ++i) {
        (void)snprintf(key, sizeof(key), "cleanup-%zu", i);
        CHECK(ht_remove(table, key) == HT_STATUS_OK);
    }

    CHECK(ht_size(table) == 3U);
    CHECK(ht_tombstones(table) == 3U);

    /* Force growth; rehash must discard all tombstones and retain live keys. */
    for (size_t i = 0; i < 20U; ++i) {
        (void)snprintf(key, sizeof(key), "growth-%zu", i);
        CHECK(ht_insert(table, key, (int)(100U + i)) == HT_STATUS_OK);
    }

    CHECK(ht_capacity(table) > 8U);
    CHECK(ht_tombstones(table) == 0U);

    for (size_t i = 3U; i < 6U; ++i) {
        (void)snprintf(key, sizeof(key), "cleanup-%zu", i);
        CHECK(ht_get(table, key, &value) == HT_STATUS_OK);
        CHECK(value == (int)i);
    }

    for (size_t i = 0; i < 3U; ++i) {
        (void)snprintf(key, sizeof(key), "cleanup-%zu", i);
        CHECK(ht_get(table, key, &value) == HT_STATUS_NOT_FOUND);
    }

    ht_destroy(table);
    return true;
}

static bool test_same_capacity_tombstone_cleanup(void)
{
    enum { CAPACITY = 8, LIVE_KEYS = 6 };
    HashTable *table = ht_create(CAPACITY);
    char keys[LIVE_KEYS][32];
    bool used_buckets[CAPACITY] = {false};
    char cleanup_key[32] = "";
    size_t unique_count = 0;
    int value = 0;

    CHECK(table != NULL);

    /* Pick six keys with distinct home buckets; each initially occupies home. */
    for (size_t candidate = 0;
         unique_count < LIVE_KEYS && candidate < 100000U;
         ++candidate) {
        char candidate_key[32];
        size_t bucket;

        (void)snprintf(candidate_key, sizeof(candidate_key),
                       "home-%zu", candidate);
        bucket = (size_t)(test_fnv1a(candidate_key) % CAPACITY);

        if (!used_buckets[bucket]) {
            (void)snprintf(keys[unique_count], sizeof(keys[unique_count]),
                           "%s", candidate_key);
            used_buckets[bucket] = true;
            ++unique_count;
        }
    }
    CHECK(unique_count == LIVE_KEYS);

    for (size_t i = 0; i < LIVE_KEYS; ++i) {
        CHECK(ht_insert(table, keys[i], (int)i) == HT_STATUS_OK);
    }
    CHECK(ht_capacity(table) == CAPACITY);

    CHECK(ht_remove(table, keys[0]) == HT_STATUS_OK);
    CHECK(ht_tombstones(table) == 1U);

    /* Find a key whose initial bucket is one of the two never-used buckets. */
    bool found_empty_home = false;
    for (size_t candidate = 0; candidate < 100000U; ++candidate) {
        size_t bucket;
        (void)snprintf(cleanup_key, sizeof(cleanup_key),
                       "clean-%zu", candidate);
        bucket = (size_t)(test_fnv1a(cleanup_key) % CAPACITY);
        if (!used_buckets[bucket]) {
            found_empty_home = true;
            break;
        }
    }
    CHECK(found_empty_home);

    /* Used slots are at threshold (6); this empty-slot insert triggers cleanup. */
    CHECK(ht_insert(table, cleanup_key, 888) == HT_STATUS_OK);
    CHECK(ht_capacity(table) == CAPACITY);
    CHECK(ht_tombstones(table) == 0U);
    CHECK(ht_size(table) == LIVE_KEYS);

    CHECK(ht_get(table, keys[0], &value) == HT_STATUS_NOT_FOUND);
    for (size_t i = 1; i < LIVE_KEYS; ++i) {
        CHECK(ht_get(table, keys[i], &value) == HT_STATUS_OK);
        CHECK(value == (int)i);
    }
    CHECK(ht_get(table, cleanup_key, &value) == HT_STATUS_OK);
    CHECK(value == 888);

    ht_destroy(table);
    return true;
}

static bool test_deterministic_model_based_operations(void)
{
    enum { KEY_COUNT = 96, OPERATION_COUNT = 12000 };
    HashTable *table = ht_create(8);
    bool present[KEY_COUNT] = {false};
    int expected_values[KEY_COUNT] = {0};
    char key[32];
    uint32_t random_state = UINT32_C(0xC0FFEE);
    size_t expected_size = 0;

    CHECK(table != NULL);

    for (size_t operation = 0; operation < OPERATION_COUNT; ++operation) {
        size_t key_index;
        unsigned int operation_kind;
        int value;

        /* Fixed-seed LCG: reproducible across test runs. */
        random_state = random_state * UINT32_C(1664525) +
                       UINT32_C(1013904223);
        key_index = (size_t)(random_state % KEY_COUNT);
        operation_kind = (unsigned int)((random_state >> 16U) % 3U);
        value = (int)(random_state & UINT32_C(0x7fffffff));
        (void)snprintf(key, sizeof(key), "model-%zu", key_index);

        if (operation_kind == 0U) {
            HTStatus status = ht_insert(table, key, value);
            if (present[key_index]) {
                CHECK(status == HT_STATUS_DUPLICATE_KEY);
            } else {
                CHECK(status == HT_STATUS_OK);
                present[key_index] = true;
                expected_values[key_index] = value;
                ++expected_size;
            }
        } else if (operation_kind == 1U) {
            HTStatus status = ht_remove(table, key);
            if (present[key_index]) {
                CHECK(status == HT_STATUS_OK);
                present[key_index] = false;
                --expected_size;
            } else {
                CHECK(status == HT_STATUS_NOT_FOUND);
            }
        } else {
            int actual_value = INT_MIN;
            HTStatus status = ht_get(table, key, &actual_value);
            if (present[key_index]) {
                CHECK(status == HT_STATUS_OK);
                CHECK(actual_value == expected_values[key_index]);
            } else {
                CHECK(status == HT_STATUS_NOT_FOUND);
                CHECK(actual_value == INT_MIN);
            }
        }

        CHECK(ht_size(table) == expected_size);
    }

    /* Reconcile the complete table against the reference model. */
    for (size_t i = 0; i < KEY_COUNT; ++i) {
        int actual_value = 0;
        (void)snprintf(key, sizeof(key), "model-%zu", i);
        if (present[i]) {
            CHECK(ht_get(table, key, &actual_value) == HT_STATUS_OK);
            CHECK(actual_value == expected_values[i]);
        } else {
            CHECK(ht_get(table, key, &actual_value) == HT_STATUS_NOT_FOUND);
        }
    }

    ht_destroy(table);
    return true;
}

static bool test_invalid_arguments_and_status_strings(void)
{
    HashTable *table = ht_create(8);
    int value = 12345;

    CHECK(table != NULL);
    CHECK(ht_create(0) == NULL);
    CHECK(ht_insert(NULL, "key", 1) == HT_STATUS_INVALID_ARGUMENT);
    CHECK(ht_insert(table, NULL, 1) == HT_STATUS_INVALID_ARGUMENT);
    CHECK(ht_get(NULL, "key", &value) == HT_STATUS_INVALID_ARGUMENT);
    CHECK(ht_get(table, NULL, &value) == HT_STATUS_INVALID_ARGUMENT);
    CHECK(ht_get(table, "key", NULL) == HT_STATUS_INVALID_ARGUMENT);
    CHECK(ht_remove(NULL, "key") == HT_STATUS_INVALID_ARGUMENT);
    CHECK(ht_remove(table, NULL) == HT_STATUS_INVALID_ARGUMENT);
    CHECK(ht_get(table, "missing", &value) == HT_STATUS_NOT_FOUND);
    CHECK(value == 12345);
    CHECK(strcmp(ht_status_string(HT_STATUS_OK), "success") == 0);
    CHECK(strcmp(ht_status_string((HTStatus)999), "unknown status") == 0);
    CHECK(ht_size(NULL) == 0U);
    CHECK(ht_capacity(NULL) == 0U);
    CHECK(ht_tombstones(NULL) == 0U);
    CHECK(ht_load_factor(NULL) == 0.0);

    ht_destroy(table);
    ht_destroy(NULL);
    return true;
}

typedef bool (*TestFunction)(void);

typedef struct TestCase {
    const char *name;
    TestFunction function;
} TestCase;

int main(void)
{
    const TestCase tests[] = {
        {"basic insert/get/remove and duplicate handling", test_basic_operations},
        {"key ownership and integer edge values", test_key_copy_and_edge_values},
        {"collisions, wraparound probing, and tombstones",
         test_collision_wraparound_and_tombstones},
        {"automatic growth and data preservation",
         test_automatic_growth_and_data_preservation},
        {"tombstone cleanup during growth",
         test_tombstone_cleanup_during_growth},
        {"same-capacity tombstone cleanup",
         test_same_capacity_tombstone_cleanup},
        {"deterministic model-based operation sequence",
         test_deterministic_model_based_operations},
        {"invalid arguments and status reporting",
         test_invalid_arguments_and_status_strings}
    };
    size_t passed = 0;
    const size_t test_count = sizeof(tests) / sizeof(tests[0]);

    for (size_t i = 0; i < test_count; ++i) {
        printf("[ RUN      ] %s\n", tests[i].name);
        if (tests[i].function()) {
            ++passed;
            printf("[       OK ] %s\n", tests[i].name);
        } else {
            printf("[  FAILED  ] %s\n", tests[i].name);
        }
    }

    printf("\n%zu/%zu test groups passed.\n", passed, test_count);
    return (passed == test_count) ? 0 : 1;
}
