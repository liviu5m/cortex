# cortex — build plan

A relational storage engine and query engine in C++20, with a cost-based optimizer
you can watch make decisions.

**Ship date: 2027-03-07.** Twelve weeks at ~7 h/week (budget from `GOAL.md`).
**2027-01-17 is the midpoint checkpoint**, not the ship date: storage + buffer pool done,
`ctest` green, ASan clean.

Week numbers below are relative. At 5–10 h/week each phase takes ~2 calendar weeks.

This file is the only plan. If something is not in here, it is not being built.

---

## The demo (what "done" looks like)

```
$ ./cortex mydb.db
cortex> CREATE TABLE users (id INT, name TEXT, age INT)
cortex> INSERT ...             -- 1,000,000 rows, or LOAD from a file
cortex> SELECT name FROM users WHERE age > 18 ORDER BY name
  ...rows...

cortex> EXPLAIN SELECT name FROM users WHERE id = 421337
Plan: IndexScan(users, pk, id = 421337)  cost=3.1  est_rows=1
                            (not SeqScan: cost=14000.0  est_rows=33333)

cortex> .stats
seq_scan_ms=41.2   index_scan_ms=0.09   speedup=458x
```

That is the whole project. Everything below exists to make those lines true.

---

## Non-goals (deliberately cut — this is a strength, not a gap)

| Cut | Why |
|---|---|
| WAL / ARIES undo | Recovery is its own 6-week project. Correct crash safety is not a checkbox. |
| MVCC / transactions | Requires the above. Cut together. |
| Concurrency / latch crabbing | Single-threaded first. Correct beats concurrent. |
| Joins, aggregation, subqueries | `WHERE` + `ORDER BY` on one table is enough to prove the optimizer. |
| Network protocol | A CLI is a fine client. |
| Secondary indexes of every type | One B+tree, one primary key. Hash index is a stretch goal. |

Write these into `docs/DESIGN.md` in week 1 with one line of reasoning each. Documented cuts
are what separate an engine from an abandoned tutorial.

---

## Ground rules

1. **Tests before features.** Every phase ends with a passing test, not a working demo.
2. **Property tests over example tests.** Compare the B+tree against `std::map` on random
   ops. That single test finds more bugs than any hand-written case.
3. **Every build runs under ASan + UBSan.** Memory bugs in a storage engine are silent
   corruption, not crashes. `-fsanitize=address,undefined`.
4. **No dependencies.** Only the C++ standard library + a test framework + libFuzzer.
5. **Commit every session.** Small commits. The commit graph is the real progress bar.
6. **One phase at a time.** Do not start phase N+1 until phase N's exit criteria are green.

---

## Phase 0 — Skeleton (2 days)

**Build**
- `CMakeLists.txt`: library target `cortex_core`, CLI target `cortex`, test target.
- Build types: `Debug` (ASan/UBSan, no optimization), `Release` (`-O2`), `RelWithDebInfo`.
- `ctest` wired up; CI (GitHub Actions) running Debug + Release.
- `docs/DESIGN.md` with the cut list above.

**Exit criteria**
- `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build` passes on an empty test.
- CI green on a fresh clone.
- `./build/cortex --version` prints something.

**Resources**
- CMake tutorial: <https://cmake.org/cmake/help/latest/guide/tutorial/>
- GoogleTest CMake integration: <https://google.github.io/googletest/quickstart-cmake.html>
- Sanitizers: <https://clang.llvm.org/docs/AddressSanitizer.html>

---

## Phase 1 — Disk manager + slotted pages (week 1)

Your deleted code had this working. Two options: recover it with
`git show b809d71:src/storage/disk_manager.cpp` and clean it up, or rewrite it as practice.
Rewriting is usually faster than remembering.

**Build**
- `DiskManager`: `readPage`, `writePage`, `allocatePage`, `numPages`, extending the file on
  demand. Fixed 4096-byte pages. Correct `seekg`/`seekp` handling, no partial reads.
- Slotted page: header (page id, slot count, free-space pointer), slot directory growing up
  from the header, records growing down from the end of the page.
- `insert` returns slot id or fails cleanly; `get` bounds-checks; `remove` tombstones.
- CRC32C in the page header, verified on read. Bad page = loud error, not garbage.

**Exit criteria**
- Write 10,000 variable-length records across many pages, close, reopen, read all back in
  order — byte-identical.
- A record too large for a page is rejected with an error, not a crash.
- A deliberately corrupted page byte makes `readPage` fail loudly.
- ASan/UBSan clean.

**Resources**
- CMU 15-445 lectures 3–5 (storage): <https://15445.courses.cs.cmu.edu/>
  Videos: <https://www.youtube.com/@CMUDatabaseGroup>
- Database Internals, Ch. 2–3 (Alex Petrov) — the clearest written treatment of page layout.
- SQLite file format, for contrast: <https://www.sqlite.org/fileformat2.html>
- Buffer/page-manager pattern: <https://www.interdb.jp/pg/pgsql01.html>

---

## Phase 2 — Buffer pool + LRU (week 2)

**Build**
- `BufferPoolManager(pool_size)`: `fetch_page`, `unpin_page`, `new_page`, `delete_page`,
  `flush_all`.
- Frame state: page id, pin count, dirty bit, and a **page latch** (per-frame `std::mutex`).
- `LRUReplacer` with `O(1)` pin/unpin/victim (`std::list` + iterator map).
- Pin count > 0 ⇒ not evictable. Dirty victim ⇒ write back exactly once before reuse.
- `fetch_page` returns `nullptr` on a full pool, never evicts a pinned page.

**Exit criteria**
- Pool of 3 frames, 10 distinct pages, 10,000 random accesses: every fetch returns correct
  data, and the number of `writePage` calls equals the number of dirty evictions (count them).
- A pinned page is never evicted, even when it is the only candidate and the pool is full.
- Statistics: hit rate printed for a Zipfian workload over 1,000 pages with a 100-page pool.
- ASan/UBSan clean; no data race under TSan if you add the page latches.

**Resources**
- CMU 15-445 Project #1 spec (Buffer Pool Manager) — the canonical exercise, read the spec
  even if you don't do the project: <https://15445.courses.cs.cmu.edu/>
- Database Internals, Ch. 4 (page cache) and Ch. 12 (buffer management).
- BusTub reference implementation for API shape (don't copy, it's C++ but you'll learn the
  shape): <https://github.com/cmu-db/bustub>

---

## Phase 3 — B+tree: search + insert (week 3)

**Build**
- Node layout on top of your slotted page: internal nodes hold keys + child page ids, leaves
  hold keys + record ids (page id, slot id), leaves linked left→right.
- `Search(key)` → record id or none. `Insert(key, rid)` with node splits, propagating the
  split key up; root split creates a new root.
- A `CheckIndex()` invariant validator: keys sorted, fill factor within bounds, every child
  pointer valid, all leaves at the same depth, parent keys bracket children.

**Exit criteria**
- Insert 1,000,000 ascending keys, then 1,000,000 random keys: `CheckIndex()` passes after
  each batch of 10,000.
- Point lookup of all 1M keys returns the right record id.
- Lookup of absent keys between existing ones returns none — not the neighbour.
- Index survives close/reopen.

**Resources**
- Use The Index Luke, Ch. 1–3 — why B+trees, what the fill factor buys you:
  <https://use-the-index-luke.com/>
- Database Internals, Ch. 4 (B-Tree variants) — best diagrams of split/merge.
- CMU 15-445 Project #2 spec + lecture 8/9 (Indexes & Filters).
- SQLite's "B-tree" doc for a real-world layout: <https://www.sqlite.org/fileformat2.html#btree>

---

## Phase 4 — B+tree: delete + range scan (week 4)

**Build**
- `Delete(key)`: remove from leaf, merge/redistribute siblings on underflow, collapse the
  root.
- Iterator over the leaf chain; `Scan(lower, upper)` yields keys in order.
- Concurrency: none. Single-threaded, and say so in the README.

**Exit criteria**
- **Property test:** 100,000 random ops (70% insert / 20% delete / 10% lookup) against
  `std::map<uint64_t, RecordId>` — identical results, `CheckIndex()` green throughout.
- Delete 50% of 1M keys, then scan: exactly the survivors, in order, no duplicates.
- Scan of a 10-key range on a 1M-key tree touches only a handful of pages (assert the
  `fetch_page` count, it should be ~2–3).

**Resources**
- Database Internals Ch. 4 again — merge vs. redistribute, and why lazy deletion is common.
- BusTub `b_plus_tree.cpp` invariants (read, don't copy).
- Hypothesis-style property testing idea in C++: GoogleTest + a fixed-seed RNG loop is enough.

---

## Phase 5 — SQL front end + execution (week 5 — the crunch week)

**Build**
- Lexer: keywords, identifiers, integers, strings, comparison operators.
- Recursive-descent parser → AST for exactly this grammar:

  ```
  CREATE TABLE name (col TYPE, ...)
  INSERT INTO name VALUES (...), (...)
  SELECT col, ... FROM name [WHERE col op literal [AND ...]] [ORDER BY col [ASC|DESC]] [LIMIT n]
  ```
- Catalog: table name → schema + root page id, stored as a system page.
- Tuple encoding into your slotted pages; `TableHeap` with insert/scan.
- Executors: `SeqScan`, `Filter`, `IndexScan`, `Sort` (in-memory), `Project`, `Limit`.
- Volcano-style `Next()` iterator interface — this is what makes the optimizer easy later.

**Exit criteria**
- `SELECT name FROM users WHERE age > 18 ORDER BY name` returns correct rows end to end from
  a file on disk.
- Parse errors report line/column and exit non-zero; no crashes on garbage input.
- 200 parser tests, including every keyword case-sensitivity and malformed statement you can
  think of.

**If behind:** cut `ORDER BY` and `LIMIT` to week 6. Do not cut the optimizer — it is the point.

**Resources**
- **Crafting Interpreters**, Part II (lexer → parser → AST) — free, and the best explanation
  of recursive descent that exists: <https://craftinginterpreters.com/>
- How Query Engines Work, Ch. 1–4 (logical plans, physical plans, execution):
  <https://howqueryengineswork.com/>
- Architecture of a Database System (Hellerstein et al.), §4 "Query Processor" — the classic
  40-page overview of how the pieces fit:
  <https://dsf.berkeley.edu/papers/fntdb07-architecture.pdf>

---

## Phase 6 — Optimizer, EXPLAIN, and ship (week 6)

**Build**
- Table statistics on insert/load: row count, distinct values per column, min/max, a small
  equi-depth histogram.
- Cost model: `seq_scan_cost = pages_read + rows * cpu_tuple_cost`,
  `index_scan_cost = tree_height + matching_pages + rows * cpu_tuple_cost`. Constants in one
  header, each with a comment saying what it approximates.
- Plan enumeration: for each `WHERE` predicate that matches an index prefix, produce an
  `IndexScan` alternative; otherwise `SeqScan`. Pick the lower cost. That's it — no Selinger
  DP, no join ordering.
- `EXPLAIN` printing cost, estimated rows, and **which alternative lost and why**.
- `EXPLAIN ANALYZE` printing estimated vs. actual rows and time.
- libFuzzer target on the parser, 5 minutes, zero crashes.
- `bench/` harness: load 1M rows, time point lookup / range scan / full scan, print a table.
- Docs: `README.md` (pitch, diagram, numbers, `./build` in <5 min), `docs/DESIGN.md` (cuts +
  decisions), `docs/BENCHMARKS.md` (hardware, numbers, method).

**Exit criteria — the ship checklist**
- [ ] End-to-end query works from a fresh `./cortex new.db` on a machine that isn't yours.
- [ ] `EXPLAIN` picks `IndexScan` for a selective predicate and `SeqScan` for `age > 18` on a
      uniform table — and the estimates are within ~2× of actuals.
- [ ] A demo where the index plan is >10× faster than seq scan, with both numbers printed.
- [ ] libFuzzer: 5 minutes, zero crashes, corpus committed.
- [ ] `ctest` green in Debug (ASan/UBSan) and Release.
- [ ] CI green from a clean clone.
- [ ] README has the one-paragraph pitch, one architecture diagram, and the benchmark table.
- [ ] Tag `v1.0`. Post it publicly.

**Resources**
- Selinger et al., "Access Path Selection in a RDBMS" (1979) — the cost model you're
  implementing, 12 pages: search for *Access Path Selection in a Relational Database
  Management System*.
- Leis et al., "How Good Are Query Optimizers, Really?" (VLDB 2015) — the Q-error framing;
  this is what makes your `EXPLAIN` more interesting than a tutorial's.
- CMU 15-445 lectures on Query Optimization + Project #3/#4 specs.
- libFuzzer: <https://llvm.org/docs/LibFuzzer/>
- PostgreSQL's `EXPLAIN` output as a design target: <https://www.postgresql.org/docs/current/using-explain.html>

---

## Benchmark protocol (so the numbers are real)

1. Generate 1M rows of synthetic data with a fixed seed; commit the generator, not the data.
2. Warm the buffer pool once, then run each query 10 times, report the **median**.
3. Print hardware (CPU model, RAM, disk type) and build flags in the results table.
4. Never benchmark in Debug. Always `RelWithDebInfo`.
5. Publish the slow numbers too. A README that only shows wins reads as marketing.

---

## Anti-patterns (the ones that killed the last attempt)

- **More phases than weeks.** Six phases, six weeks, hard stop.
- **A roadmap that grows.** New ideas go to `docs/roadmap-deferred.md`. They do not enter
  this file until v1.0 ships.
- **Writing code before the exit criteria exist.** Each phase's test is written first.
- **Optimizing before correctness.** Single-threaded, no prefetching, no memory pools — until
  the ship checklist is green.
- **Rewriting in a different language.** Not happening. C++20, once.

---

## After v1.0

`docs/roadmap-deferred.md` gets the real backlog: WAL + ARIES, MVCC, join operators,
hash indexes, concurrency. Pick them up as a v2.0 *only* if v1.0 is actually public and
actually used by someone other than you.
