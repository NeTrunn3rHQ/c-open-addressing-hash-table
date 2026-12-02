# Open-Addressing Hash Table in C

A small C11 hash table that maps owned string keys to `int` values using
**open addressing, linear probing, tombstones, and automatic rehashing**.

The project is designed to make the data structure's memory ownership and
collision-resolution behavior explicit. It includes a public API, an isolated
implementation, a standalone test suite, a usage example, and design notes.

## Features

- String keys and integer values.
- Open addressing with linear probing and wraparound.
- FNV-1a 64-bit hash function.
- Duplicate-key detection without overwriting existing values.
- Deletion through tombstones, preserving probe chains.
- Reuse of deleted slots during insertion.
- Automatic capacity growth when live entries require more space.
- Same-capacity rehashing when tombstones consume too much probe space.
- Overflow checks around allocation sizes and capacity growth.
- Explicit status codes and an opaque public `HashTable` type.
- Key ownership: inserted keys are copied and released by the table.
- Tests for collisions, wraparound, deletion, tombstone handling, resizing,
  input validation, and key ownership.

## Repository layout

```text
.
├── .github/
│   └── workflows/
│       └── ci.yml
├── docs/
│   └── DESIGN.md
├── examples/
│   └── basic_usage.c
├── include/
│   └── hash_table.h
├── src/
│   └── hash_table.c
├── tests/
│   └── test_hash_table.c
├── .gitignore
├── Makefile
└── README.md
```

## Requirements

- A C11 compiler (GCC or Clang).
- GNU Make for the provided build targets.

## Build and run

Run the test suite and usage example:

```sh
make
```

Run only the tests:

```sh
make test
```

Build and run the tests with AddressSanitizer and UndefinedBehaviorSanitizer:

```sh
make sanitize
```

Remove generated binaries:

```sh
make clean
```

The default build uses strict diagnostics (`-Wall -Wextra -Wpedantic -Werror`).
The sanitizer target requires a compiler/runtime that supports both sanitizers.

## API example

```c
#include "hash_table.h"
#include <stdio.h>

int main(void)
{
    HashTable *table = ht_create(8);
    int value;

    if (table == NULL) {
        return 1;
    }

    if (ht_insert(table, "kernel", 0x8664) != HT_STATUS_OK) {
        ht_destroy(table);
        return 1;
    }

    if (ht_get(table, "kernel", &value) == HT_STATUS_OK) {
        printf("architecture: 0x%x\n", (unsigned int)value);
    }

    ht_destroy(table);
    return 0;
}
```

See [`examples/basic_usage.c`](examples/basic_usage.c) for a complete compiled
example and [`include/hash_table.h`](include/hash_table.h) for API declarations
and return-value documentation.

## API summary

| Function | Purpose |
|---|---|
| `ht_create(capacity)` | Allocate and initialize a table. |
| `ht_destroy(table)` | Free the table and all keys it owns. |
| `ht_insert(table, key, value)` | Insert a new key/value pair; reject duplicates. |
| `ht_get(table, key, &value)` | Retrieve a value without modifying the table. |
| `ht_remove(table, key)` | Remove a key using a tombstone. |
| `ht_size(table)` | Return the number of live entries. |
| `ht_capacity(table)` | Return the number of slots. |
| `ht_tombstones(table)` | Return the number of deleted slots. |
| `ht_load_factor(table)` | Return `size / capacity`. |

Operations return an `HTStatus`. Use `ht_status_string()` to obtain a readable
description. `HT_STATUS_DUPLICATE_KEY` is distinct from `HT_STATUS_NOT_FOUND`.

## Design overview

### Collision resolution

A key is mapped to an initial slot using FNV-1a. If the slot is occupied by a
different key, the implementation checks the next slot. Probing wraps around
at the end of the array and stops at an empty slot, a matching key, or after a
full-table scan.

### Deletion and tombstones

A removed slot becomes `DELETED`, not `EMPTY`. Marking it empty could make a
later key in the same probe chain unreachable. Lookups therefore continue
through deleted slots, while insertions remember the first tombstone as a
possible reuse location.

### Automatic rehashing

The table monitors live entries plus tombstones. When an insertion would push
used slots beyond the 75% threshold, it either doubles the capacity or rebuilds
at the same capacity to discard tombstones. Rehashing transfers key pointers;
it does not duplicate every key string.

More implementation detail, invariants, ownership rules, complexity, and the
hash-function security caveat are documented in [`docs/DESIGN.md`](docs/DESIGN.md).

## Complexity

With a reasonable hash distribution and controlled load factor, lookup,
insertion, and removal are expected O(1). A single operation can be O(n) in
the worst case because linear probing may examine many slots. Rehashing is
O(n + total key bytes processed) and is amortized across insertions.

## Security and limitations

FNV-1a is used here for educational clarity, not as a cryptographic primitive.
It is predictable and can be targeted by collision attacks. Do not use this
implementation with attacker-controlled keys in a security-sensitive
production service without replacing the hash function with an appropriate
keyed hash and reviewing the overall denial-of-service threat model.

The current API intentionally supports only NUL-terminated string keys and
`int` values. It is not thread-safe and does not provide iteration or custom
value destructors.

## Test coverage

The test suite covers:

- Basic insertion, lookup, removal, and duplicate rejection.
- Key-copy ownership and integer boundary values.
- Deliberately colliding keys whose probe chain wraps from the final slot to
  index zero.
- Tombstone behavior during lookup and insertion.
- Repeated automatic growth and preservation of all stored key/value pairs.
- Tombstone removal during rehashing.
- Invalid arguments and status reporting.
- Deterministic model-based testing with 12,000 operations against a
  reference model using a fixed random seed.

