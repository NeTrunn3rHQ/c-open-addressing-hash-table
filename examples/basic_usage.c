#include "hash_table.h"

#include <stdio.h>

int main(void)
{
    HashTable *table = ht_create(8);
    int value;
    HTStatus status;

    if (table == NULL) {
        fprintf(stderr, "Could not create hash table.\n");
        return 1;
    }

    status = ht_insert(table, "kernel", 0x8664);
    if (status != HT_STATUS_OK) {
        fprintf(stderr, "Insert failed: %s\n", ht_status_string(status));
        ht_destroy(table);
        return 1;
    }

    status = ht_insert(table, "driver", 42);
    if (status != HT_STATUS_OK) {
        fprintf(stderr, "Insert failed: %s\n", ht_status_string(status));
        ht_destroy(table);
        return 1;
    }

    status = ht_get(table, "kernel", &value);
    if (status == HT_STATUS_OK) {
        printf("kernel = 0x%x\n", (unsigned int)value);
    } else {
        fprintf(stderr, "Lookup failed: %s\n", ht_status_string(status));
    }

    printf("size: %zu, capacity: %zu, load factor: %.2f\n",
           ht_size(table), ht_capacity(table), ht_load_factor(table));

    status = ht_remove(table, "driver");
    if (status != HT_STATUS_OK) {
        fprintf(stderr, "Remove failed: %s\n", ht_status_string(status));
    }

    ht_destroy(table);
    return 0;
}
