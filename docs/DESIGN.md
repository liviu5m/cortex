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

## Pending decisions (settle before Phase 1)

- On-disk format: magic number, format version, page size, endianness, page
  header layout, CRC placement.
- Record ids are `(page_id, slot_id)`, and slot ids are never reused after a
  delete — otherwise every index entry can dangle.
- Free-space management for `TableHeap` insert (a free-space map, not a full
  scan per insert).
- Catalog layout: which page holds it, how schemas are serialized.
- Type system: `INT` / `TEXT` widths. `NULL` is explicitly unsupported in v1.0.
- Executor interface is Volcano style: `bool Next(Tuple*)`.
