# msgbus — Build Plan, Estimates and Learning Path

> Status: **Draft v0.1** (2026-12-14) · See [design.md](design.md) for the architecture and [decisions.md](decisions.md) for the ADRs.

## 1. What we build (scope of v1)

| Deliverable | Description |
|---|---|
| `msgbusd` | Broker executable: TCP server, topics (pub/sub with `*`/`#` wildcards), declared queues (competing consumers, ack/nack, redelivery, prefetch), heartbeats, back-pressure, graceful shutdown. In-memory only. |
| `libmsgbus_client` | C++20 client library: `connect`, `publish`, `subscribe(pattern, callback)`, `declareQueue`, `send`, `consume(queue, callback)`, RAII handles, auto-reconnect. |
| `msgbus-cli` | Command-line tool: `msgbus-cli pub orders.created "hello"`, `sub 'orders.#'`, `send jobs ...`, `consume jobs`. Great for manual testing and demos. |
| Examples | `pubsub_chat`, `work_queue`. |
| Tests & tooling | Unit, integration, fuzz, sanitizers, benchmarks, CI on Windows + Linux. |

## 2. Phases and milestones

> **MVP (2026-12-15):** the first milestone is a cut-down version of phases 0–4 (pub/sub only, exact topics). Its tasks are in [mvp-tasks.md](mvp-tasks.md); see ADR-0010.

Every phase ends with something you can **run** and **test**. Estimates are focused coding hours for someone comfortable with modern C++ but new to async networking; learning time is listed separately in §4.

| # | Phase | Main work | "Done" when… | Est. hours |
|---|---|---|---|---|
| 0 | **Project skeleton** | CMake + presets, vcpkg manifest, warnings, sanitizers option, clang-format/tidy, GoogleTest wired, GitHub Actions (Windows + Linux), empty libraries per layer. | `cmake --preset` builds and a dummy test passes in CI on both OSes. | 8–12 |
| 1 | **Protocol & codec** | `BufferWriter/Reader`, `FrameHeader`, `FrameReader` (incremental), message structs, `Codec`, name validation. | Round-trip tests for every message type; FrameReader survives split/merged/garbage/oversized input; fuzz target runs on Linux. | 10–15 |
| 2 | **Networking core** | `Connection` (read loop, bounded outbox + write loop, close), `TcpServer` accept loop, coroutines with `co_spawn`. Temporary "echo frame" server. | 100 concurrent test clients echo frames correctly; disconnects don't leak (ASan clean). | 15–20 |
| 3 | **Pub/sub MVP** | `Session` state machine, CONNECT/CONNACK, `Broker` on a strand, `TopicRouter` with **exact** topic match, SUBSCRIBE/PUBLISH/MESSAGE, `BrokerServer`, `msgbusd` with CLI flags. Raw-protocol test client. | **Demo 1:** one publisher, three subscribers, fan-out works over real TCP. | 12–18 |
| 4 | **Client library** | `Client`/`ClientImpl` (pimpl), background io thread, `PendingRequests`, `CallbackDispatcher`, `SubscriptionHandle`, publish confirms, `msgbus-cli`. | **Demo 2:** `msgbus-cli sub` + `msgbus-cli pub` in two terminals; callbacks run on dispatcher thread; integration tests use the real client. | 15–20 |
| 5 | **Queues** | `QueueManager`, `MessageQueue` (ready/unacked, round-robin, prefetch credit, ack/nack, requeue on disconnect, max-length/overflow), QUEUE_DECLARE/SEND/CONSUME/DELIVER/ACK/NACK, `ConsumerHandle`, `Delivery`, auto/manual ack. | **Demo 3:** `work_queue` example — kill a worker mid-job and see the job redelivered to another worker. | 18–25 |
| 6 | **Wildcards & robustness** | `TopicTrie` with `*`/`#`, heartbeats (PING/PONG + timeouts), slow-consumer policy, handshake timeout, client auto-reconnect + resubscribe, graceful shutdown (SIGINT), multi-threaded `io_context` (`--threads N`). | TSan clean with 4 threads; integration tests for heartbeat timeout, slow consumer, reconnect, shutdown. | 12–18 |
| 7 | **Hardening & v1 release** | Fill test gaps, benchmarks (codec, trie, end-to-end throughput/latency), README + usage docs, protocol spec split into `docs/protocol.md`, tag `v1.0`. | Benchmark numbers recorded in docs; all CI green; examples documented. | 10–15 |
| | **Total v1** | | | **≈ 100–140 h** |

### Stretch phases (after v1, pick by interest)

| Phase | Est. hours |
|---|---|
| S1 Persistence: `WalStore` (segment files, CRC, recovery, compaction), durable queues | 25–35 |
| S2 Topic → queue bindings (durable fan-out) + dead-letter queue + TTL | 10–15 |
| S3 Metrics/admin (`$SYS.*` topics or small HTTP endpoint) | 8–12 |
| S4 TLS (asio::ssl) + token auth + ACLs | 12–20 |
| S5 Sharded broker core for multi-core scaling | 10–15 |
| S6 Clustering / replication | weeks — needs its own design |

## 3. How long in calendar time?

| Your pace | v1 coding (100–140 h) | + learning (20–40 h, see §4) | Calendar |
|---|---|---|---|
| ~8 h/week (evenings) | 13–18 weeks | +3–5 weeks | **≈ 4–5 months** |
| ~15 h/week | 7–9 weeks | +2–3 weeks | **≈ 2.5 months** |
| Full-time (~35 h/week) | 3–4 weeks | +1 week | **≈ 1 month** |

Notes on the estimate:
- The riskiest phases are **2 (async I/O & object lifetimes)** and **5 (queue semantics)**; most overruns happen there. Budget +30% if Asio and coroutines are new to you.
- Doing phases strictly in order keeps a working system at every step. Phases 4 and 5 can swap if queues matter more to you than the client library polish.

```mermaid
gantt
    title msgbus v1 (at ~15 h/week)
    dateFormat YYYY-MM-DD
    axisFormat %d %b
    section Foundations
    Learning ramp-up (Asio, coroutines)   :l0, 2026-12-15, 14d
    P0 Skeleton & CI                      :p0, 2026-12-15, 5d
    P1 Protocol & codec                   :p1, after p0, 7d
    section Core
    P2 Networking core                    :p2, after p1, 10d
    P3 Pub/sub MVP (Demo 1)               :p3, after p2, 8d
    P4 Client library (Demo 2)            :p4, after p3, 9d
    P5 Queues (Demo 3)                    :p5, after p4, 12d
    section Finish
    P6 Wildcards & robustness             :p6, after p5, 8d
    P7 Hardening & v1.0                   :p7, after p6, 7d
```

## 4. What to learn (and when)

| Topic | Why it matters here | Needed by | Time | Resources |
|---|---|---|---|---|
| **TCP fundamentals** | TCP is a byte stream: partial reads, several frames per read, half-close, Nagle (`TCP_NODELAY`), kernel buffers → back-pressure. | P1–P2 | 3–4 h | *Beej's Guide to Network Programming*; Stevens, *UNIX Network Programming* vol. 1 (ch. 1–6, skim) |
| **Binary protocol design** | Framing, endianness, versioning, max sizes, correlation ids. | P1 | 2–3 h | NATS protocol docs (simple), MQTT 3.1.1 spec ch. 2–3, AMQP 0-9-1 model overview |
| **Asio basics** | `io_context`, sockets, acceptor, timers, `async_*` ops, error_code handling, `post`/`dispatch`, **strands**. | P2 | 6–10 h | Asio docs + tutorials (think-async.com), Chris Kohlhoff's talks |
| **C++20 coroutines with Asio** | `asio::awaitable`, `co_spawn`, `use_awaitable`, `as_tuple`, cancellation; how coroutine frames own state. | P2 | 4–8 h | Asio "C++20 coroutines" examples (`echo_server` etc.); Lewis Baker's blog posts on coroutine theory |
| **Object lifetime in async code** | `shared_from_this`, `weak_ptr` for back-references, who owns a `Connection` while an async op is pending — the #1 source of crashes. | P2–P3 | 2–3 h | Asio examples; CppCon talks on async lifetimes |
| **Concurrency in C++** | Data races, mutex vs strand (actor style), `std::atomic`, `std::jthread`/`stop_token`, condition variables (for `CallbackDispatcher`), promises/futures. | P3–P4 | 4–6 h | Anthony Williams, *C++ Concurrency in Action* (2nd ed.), ch. 2–4 |
| **Messaging semantics** | Fan-out vs competing consumers, at-most/at-least-once, acks, prefetch/credit, redelivery, ordering trade-offs, dead-lettering. | P3, P5 | 3–4 h | Kleppmann, *Designing Data-Intensive Applications*, ch. 11; RabbitMQ docs on consumer acks & prefetch; NATS core vs JetStream concepts |
| **Topic matching with tries** | Wildcard (`*`, `#`) matching in O(depth). | P6 | 1–2 h | MQTT topic-wildcard rules; any trie tutorial |
| **CMake + vcpkg** | Targets, presets, manifest mode, toolchain file, per-target warnings. | P0 | 3–4 h | *Professional CMake* (Craig Scott) or "An Introduction to Modern CMake"; vcpkg manifest docs |
| **Testing & tooling** | GoogleTest (fixtures, parametrized tests), ASan/UBSan/TSan, libFuzzer, Google Benchmark. TSan & libFuzzer need clang on Linux → use **WSL** on Windows. | P0, P1, P6–P7 | 3–5 h | GoogleTest primer; clang sanitizer docs |
| *(stretch)* Storage engines | Append-only logs, fsync, CRC, segment files, compaction. | S1 | 4–6 h | DDIA ch. 3; Kafka log design docs |

**Suggested ramp-up before P2:** build Asio's coroutine echo server yourself, then extend it to length-prefixed frames. That single exercise covers ~70% of the risk in phase 2.

## 5. Working agreements
- Every new decision gets an entry in [decisions.md](decisions.md).
- Each phase is a branch + PR; CI must be green on Windows and Linux.
- Unit tests for pure logic land **with** the code; integration tests at the end of each phase.
- Keep `design.md` in sync with the code at the end of every phase.
