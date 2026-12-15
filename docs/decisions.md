# msgbus — Architecture Decision Records

Lightweight ADRs: one entry per decision. Status is one of **Proposed → Accepted → Superseded**. Add new entries at the bottom; never rewrite an accepted entry — supersede it.

| ADR | Title | Status |
|---|---|---|
| 0001 | Standalone Asio with C++20 coroutines for networking | Proposed |
| 0002 | Custom length-prefixed binary protocol | Proposed |
| 0003 | Topics and queues as two separate destination kinds | Proposed |
| 0004 | Threading: io_context pool + strands, single broker strand | Proposed |
| 0005 | Delivery semantics: at-most-once topics, at-least-once queues | Proposed |
| 0006 | In-memory first, persistence behind `IMessageStore` | Proposed |
| 0007 | Client callbacks run on a dispatcher thread, not the I/O thread | Proposed |
| 0008 | Build: CMake presets + vcpkg manifest, Windows and Linux CI | Superseded by 0009 (dependency part) |
| 0009 | Dependencies via CMake FetchContent; MinGW GCC as default Windows toolchain | Proposed |
| 0010 | MVP scope: topic pub/sub end to end; queues in milestone M2 | Proposed |

---

## ADR-0001 — Standalone Asio with C++20 coroutines
**Date:** 2026-12-14 · **Status:** Proposed

**Context.** We need portable async TCP on Windows (IOCP) and Linux (epoll), timers and a way to serialize work. Options: raw sockets + epoll/IOCP, libuv, Boost.Asio, standalone Asio.

**Decision.** Use **standalone Asio** (header-only, no Boost) and write I/O loops as **C++20 coroutines** (`asio::awaitable`, `co_spawn`, `use_awaitable`).

**Consequences.**
- + One portable API; read/write loops look sequential and are much easier to follow than callback chains.
- + Strands give us actor-style serialization without locks.
- − Learning curve (coroutines, lifetimes). − Compile times and error messages are heavier.
- Raw sockets would teach more OS detail but would double the work for two platforms.

## ADR-0002 — Custom length-prefixed binary protocol
**Date:** 2026-12-14 · **Status:** Proposed

**Context.** Clients need a wire format. Options: implement MQTT/AMQP/STOMP, text protocol (NATS-like), or our own binary format.

**Decision.** Our own binary protocol: 16-byte header (`magic`, `version`, `type`, `flags`, `correlation_id`, `payload_length`) + typed payload. Details in design.md §4.

**Consequences.**
- + Small, fully understood, cheap to parse, easy to fuzz; `correlation_id` gives request/response on top of async streams; `version` byte allows evolution.
- − No existing tools/clients can talk to us; we must write the client library and a CLI.
- − Harder to debug by eye than text → mitigated by `msgbus-cli` and frame logging at `trace` level.

## ADR-0003 — Topics and queues are separate destination kinds
**Date:** 2026-12-14 · **Status:** Proposed

**Context.** The project needs both pub/sub and queue semantics. Options: (a) one concept with modes (Kafka-like consumer groups), (b) AMQP exchange→binding→queue model, (c) two explicit kinds.

**Decision.** Two explicit kinds with separate namespaces and frame types: **topics** (undeclared, fan-out, wildcards) and **queues** (declared, competing consumers, acks). Topic→queue bindings may be added later (stretch S2) to get durable fan-out.

**Consequences.**
- + Simple mental model and simple code paths; each can be tested independently.
- − Some duplication (PUBLISH vs SEND); an AMQP-like unification is possible later without breaking the protocol.

## ADR-0004 — Threading: io_context pool + strands, single broker strand
**Date:** 2026-12-14 · **Status:** Proposed

**Context.** Routing tables and queues are shared across connections. Options: global mutex, fine-grained locks, single-threaded event loop, actor/strand model.

**Decision.** One `io_context` run by N threads (default 1, configurable). Each session runs on its own strand; **all broker state lives on one broker strand**. Components communicate only via `post`. Sessions are referenced from the broker by `weak_ptr`. Messages are immutable `shared_ptr<const Message>`.

**Consequences.**
- + No locks in the hot path; deterministic ordering; same code works with 1 or N threads.
- − The broker strand is a serialization point; if it becomes the bottleneck, shard it by destination hash (stretch S5).
- Requires discipline: never touch another strand's state directly. TSan in CI enforces it.

## ADR-0005 — Delivery semantics
**Date:** 2026-12-14 · **Status:** Proposed

**Decision.** Topics: **at-most-once**, no retention, bounded outbox, slow consumers disconnected (or messages dropped, configurable). Queues: **at-least-once** while the broker is running; per-consumer prefetch credit; un-acked deliveries requeued at the **front** on consumer loss or `nack(requeue=true)`; `REDELIVERED` flag set. Optional publisher confirms (`CONFIRM` flag → PUBACK).

**Consequences.** Consumers of queues must be idempotent. Strict ordering is only guaranteed for a single consumer without redelivery.

## ADR-0006 — In-memory first, persistence behind `IMessageStore`
**Date:** 2026-12-14 · **Status:** Proposed

**Decision.** v1 keeps everything in memory (`NullStore`). `QueueManager` already talks to an `IMessageStore` interface so a `WalStore` (append-only log) can be added in stretch phase S1 without touching routing code.

**Consequences.** Broker restart loses queued messages in v1 (documented). Keeps v1 scope reasonable.

## ADR-0007 — Client callbacks run on a dispatcher thread
**Date:** 2026-12-14 · **Status:** Proposed

**Context.** Users register callbacks for topics/queues. Running them on the I/O thread would let one slow callback stall heartbeats and all other traffic.

**Decision.** The client's `io_context` runs on its own thread; decoded messages are handed to a `CallbackDispatcher` (default 1 worker → in-order callbacks). Exceptions in callbacks are caught and logged; for queue deliveries they cause `nack(requeue=true)`. Queue callbacks get a `Delivery` with `ack()`/`nack()`; default `AckMode::Auto` acks when the callback returns normally.

**Consequences.** + Robust against slow user code. − One extra thread hop per message; users needing parallelism raise `callbackThreads` and accept unordered callbacks.

## ADR-0008 — Build: CMake presets + vcpkg manifest
**Date:** 2026-12-14 · **Status:** Proposed

**Decision.** CMake ≥ 3.25 with `CMakePresets.json` (`msvc-debug`, `msvc-release`, `linux-debug`, `linux-asan`, `linux-tsan`), dependencies via `vcpkg.json` manifest (asio, spdlog, gtest, cli11, benchmark). Each `src/` subfolder is a static library target. CI on GitHub Actions: Windows/MSVC and Ubuntu/GCC+Clang with sanitizers. TSan and libFuzzer run on Linux (WSL locally).

**Consequences.** Reproducible builds on both platforms; layering enforced by target dependencies.

## ADR-0009 — Dependencies via FetchContent; MinGW as default Windows toolchain
**Date:** 2026-12-15 · **Status:** Proposed · **Supersedes:** the vcpkg part of ADR-0008

**Context.** The project skeleton that was built already pulls spdlog and GoogleTest with CMake `FetchContent`, and its default preset is `mingw-debug` (MinGW GCC, static runtime). It also has presets for `vs2022` and `ninja` (Linux, ASan).

**Decision.** Keep FetchContent for all third-party code (Asio, CLI11 and later Google Benchmark), pinned to release tags. MinGW GCC is the default on Windows; MSVC and Linux GCC/Clang stay supported through their presets.

**Consequences.**
- + No vcpkg install needed; a clean clone builds with only CMake and a compiler.
- − The first configure downloads sources and needs internet access; each build folder holds its own copy.
- − Asio on MinGW needs `_WIN32_WINNT` set and links `ws2_32`/`mswsock`; this is checked by smoke tests in MVP task T02.

## ADR-0010 — MVP scope
**Date:** 2026-12-15 · **Status:** Proposed

**Decision.** The first milestone (MVP) is topic pub/sub end to end: protocol, networking, broker with exact-topic matching, client library with callbacks on a dispatcher thread, and `msgbus-cli`. Queues, wildcards, heartbeats, confirms, reconnect and multi-threaded testing come in later milestones (M2–M4). Task list: [mvp-tasks.md](mvp-tasks.md).

**Consequences.** + The whole architecture (all layers, strands, client threading) is proven early with the simplest semantics. − Queue semantics, the second half of the product, are not shown until M2.
