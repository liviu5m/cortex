# Building a Relational Database with a Query Planner
### A Full Engineering Roadmap (B+Tree Storage · WAL · MVCC · Cost-Based Optimizer)

---

## 0. Scope & Philosophy

You're not building "a toy SQL parser that runs on arrays." You're building the real architecture used by Postgres, SQLite, and MySQL/InnoDB — a disk-oriented storage engine with crash recovery, concurrent transactions, and a planner that chooses execution strategies based on cost estimates.

**Recommended language:** C++ or Rust. Both give you manual memory layout control (critical for page formats) and predictable performance. Given your C/C++ background and `kern` (your Unix shell project), C++17/20 is the natural choice — Rust is a great alternative if you want borrow-checker guarantees around the buffer pool (a notoriously bug-prone area).

**Total realistic timeline:** 4–8 months at a serious side-project pace (10–15 hrs/week), broken into 9 phases. Don't skip phases — each one unlocks the vocabulary needed for the next.

**Golden reference resources** (use throughout, not just once):
- *Database Internals* — Alex Petrov (the single best book for this project)
- CMU 15-445/645 Database Systems (Andy Pavlo) — free lectures + the **BusTub** teaching codebase
- *Designing Data-Intensive Applications* — Kleppmann (conceptual grounding)
- SQLite's own file format docs (`fileformat2.html`) — extremely readable real-world spec
- "Let's Build a Simple Database" (cstack, GitHub) — good for Phase 1 bootstrapping only

---

## Phase 1 — Disk Manager & Page Layout
**Goal:** Treat a file on disk as an array of fixed-size pages you can read/write randomly.

**Build:**
- `DiskManager`: opens a `.db` file, reads/writes fixed-size pages (4KB or 8KB) by page ID, extends the file when new pages are needed.
- Page header format: page ID, page type (leaf/internal/meta), free space pointer, slot directory.
- A **slotted page** layout for variable-length records (like Postgres heap pages) — tuples grow from the end, slot array grows from the start.

**Concepts to nail down:** fixed vs. variable-length records, slot indirection (so you can move a tuple without invalidating pointers to it), page checksums.

**Milestone:** You can create a database file, write 10,000 fixed-size records across pages, close the program, reopen, and read them all back correctly.

---

## Phase 2 — Buffer Pool Manager
**Goal:** Cache disk pages in memory; don't hit disk on every read.

**Build:**
- A fixed-size pool of in-memory frames.
- Page table: `page_id → frame_id` mapping.
- Replacement policy: start with **Clock** or **LRU-K** (LRU-K is what real systems use — avoids "one big scan pollutes the whole cache" problems).
- Pin/unpin counting + dirty flag, so pages aren't evicted while in use, and dirty pages get flushed before eviction.

**Milestone:** Random-access workload where working set > buffer pool size doesn't corrupt data, and you can measure hit rate.

---

## Phase 3 — B+Tree Index
**Goal:** The core indexed-access data structure almost every real database uses.

**Build:**
- Internal nodes (routing keys + child page pointers) and leaf nodes (keys + record IDs, linked leaf-to-leaf for range scans).
- Insert with node splitting (propagate splits up to a new root if needed).
- Delete with borrowing/merging from siblings (or a simpler "lazy deletion + periodic rebuild" if you want to defer full rebalancing complexity).
- Point lookup, range scan (leaf-linked-list scan), and iterator interface.

**Concepts to nail down:** fanout and why it matters for disk I/O, latch crabbing (top-down locking while descending the tree, releasing parent latches once a child is proven safe) — this is where B+Trees get genuinely hard.

**Milestone:** 1M-key B+Tree with correct concurrent single-threaded insert/delete/range-scan, backed by your buffer pool (not just in-memory arrays).

---

## Phase 4 — Write-Ahead Log (WAL) & Crash Recovery
**Goal:** Survive a crash without losing or corrupting committed data.

**Build:**
- Log record format: LSN (log sequence number), transaction ID, type (insert/update/delete/commit/abort/checkpoint), before/after images.
- Force log-before-data: a page's changes must be durable in the log before the page itself is flushed to disk (WAL protocol).
- **ARIES-style recovery** (industry standard, and what Petrov's book + 15-445 both teach in depth):
  - *Analysis pass*: scan log to find active transactions and dirty pages at crash time.
  - *Redo pass*: replay all logged operations from the right starting point to restore state.
  - *Undo pass*: roll back transactions that never committed.
- Checkpointing so you don't replay the entire log history on every restart.

**Milestone:** Kill the process (`kill -9`) mid-transaction at various points, restart, and verify: committed transactions persist fully, uncommitted ones are fully rolled back.

---

## Phase 5 — Transactions & MVCC
**Goal:** Concurrent transactions that don't block each other unnecessarily and provide snapshot isolation.

**Build:**
- Each tuple gets hidden version metadata: creating transaction ID, deleting transaction ID (or a version chain, Postgres-style).
- Transaction manager assigns transaction IDs and tracks active/committed sets.
- Snapshot isolation: a transaction sees only versions committed before it began.
- Garbage collection / vacuum: periodically reclaim tuple versions no longer visible to any active transaction.
- Isolation level implementation (at least Read Committed and Snapshot Isolation; Serializable is a stretch goal via SSI — serializable snapshot isolation).

**Concepts to nail down:** why MVCC avoids read-write blocking, write-write conflict detection (first-committer-wins vs first-updater-wins), the write skew anomaly (why snapshot isolation isn't full serializability).

**Milestone:** Two concurrent transactions reading/writing overlapping rows behave per your chosen isolation level, verified with an interleaving test harness (not just "it seems to work").

---

## Phase 6 — Catalog & SQL Frontend
**Goal:** Turn SQL text into a structured representation the rest of the system can act on.

**Build:**
- System catalog: tables, columns, types, indexes — stored as regular tables in your own engine (bootstrapping problem, solved the same way real DBs solve it).
- Lexer + recursive-descent (or Pratt) parser for a SQL subset: `SELECT`, `FROM`, `WHERE`, `JOIN`, `GROUP BY`, `ORDER BY`, `INSERT`, `UPDATE`, `DELETE`, `CREATE TABLE`, `CREATE INDEX`.
- AST → **logical plan** (relational algebra tree: Scan, Filter, Project, Join, Aggregate, Sort).

**Milestone:** `SELECT name FROM users WHERE age > 18 ORDER BY name` produces a correct logical plan tree you can print.

---

## Phase 7 — Cost-Based Query Optimizer
**Goal:** The centerpiece. Turn a logical plan into the *fastest available* physical plan.

**Build:**
- **Statistics collection**: row counts, distinct value counts per column, min/max, (optionally) histograms — collected via an `ANALYZE`-style pass.
- **Cost model**: assign I/O and CPU cost estimates to physical operators (sequential scan, index scan, nested-loop join, hash join, sort-merge join) based on cardinality estimates.
- **Cardinality estimation**: how many rows survive a filter or join, using your statistics (this is the part every real optimizer struggles with — approximate is fine).
- **Plan enumeration**: for a query with multiple tables, enumerate join orders. Start with exhaustive search for ≤5–6 tables (this is what most teaching DBs do), then optionally implement dynamic programming (Selinger-style, the classic 1979 System R algorithm) to avoid recomputing subplans.
- **Rule-based rewrites** as a pre-pass (predicate pushdown, projection pushdown, constant folding) — cheap wins before cost-based search even starts.
- Pick the physical plan with lowest estimated total cost.

**Concepts to nail down:** why join order matters combinatorially, the difference between logical equivalence and physical execution strategy, why real optimizers cap search space (this is genuinely open-ended — Postgres uses genetic algorithms above ~12 tables).

**Milestone:** Given a 3-table join query with skewed data (one table 100x larger), your optimizer picks a plan measurably faster than the naive left-deep default order — prove it with `EXPLAIN`-style output and actual timing.

---

## Phase 8 — Execution Engine
**Goal:** Actually run the chosen physical plan.

**Build:**
- **Iterator/Volcano model**: every operator implements `Init()`, `Next() → tuple | EOF`, pulling from children lazily.
- Operators: SeqScan, IndexScan, Filter, Projection, NestedLoopJoin, HashJoin (build+probe phases), Sort (external merge sort if data > memory), Aggregation (hash-based grouping), Limit.
- Wire the executor to your buffer pool + transaction manager (reads must respect MVCC visibility rules from Phase 5).

**Milestone:** Full pipeline: SQL string in → parsed → optimized → executed → correct result set out, for queries involving joins, filters, and aggregation.

---

## Phase 9 — Concurrency, Locking & Polish
**Goal:** Make it survive real concurrent load and be demoable.

**Build:**
- Lock manager (2PL) if you want pessimistic concurrency alongside MVCC, or lean fully into optimistic/MVCC-only concurrency (simpler, and what Postgres does for reads).
- Deadlock detection (wait-for graph cycle detection) or timeout-based deadlock avoidance.
- A minimal client protocol (even a simple TCP text protocol, or embed as a library like SQLite) so it's runnable, not just testable in-process.
- Benchmark harness: run a mini TPC-C or TPC-H-style workload, report throughput/latency, and — crucially — an `EXPLAIN` command that shows the chosen plan and estimated costs.

**Milestone:** A demoable binary: start server, connect a client, run SQL, kill -9 it mid-load-test, restart, verify durability, show `EXPLAIN` output on a multi-join query.

---

## Suggested Order of Attack (Timeline)

| Weeks | Phase | Deliverable |
|---|---|---|
| 1–2 | Disk Manager + Page Layout | Durable fixed/variable-length page I/O |
| 3–5 | Buffer Pool Manager | LRU-K cache with pin/dirty tracking |
| 6–9 | B+Tree Index | Insert/delete/range-scan on disk-backed tree |
| 10–13 | WAL + ARIES Recovery | Survives kill -9 with correctness |
| 14–17 | MVCC Transactions | Snapshot isolation, verified with interleavings |
| 18–20 | SQL Parser + Catalog | AST → logical plan |
| 21–25 | Cost-Based Optimizer | Beats naive plan on skewed join benchmark |
| 26–29 | Execution Engine | Full query pipeline end-to-end |
| 30–32 | Concurrency + Polish | Demoable server + EXPLAIN + benchmark |

---

## What Makes This "Production-Grade" vs. a Toy

The gap between a class project and something impressive is almost always in these details — prioritize them once the happy path works:
1. **Latch crabbing** in the B+Tree (not just single-threaded correctness)
2. **ARIES redo/undo**, not "just replay the log" (idempotent redo matters)
3. **Cardinality estimation that uses real statistics**, not hardcoded constants
4. **External sort/hash** for data larger than memory (don't assume everything fits in RAM)
5. **A working `EXPLAIN`** — this is what makes the optimizer's work visible and demoable

## Portfolio Framing

For your resume/GitHub, this project alone can carry serious weight if you document it well:
- Write a `DESIGN.md` per phase explaining the trade-offs you chose (e.g., why LRU-K over Clock, why System R DP over exhaustive search)
- Include benchmark graphs (query latency, buffer pool hit rate under different workloads)
- A blog-post-style writeup of "the hardest bug I hit" (recovery bugs and latch-crabbing bugs are usually the best stories) tends to stand out far more than the code alone
