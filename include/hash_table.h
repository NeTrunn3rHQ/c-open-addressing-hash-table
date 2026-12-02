#ifndef HASH_TABLE_H
#define HASH_TABLE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * An opaque string-to-int hash table.
 * The implementation owns copies of inserted keys.
 */
typedef struct HashTable HashTable;

typedef enum HTStatus {
    HT_STATUS_OK = 0,
    HT_STATUS_INVALID_ARGUMENT,
    HT_STATUS_OUT_OF_MEMORY,
    HT_STATUS_NOT_FOUND,
    HT_STATUS_DUPLICATE_KEY,
    HT_STATUS_CAPACITY_OVERFLOW
} HTStatus;

/*
 * Create a hash table.
 *
 * initial_capacity must be greater than zero. Capacities smaller than the
 * implementation's minimum are rounded up. Returns NULL on invalid input or
 * allocation failure.
 */
HashTable *ht_create(size_t initial_capacity);

/* Destroy a table and all keys owned by it. Passing NULL is safe. */
void ht_destroy(HashTable *table);

/*
 * Insert key/value. The table stores its own copy of key.
 * Returns HT_STATUS_DUPLICATE_KEY if key already exists; existing values are
 * never overwritten. The table grows or removes tombstones automatically.
 */
HTStatus ht_insert(HashTable *table, const char *key, int value);

/*
 * Retrieve a value. On success, writes it to out_value. On failure,
 * out_value is left unchanged.
 */
HTStatus ht_get(const HashTable *table, const char *key, int *out_value);

/* Remove a key. Returns HT_STATUS_NOT_FOUND when it is absent. */
HTStatus ht_remove(HashTable *table, const char *key);

/* Read-only metadata accessors. They return zero for a NULL table. */
size_t ht_size(const HashTable *table);
size_t ht_capacity(const HashTable *table);
size_t ht_tombstones(const HashTable *table);
double ht_load_factor(const HashTable *table);

/* Return a static, human-readable description of a status value. */
const char *ht_status_string(HTStatus status);

#ifdef __cplusplus
}
#endif

#endif /* HASH_TABLE_H */
