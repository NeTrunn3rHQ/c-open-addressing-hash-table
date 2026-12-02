# Design Notes

## Data model

The table maps NUL-terminated C strings to `int` values. The public header keeps
`HashTable` opaque so callers cannot accidentally corrupt its invariants.
Each occupied slot owns one heap-allocated copy of its key.

Internally, each slot is in exactly one of three states:

- `EMPTY`: has never held a live entry since the last rehash. A lookup may stop
  at this slot because no key in the same probe sequence can be beyond it.
- `OCCUPIED`: contains a key/value pair.
- `DELETED`: a live entry was removed from this slot. A lookup must continue
  probing through it because another key in the same collision chain may be
  farther along.

The table tracks both live entries (`size`) and deleted slots (`tombstones`).

## Probing

The implementation uses linear probing. A key's initial bucket is obtained by
FNV-1a hashing and reducing the 64-bit hash modulo the current capacity. On a
collision, the next slot is examined, wrapping from the final slot to slot zero.
Every probe scans at most `capacity` slots, preventing an infinite loop even
when the table has no `EMPTY` slot.

Insertion remembers the first tombstone but continues searching until it finds
an `EMPTY` slot or completes a full scan. This is required to reject a duplicate
that may already exist later in the probe chain.

## Resizing and tombstone cleanup

The table keeps the number of used slots (`size + tombstones`) at or below a
75% threshold during ordinary insertion. When an insertion would cross that
threshold:

- If live entries alone need more room, capacity doubles.
- If tombstones are the reason the threshold would be crossed, the table is
  rehashed at its current capacity to remove deleted slots.

Rehashing allocates and initializes a replacement slot array before changing
the original table. Existing key pointers are transferred into the replacement
array; key strings are not duplicated or freed during the transfer. Only after
all live entries have been placed is the old slot array freed. If allocation
fails, the original table remains intact.

## Hash function and security note

FNV-1a is small, deterministic, and useful for demonstrating hash-table
mechanics. It is **not cryptographically secure** and is not resistant to
purpose-built collision attacks. Do not use this implementation as-is for
untrusted, attacker-controlled keys in a security-sensitive service. Such a use
case should employ a vetted keyed hash and a threat-model-appropriate design.

## Complexity

Expected lookup, insertion, and removal are O(1) under a reasonable key
distribution and a controlled load factor. Their worst-case time is O(n), where
n is the number of slots, because many keys can share a probe sequence.
A rehash is O(n + total key bytes hashed) and occurs occasionally during
insertion, so growth cost is amortized across a sequence of inserts.

## Ownership and API behavior

- `ht_insert` copies the supplied key. The caller may modify or release its
  original buffer after insertion.
- The table owns the copied key until that entry is removed or the table is
  destroyed.
- Duplicate keys are rejected; insertion never silently overwrites a value.
- `ht_get` writes to the output parameter only on success.
- `ht_destroy(NULL)` is safe. A non-NULL table pointer must not be used after
  `ht_destroy` returns.

## Invariants

1. `size` equals the number of `OCCUPIED` slots.
2. `tombstones` equals the number of `DELETED` slots.
3. `size + tombstones <= capacity`.
4. Only `OCCUPIED` slots own non-NULL key allocations.
5. No two occupied slots contain the same key.
6. All public operations probe no more than `capacity` slots.
