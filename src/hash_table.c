#include "hash_table.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define HT_MIN_CAPACITY ((size_t)8)

#define FNV1A_OFFSET_BASIS UINT64_C(14695981039346656037)
#define FNV1A_PRIME        UINT64_C(1099511628211)

typedef enum EntryState {
    ENTRY_EMPTY = 0,
    ENTRY_OCCUPIED,
    ENTRY_DELETED
} EntryState;

typedef struct Entry {
    char *key;
    int value;
    EntryState state;
} Entry;

struct HashTable {
    Entry *entries;
    size_t capacity;
    size_t size;
    size_t tombstones;
};

/* FNV-1a is compact and deterministic, but is not a cryptographic hash. */
static size_t hash_key(const char *key, size_t capacity)
{
    uint64_t hash = FNV1A_OFFSET_BASIS;
    const unsigned char *cursor = (const unsigned char *)key;

    while (*cursor != '\0') {
        hash ^= (uint64_t)*cursor;
        hash *= FNV1A_PRIME;
        ++cursor;
    }

    return (size_t)(hash % capacity);
}

/* Floor(capacity * 3 / 4), calculated without overflowing capacity * 3. */
static size_t max_used_before_rehash(size_t capacity)
{
    return (capacity / 4U) * 3U + ((capacity % 4U) * 3U) / 4U;
}

static char *copy_string(const char *source)
{
    size_t length = strlen(source);
    char *copy;

    if (length == SIZE_MAX) {
        return NULL;
    }

    copy = malloc(length + 1U);
    if (copy == NULL) {
        return NULL;
    }

    memcpy(copy, source, length + 1U);
    return copy;
}

/*
 * Locate a key or an insertion slot.
 *
 * The first tombstone is remembered, but probing continues until an EMPTY
 * slot or a full-table scan so a duplicate beyond a tombstone is not missed.
 * *slot is SIZE_MAX when no reusable slot exists.
 */
static void locate_key(const HashTable *table,
                       const char *key,
                       size_t *slot,
                       bool *found)
{
    size_t index = hash_key(key, table->capacity);
    size_t first_deleted = SIZE_MAX;

    *slot = SIZE_MAX;
    *found = false;

    for (size_t probes = 0; probes < table->capacity; ++probes) {
        const Entry *entry = &table->entries[index];

        if (entry->state == ENTRY_EMPTY) {
            *slot = (first_deleted != SIZE_MAX) ? first_deleted : index;
            return;
        }

        if (entry->state == ENTRY_OCCUPIED) {
            if (strcmp(entry->key, key) == 0) {
                *slot = index;
                *found = true;
                return;
            }
        } else if (entry->state == ENTRY_DELETED &&
                   first_deleted == SIZE_MAX) {
            first_deleted = index;
        }

        if (index + 1U == table->capacity) {
            index = 0;
        } else {
            ++index;
        }
    }

    *slot = first_deleted;
}

/* Rebuild the table at the same or a larger capacity, dropping tombstones. */
static HTStatus rehash(HashTable *table, size_t new_capacity)
{
    Entry *new_entries;

    if (new_capacity < table->capacity || new_capacity < table->size) {
        return HT_STATUS_INVALID_ARGUMENT;
    }

    if (new_capacity > SIZE_MAX / sizeof(*new_entries)) {
        return HT_STATUS_CAPACITY_OVERFLOW;
    }

    new_entries = calloc(new_capacity, sizeof(*new_entries));
    if (new_entries == NULL) {
        return HT_STATUS_OUT_OF_MEMORY;
    }

    for (size_t i = 0; i < table->capacity; ++i) {
        if (table->entries[i].state == ENTRY_OCCUPIED) {
            size_t index = hash_key(table->entries[i].key, new_capacity);

            while (new_entries[index].state != ENTRY_EMPTY) {
                if (index + 1U == new_capacity) {
                    index = 0;
                } else {
                    ++index;
                }
            }

            /* Transfer ownership of the existing key allocation. */
            new_entries[index] = table->entries[i];
        }
    }

    /* Keys were transferred; freeing the old array does not free those keys. */
    free(table->entries);
    table->entries = new_entries;
    table->capacity = new_capacity;
    table->tombstones = 0;

    return HT_STATUS_OK;
}

static HTStatus grow(HashTable *table)
{
    size_t new_capacity;

    if (table->capacity > SIZE_MAX / 2U) {
        return HT_STATUS_CAPACITY_OVERFLOW;
    }

    new_capacity = table->capacity * 2U;
    return rehash(table, new_capacity);
}

HashTable *ht_create(size_t initial_capacity)
{
    HashTable *table;

    if (initial_capacity == 0) {
        return NULL;
    }

    if (initial_capacity < HT_MIN_CAPACITY) {
        initial_capacity = HT_MIN_CAPACITY;
    }

    if (initial_capacity > SIZE_MAX / sizeof(Entry)) {
        return NULL;
    }

    table = malloc(sizeof(*table));
    if (table == NULL) {
        return NULL;
    }

    table->entries = calloc(initial_capacity, sizeof(*table->entries));
    if (table->entries == NULL) {
        free(table);
        return NULL;
    }

    table->capacity = initial_capacity;
    table->size = 0;
    table->tombstones = 0;

    return table;
}

void ht_destroy(HashTable *table)
{
    if (table == NULL) {
        return;
    }

    for (size_t i = 0; i < table->capacity; ++i) {
        if (table->entries[i].state == ENTRY_OCCUPIED) {
            free(table->entries[i].key);
        }
    }

    free(table->entries);
    free(table);
}

HTStatus ht_insert(HashTable *table, const char *key, int value)
{
    size_t slot;
    bool found;
    bool slot_is_empty;
    HTStatus status;
    char *key_copy;

    if (table == NULL || key == NULL) {
        return HT_STATUS_INVALID_ARGUMENT;
    }

    /* Detect duplicates before doing any potentially expensive rehash. */
    locate_key(table, key, &slot, &found);
    if (found) {
        return HT_STATUS_DUPLICATE_KEY;
    }

    key_copy = copy_string(key);
    if (key_copy == NULL) {
        return HT_STATUS_OUT_OF_MEMORY;
    }

    slot_is_empty = (slot != SIZE_MAX &&
                     table->entries[slot].state == ENTRY_EMPTY);

    /*
     * Tombstones consume probe space. If the selected slot is EMPTY and the
     * next insertion crosses the 75% used-slot threshold, either clean the
     * tombstones in place or grow if live entries alone need more room.
     */
    if (slot == SIZE_MAX ||
        (slot_is_empty &&
         table->size + table->tombstones + 1U >
             max_used_before_rehash(table->capacity))) {
        bool must_grow = (slot == SIZE_MAX ||
                          table->size + 1U >
                              max_used_before_rehash(table->capacity));

        if (must_grow) {
            status = grow(table);
        } else {
            status = rehash(table, table->capacity);
        }

        if (status != HT_STATUS_OK) {
            free(key_copy);
            return status;
        }

        /* The entry positions changed during rehash. Locate the slot again. */
        locate_key(table, key, &slot, &found);
        if (found || slot == SIZE_MAX) {
            free(key_copy);
            return found ? HT_STATUS_DUPLICATE_KEY :
                           HT_STATUS_CAPACITY_OVERFLOW;
        }
    }

    if (table->entries[slot].state == ENTRY_DELETED) {
        --table->tombstones;
    }

    table->entries[slot].key = key_copy;
    table->entries[slot].value = value;
    table->entries[slot].state = ENTRY_OCCUPIED;
    ++table->size;

    return HT_STATUS_OK;
}

HTStatus ht_get(const HashTable *table, const char *key, int *out_value)
{
    size_t slot;
    bool found;

    if (table == NULL || key == NULL || out_value == NULL) {
        return HT_STATUS_INVALID_ARGUMENT;
    }

    locate_key(table, key, &slot, &found);
    if (!found) {
        return HT_STATUS_NOT_FOUND;
    }

    *out_value = table->entries[slot].value;
    return HT_STATUS_OK;
}

HTStatus ht_remove(HashTable *table, const char *key)
{
    size_t slot;
    bool found;

    if (table == NULL || key == NULL) {
        return HT_STATUS_INVALID_ARGUMENT;
    }

    locate_key(table, key, &slot, &found);
    if (!found) {
        return HT_STATUS_NOT_FOUND;
    }

    free(table->entries[slot].key);
    table->entries[slot].key = NULL;
    table->entries[slot].value = 0;
    table->entries[slot].state = ENTRY_DELETED;
    --table->size;
    ++table->tombstones;

    return HT_STATUS_OK;
}

size_t ht_size(const HashTable *table)
{
    return (table == NULL) ? 0U : table->size;
}

size_t ht_capacity(const HashTable *table)
{
    return (table == NULL) ? 0U : table->capacity;
}

size_t ht_tombstones(const HashTable *table)
{
    return (table == NULL) ? 0U : table->tombstones;
}

double ht_load_factor(const HashTable *table)
{
    if (table == NULL || table->capacity == 0) {
        return 0.0;
    }

    return (double)table->size / (double)table->capacity;
}

const char *ht_status_string(HTStatus status)
{
    switch (status) {
    case HT_STATUS_OK:
        return "success";
    case HT_STATUS_INVALID_ARGUMENT:
        return "invalid argument";
    case HT_STATUS_OUT_OF_MEMORY:
        return "out of memory";
    case HT_STATUS_NOT_FOUND:
        return "key not found";
    case HT_STATUS_DUPLICATE_KEY:
        return "duplicate key";
    case HT_STATUS_CAPACITY_OVERFLOW:
        return "capacity limit exceeded";
    default:
        return "unknown status";
    }
}
