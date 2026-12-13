# cortex — design decisions

Relational storage engine and query engine in C++20, single process, single
threaded. v1.0 answers `CREATE TABLE`, `INSERT`, `SELECT ... WHERE ... ORDER BY
... LIMIT`, and `EXPLAIN`.

## Documented cuts

| Cut | Why |
|---|---|
| WAL / ARIES undo | Correct crash recovery is its own six-week project; half-correct recovery is worse than none. |
| MVCC / transactions | Depends on recovery. Cut together so there is no half-working isolation model. |
| Concurrency / latch crabbing | Single-threaded until correctness is proven. Correct beats concurrent. |
| Joins, aggregation, subqueries | `WHERE` + `ORDER BY` on one table is enough to prove the optimizer, which is the point. |
| Network protocol | A CLI is a sufficient client for the demo. |
| Secondary indexes beyond one B+tree | One B+tree on the primary key proves the access path. Hash index is a stretch goal. |

## On-disk format (decided in Phase 1)

All integers are little endian. One file has a 16-byte header, then whole
4096-byte pages.

| Where | Bytes | Meaning |
|---|---|---|
| File 0 | 8 | magic `CORTEXDB` |
| File 8 | 2 | format version, currently 1 |
| File 10 | 2 | page size, 4096 |
| File 12 | 4 | reserved, must be 0 |
| Page 0 | 4 | CRC32C of page bytes [4, 4096) |
| Page 4 | 4 | page id |
| Page 8 | 2 | slot count |
| Page 10 | 2 | free offset (start of the record area) |
| Page 12 | 2 | flags, 0 for now |
| Page 14 | 2 | unused, 0 |
| Page 20 | 4 each | slot directory: offset u16, length u16 |

Slot directory entries grow up from byte 20. Records grow down from byte 4096.
At most `(4096 - 20) / 4 = 1019` slots, so at most 4072 bytes in one record.

Rules that other code depends on:

- A record id is `(page_id, slot_id)`. **Slot ids are never reused** after a
  delete — otherwise an index entry can point at a different record.
  `insert` always uses slot id `slot_count()`.
- `remove` writes length 0 and keeps the offset. That slot is a tombstone: `get`
  returns nothing, and the space comes back only after `compact()`.
- `insert` compacts on demand, then retries once, then returns no value. A
  record that does not fit is a `nullopt`, never a throw and never a crash.
- `init()` writes a fresh header and erases the page. `open()` only checks an
  existing header and throws `CorruptPageError`. They never call each other.
  Call one of them before `insert`/`get`/`remove`: a page that was never
  opened has free offset 0 and no valid header.

## Still open (later phases)

- Free-space management for `TableHeap` insert (a free-space map, not a full
  scan per insert). Needs Phase 2.
- Catalog layout: which page holds it, how schemas are serialized. Phase 5.
- Type system: `INT` / `TEXT` widths. `NULL` is explicitly unsupported in v1.0.
- Executor interface is Volcano style: `bool Next(Tuple*)`.
