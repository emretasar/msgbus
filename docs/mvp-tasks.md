# msgbus — MVP Task Breakdown

> Status: **Draft v0.1** (2026-12-15) · Companion docs: [design.md](design.md) · [plan.md](plan.md) · [decisions.md](decisions.md)
> Audience: whoever assigns work, and the junior engineers who pick tasks up. Every task is meant to fit in **one or two focused sessions (1–5 h)**.

---

## 1. What the MVP is

**MVP = topic pub/sub working end to end, with a real client library and callbacks.** It covers design phases 0–4 (plan.md §2), cut down to the smallest version that proves the architecture: protocol → networking → broker → client → CLI.

**In the MVP**

| Area | Included |
|---|---|
| Build | Layered static libraries (`msgbus_common`, `msgbus_protocol`, `msgbus_net`, `msgbus_broker`, `msgbus_client`), Asio + CLI11 via FetchContent, MinGW default preset |
| Protocol | Full 16-byte frame header; message types CONNECT, CONNACK, DISCONNECT, SUBSCRIBE, SUBACK, UNSUBSCRIBE, OK, PUBLISH, MESSAGE, ERROR |
| Broker | `msgbusd`: sessions, **exact** topic matching (no wildcards), fan-out, unsubscribe, cleanup on disconnect, bounded outbox (full → disconnect), Ctrl+C stops it |
| Client | `msgbus::Client`: `connect`, `close`, `publish`, `subscribe(topic, callback)` → RAII `SubscriptionHandle`; callbacks on a dispatcher thread |
| Tools | `msgbus-cli pub <topic> <text>` / `msgbus-cli sub <topic>` |
| Tests | Unit tests for all pure logic; integration tests with an in-process broker on `127.0.0.1:0` |

**Not in the MVP** (each goes into a later milestone, §6): queues, `*`/`#` wildcards, PING/PONG heartbeats, handshake timeout, publisher confirms (PUBACK), sending ERROR before closing on *framing* errors, slow-consumer `drop_newest` policy, client auto-reconnect, graceful drain on shutdown, more than one io thread (the code must *allow* it, but only `threads = 1` is tested), CI, fuzzing, benchmarks.

**The MVP is done when:**
1. `msgbusd` runs. Three terminals run `msgbus-cli sub orders.created`. A fourth runs `msgbus-cli pub orders.created "hello"`, and all three subscribers print `orders.created: hello`.
2. `ctest --preset mingw-debug` is green, and the integration suite finishes in under 10 s.
3. Ctrl+C on `msgbusd` makes every `msgbus-cli sub` exit with a "connection closed" message and a non-zero exit code. Nothing crashes or hangs.
4. *(If WSL/Linux is available)* `ctest --preset ninja-asan` is clean.

---

## 2. Components (assignable units)

| Comp. | Name | Tasks | Difficulty | Notes for assignment |
|---|---|---|---|---|
| **A** | Build & tooling | T01–T02 | ★★ | Do first. Blocks everyone. Best done by the most senior person, or paired. |
| **B** | Common | T03–T06 | ★ | Good first tasks for a junior. Pure C++, no I/O. |
| **C** | Protocol | T07–T12 | ★–★★ | Pure logic, very testable. One person can own the whole track. |
| **D** | Networking | T13–T16 | ★★★ | Async I/O and object lifetimes. This is the riskiest part, so give it a mentor and review closely. |
| **E** | Broker | T17–T23 | ★★–★★★ | T17–T18 are pure logic and can start early. T19+ need D. |
| **F** | Client & CLI | T24–T30 | ★★–★★★ | T24–T26 are pure logic and can start early. T27+ need D. |
| **G** | Wrap-up | T31 | ★ | Docs and demo. |

Difficulty: ★ = straightforward · ★★ = needs some design thought · ★★★ = concurrency or lifetimes involved; pair or review closely.

### Dependency graph

```mermaid
flowchart LR
    T01 --> T02
    T01 --> T03 & T04 & T05 & T06 & T07 & T25
    T06 --> T08
    T07 & T08 --> T09 --> T10
    T03 & T04 --> T11
    T09 & T11 --> T12
    T02 & T10 --> T13 --> T14
    T13 --> T15
    T12 & T14 & T15 --> T16
    T03 & T04 --> T17 --> T18
    T05 --> T18
    T12 & T14 & T18 --> T19 --> T20
    T15 & T20 --> T21 --> T22
    T16 & T21 --> T23
    T11 --> T24
    T03 & T04 --> T26
    T12 & T14 & T24 & T25 --> T27
    T26 & T27 --> T28 --> T29
    T21 & T28 --> T30
    T22 & T29 & T30 --> T31
```

**Suggested parallel tracks after T01:**
- Track 1 (protocol): T07 → T08 → T09 → T10 → T11 → T12
- Track 2 (pure logic): T03, T04, T05, T06 → T17 → T18 → T24, T25, T26
- Track 3 (networking, mentored): T02 → T13 → T14 → T15 → T16
- The tracks join at T19 (broker sessions) and T27 (client).

**Total estimate:** ≈ 90 focused hours. At junior pace, budget about +30%.

---

## 3. Conventions (apply to every task)

- **Namespaces:** `msgbus` (shared types and ids), `msgbus::protocol`, `msgbus::net`, `msgbus::broker`, `msgbus::client::detail`. The public client API stays in `msgbus`.
- **Files:** `snake_case.hpp` / `.cpp`, as in design.md §11. Each layer's headers go in `include/msgbus/<layer>/` and its `.cpp` files in `src/<layer>/`. Always include with the layer name: `#include "msgbus/protocol/frame.hpp"`. A layer may only include from itself and the layers below it; the `layering` test (`cmake/CheckLayering.cmake`) enforces this. The API that client users include is `msgbus/client/client.hpp` and `msgbus/client/types.hpp`.
- **Tests:** `tests/unit/<layer>/test_<thing>.cpp`, `tests/integration/test_<scenario>.cpp`, and shared helpers in `tests/support/`.
- **Errors:** decode and validation failures throw `msgbus::ProtocolError` (from T06). Async and network code uses `std::error_code`. Don't mix the two inside one function.
- **Threading rule (ADR-0004):** never touch another strand's state directly. Use `asio::post`. Each class's header must say which strand or thread its methods must be called from.
- **Logging:** use `spdlog` through the logging helper. Log per-frame detail at `trace`, connect and disconnect at `info`.
- **Playground:** `apps/playground/main.cpp` (`msgbus_playground`) uses the classes built so far the way the real program will, and logs each step. When a task adds something a caller would use, add a short `showX()` step there. It's for reading and running, not for testing: the tests stay the proof.

### Definition of Done (all tasks)
- [ ] Builds with `cmake --build --preset mingw-debug` and adds **no new warnings**.
- [ ] `ctest --preset mingw-debug` is green, and the task's listed tests exist and pass.
- [ ] The code is formatted with the repo's `.clang-format`.
- [ ] Each public class and function has a one-line comment, including its threading rule where one applies.
- [ ] If the task changes something in design.md, design.md is updated, plus decisions.md for real decisions.
- [ ] The work is reviewed via PR (plan.md §5).

---

## 4. Tasks

### Component A — Build & tooling

#### T01 · Split the build into layered libraries ★★ · 3 h · deps: —
**Description.** The repo currently has one library target, `msgbus`, containing `Buffer.cpp` and `tools/log.cpp`. Replace it with one static library per layer, as in design.md §3.2/§11:
- `msgbus_common`, `msgbus_protocol` (→ common), `msgbus_net` (→ protocol), `msgbus_broker` (→ net), `msgbus_client` (→ net). Each starts with one placeholder `.cpp` so it links. Each gets a `msgbus::<layer>` alias and calls `set_project_warnings` and `enable_sanitizers`.
- Move logging to `include/msgbus/common/logging.hpp` + `src/common/logging.cpp`, keeping the same API as `msgbus::tools::log`.
- Move the `Buffer` rule-of-five exercise and its test into `learning/`, as its own target `msgbus_learning`. This keeps it from being confused with the protocol's `BufferWriter`/`BufferReader`. `msgbus_app` stays as a demo until T22.
- Restructure `tests/` into `unit/`, `integration/` and `support/` folders, still producing one `msgbus_tests` executable.
- Pin `CMAKE_CXX_STANDARD 20` once at the top level.
- Headers go in `include/msgbus/<layer>/`, mirroring `src/<layer>/`, and are included as `"msgbus/<layer>/<file>.hpp"`. Add a `layering` CTest test (`cmake/CheckLayering.cmake`) that scans both folders and fails on an include from a layer that isn't below.

**Pass conditions**
- `cmake --preset mingw-debug` followed by a build succeeds from a clean `build/` folder.
- Existing Buffer tests still pass.
- Layering is enforced: adding `#include "msgbus/net/connection.hpp"` inside a `msgbus_protocol` source or header makes the `layering` test fail with that file and line. Check this by hand once, then revert.

**Test cases**
- Existing `test_buffer` passes unchanged.
- A new `tests/unit/common/test_logging.cpp` can call `init()` and `shutdown()` twice in a row without crashing.

#### T02 · Add Asio and CLI11 dependencies ★★ · 3 h · deps: T01
**Description.** Using FetchContent (same style as spdlog and GoogleTest), add:
- **Standalone Asio**, pinned to a release tag. It's header-only, so create an `INTERFACE` target `asio::asio` with its `include/` dir as `SYSTEM`, defining `ASIO_STANDALONE` and `ASIO_NO_DEPRECATED`. On Windows also define `_WIN32_WINNT=0x0A00` and link `ws2_32` and `mswsock`. `msgbus_net` links it `PUBLIC`.
- **CLI11**, pinned to a release tag, for the apps only.
- Make sure C++20 coroutines are enabled on every preset (GCC ≥ 11 with `-std=c++20`, MSVC with `/std:c++20`).

**Pass conditions**
- All presets that worked before still configure and build.
- The smoke test below passes on `mingw-debug`. This is the early check that MinGW + Asio + coroutines work together.

**Test cases**
- `AsioSmoke.CoroutineTimer`: `co_spawn` a coroutine that awaits a 10 ms `steady_timer` and sets a flag. `io.run()` returns and the flag is true.
- `AsioSmoke.LoopbackAccept`: open an acceptor on `127.0.0.1:0`, connect a socket to it, and accept. Both ends are open. This proves the Winsock link works.

---

### Component B — Common (`msgbus_common`)

#### T03 · Strong ids and IdGenerator ★ · 2 h · deps: T01
**Description.** `include/msgbus/common/ids.hpp`: a base class `IdBase` holding a `uint64_t` (`value()`, `valid()`, comparison; constructors and copy assignment are `protected`, so it can't be created, sliced or assigned through on its own) and three child classes `SessionId`, `SubscriptionId`, `MessageId`, each with an explicit constructor and its own `operator<=>` so different id types can't be compared. Shared `format_as` (spdlog printing) and `IdHash` (used by the `std::hash` specialisations). Chosen over a `StrongId<Tag>` template for readability; a test checks that all three behave the same. `0` means "invalid". `IdGenerator<Id>` hands out 1, 2, 3, … It isn't thread-safe; each owner uses it on its own strand.

**Pass conditions:** different id types can't be mixed (assigning a `SessionId` to a `SubscriptionId` doesn't compile), ids work as `unordered_map` keys, and `spdlog::info("{}", id)` compiles.
**Test cases:** generator starts at 1 and increments; default-constructed id is invalid (`!id.valid()`); equal and ordered comparisons work; usable in `std::unordered_set`; a compile-time check with `static_assert(!std::is_convertible_v<SessionId, SubscriptionId>)`.

#### T04 · Message, Headers and byte helpers ★ · 1.5 h · deps: T01
**Description.** `include/msgbus/common/message.hpp`: `using Bytes = std::vector<std::byte>;` and `using Headers = std::map<std::string, std::string>;`. `struct Message { MessageId id; std::string destination; Headers headers; Bytes payload; std::chrono::system_clock::time_point publishedAt; };` plus `using MessagePtr = std::shared_ptr<const Message>;` and a `makeMessage(...)` factory. Also add helpers `Bytes toBytes(std::string_view)` and `std::string toString(std::span<const std::byte>)`.

**Pass conditions:** `MessagePtr` can't be mutated (assignment through it doesn't compile); helpers round-trip.
**Test cases:** `toString(toBytes("héllo\0x"))` round-trips, including an embedded `\0` and non-ASCII UTF-8; `makeMessage` sets every field; two `MessagePtr` copies point to the same object (`use_count() == 2`).

#### T05 · Name validation ★ · 2 h · deps: T01
**Description.** `include/msgbus/common/names.hpp` + `src/common/names.cpp`: `bool isValidTopic(std::string_view)` and `bool isValidQueueName(std::string_view)`, following design.md §4.4: total length 1–255 bytes, segments separated by `.`, each segment matching `[A-Za-z0-9_-]+`, at most 32 segments. Also add `bool isValidPattern(std::string_view)` per §4.4. The MVP broker won't use wildcards yet, but the function is cheap to write now.

**Pass conditions:** all cases below pass in a single table-driven (parameterised) test.
**Test cases** (topic):
| Input | Valid? |
|---|---|
| `orders` | ✔ |
| `orders.eu.created` | ✔ |
| `a-b_c.D9` | ✔ |
| `""` | ✘ (empty) |
| `.orders` / `orders.` / `orders..eu` | ✘ (empty segment) |
| `orders.*` | ✘ (wildcard not allowed in a topic) |
| `orders eu` / `orders/eu` / `ördërs` | ✘ (bad characters) |
| 255-byte valid name | ✔ |
| 256-byte name | ✘ |
| 32 segments | ✔ |
| 33 segments | ✘ |

Pattern extras: `orders.*` ✔, `orders.#` ✔, `#` ✔, `orders.#.x` ✘ (`#` not last), `orders.*x` ✘ (`*` must be a whole segment).

#### T06 · Error codes and ProtocolError ★ · 2 h · deps: T01
**Description.** `include/msgbus/common/errors.hpp` + `src/common/errors.cpp`: `enum class ErrorCode : uint16_t` plus a `std::error_category` so `make_error_code(ErrorCode)` works. Also define `class ProtocolError : public std::runtime_error` that carries an `ErrorCode`. The design never fixed the codes, so this task proposes them (record them in design.md §4.3):

| Code | Name | Sent on wire? |
|---|---|---|
| 0 | `Ok` / normal disconnect | ✔ |
| 1 | `MalformedFrame` | ✔ |
| 2 | `UnsupportedVersion` | ✔ |
| 3 | `FrameTooLarge` | ✔ |
| 4 | `NotConnected` (request before CONNECT) | ✔ |
| 5 | `AlreadyConnected` | ✔ |
| 6 | `InvalidName` | ✔ |
| 7 | `UnknownSubscription` | ✔ |
| 8 | `NotSupported` (e.g. wildcards in MVP) | ✔ |
| 9 | `SlowConsumer` | ✔ (DISCONNECT reason) |
| 100 | `InternalError` | ✔ |
| 1000+ | `Timeout`, `ConnectionClosed`, `ConnectFailed` | ✘ (client-side only) |

**Pass conditions:** `std::error_code ec = ErrorCode::InvalidName;` compiles; `ec.message()` gives readable text; the category name is `"msgbus"`.
**Test cases:** every enum value has a non-empty message; unknown value `0x7777` gives "unknown error"; `ProtocolError(ErrorCode::FrameTooLarge, "x").code()` returns that code; `ErrorCode::Ok` converts to an error_code that is *false*.

---

### Component C — Protocol (`msgbus_protocol`)

#### T07 · BufferWriter ★ · 2 h · deps: T01
**Description.** `include/msgbus/protocol/buffer.hpp` + `src/protocol/buffer.cpp`: `BufferWriter` appends big-endian primitives to an internal `Bytes`, per design.md §4.2: `u8/u16/u32/u64`, `str` (u16 length + bytes), `bytes` (u32 length + raw), `headers` (u16 count + key/value `str`s), and `Bytes take()`. Strings longer than 65 535 bytes and more than 65 535 headers throw `ProtocolError(MalformedFrame)`.

**Pass conditions:** byte-exact output for the golden cases below.
**Test cases:** `u16(0x1234)` → `12 34`; `u32(1)` → `00 00 00 01`; `u64(0x0102030405060708)` → the bytes in that order; `str("ab")` → `00 02 61 62`; `str("")` → `00 00`; `bytes({})` → `00 00 00 00`; `headers({{"k","v"}})` → `00 01 00 01 6B 00 01 76`; a 65 536-byte string throws; `take()` leaves the writer empty.

#### T08 · BufferReader ★ · 2 h · deps: T06
**Description.** `BufferReader` over a `std::span<const std::byte>`, the mirror of T07: `u8()…u64()`, `str()`, `bytes()`, `headers()`, `remaining()`. Any read past the end throws `ProtocolError(MalformedFrame)` and never reads out of bounds.

**Pass conditions:** every type round-trips with `BufferWriter`; every truncation case throws.
**Test cases:** round trip of each primitive, including max values (`UINT64_MAX`); a mixed sequence `u8,str,u32,headers,bytes` round-trips; for each type, writing it and cutting the last byte throws; `str` whose length prefix (e.g. 10) is bigger than the remaining bytes (3) throws; `remaining()` is correct after each read; an empty span makes `u8()` throw.

#### T09 · FrameHeader, MessageType, Frame ★ · 2 h · deps: T07, T08
**Description.** `include/msgbus/protocol/frame.hpp` + `src/protocol/frame.cpp`: `enum class MessageType : uint8_t` with **all** codes from design.md §4.3, even ones not used yet. Flag constants `kFlagConfirm = 0x01` and `kFlagRedelivered = 0x02`. `struct FrameHeader { magic, version, type, flags, correlationId, payloadLength }` with `encode(std::span<std::byte, 16>)` and `static FrameHeader decode(std::span<const std::byte, 16>)`. The 3 reserved bytes are written as 0 and ignored on read. `struct Frame { FrameHeader header; Bytes payload; }`. Constants: `kMagic = 0x4D42`, `kVersion = 1`, `kHeaderSize = 16`, `kDefaultMaxFrameSize = 1 MiB`.

**Pass conditions:** header layout matches the diagram in design.md §4.1 byte for byte.
**Test cases:** a golden vector: type `Publish`, flags `0x01`, corr `7`, length `5` → `4D 42 01 14 01 00 00 00 00 00 00 07 00 00 00 05`; encode → decode round-trip; `decode` does *not* validate magic (that's FrameReader's job); `sizeof` checks aren't needed, since encoding is explicit and not a `memcpy` of the struct.

#### T10 · FrameReader (incremental de-framing) ★★ · 4 h · deps: T09
**Description.** `include/msgbus/protocol/frame_reader.hpp` + `src/protocol/frame_reader.cpp`: `FrameReader(uint32_t maxFrameSize)`, `void feed(std::span<const std::byte>)`, `std::optional<Frame> next()`. `next()` returns a frame only when the header *and* the full payload are buffered; otherwise `nullopt`. As soon as a header is complete, check: magic → `MalformedFrame`, version → `UnsupportedVersion`, `payloadLength > maxFrameSize` → `FrameTooLarge`. Do this **before** allocating the payload. On error, `next()` throws `ProtocolError`, and the reader stays failed: every later call throws again. Don't let the buffer grow without bound; consume the bytes you return.

**Pass conditions:** all cases below pass; no allocation larger than `maxFrameSize + 16`.
**Test cases**
1. One complete frame fed at once → one frame, then `nullopt`.
2. Same frame fed **one byte at a time** → `nullopt` until the last byte, then the frame.
3. Two frames in a single `feed` → two `next()` calls return both, in order.
4. 2.5 frames, then the rest → 2 frames, `nullopt`, then the 3rd after the second feed.
5. Split exactly at the header/payload boundary.
6. Zero-length payload.
7. Payload exactly `maxFrameSize` → OK; `maxFrameSize + 1` → throws `FrameTooLarge` *before* the payload bytes arrive.
8. Wrong magic → `MalformedFrame`; version 2 → `UnsupportedVersion`.
9. After an error, `next()` throws again even if valid bytes are fed.
10. 10 000 small frames in a loop → buffer size returns to 0 at the end.

#### T11 · Protocol message structs ★ · 1.5 h · deps: T03, T04
**Description.** `include/msgbus/protocol/messages.hpp`: one plain struct per MVP message type, with fields as in design.md §4.3: `ConnectMsg{clientName, heartbeatS}`, `ConnAckMsg{sessionId, heartbeatS, maxFrameSize}`, `DisconnectMsg{reason}`, `SubscribeMsg{pattern}`, `SubAckMsg{subscriptionId}`, `UnsubscribeMsg{subscriptionId}`, `OkMsg{}`, `PublishMsg{topic, headers, payload}`, `MessageMsg{subscriptionId, messageId, topic, headers, payload}`, `ErrorMsg{code, text}`. Each gets `bool operator==(const X&) const = default;` and a `static constexpr MessageType kType`. Then `using ProtocolMessage = std::variant<...all of them...>;`.

**Pass conditions:** compiles; `std::visit` over `ProtocolMessage` with an overload set covering all types compiles.
**Test cases:** a compile-only test that every struct's `kType` is unique (`static_assert` over the variant); default-constructed messages compare equal.

#### T12 · Codec ★★ · 4 h · deps: T09, T11
**Description.** `include/msgbus/protocol/codec.hpp` + `src/protocol/codec.cpp`:
- `Frame encode(const ProtocolMessage&, uint32_t correlationId = 0, uint8_t flags = 0)`.
- `ProtocolMessage decode(const Frame&)`. Throws `ProtocolError(MalformedFrame)` for a truncated payload, **trailing bytes** after the last field, or an unknown or not-yet-supported `type`. The last one gets `NotSupported`.
- Use `BufferWriter`/`BufferReader` internally, and `std::visit` for encode.

**Pass conditions:** every MVP message type round-trips; error cases throw the right code.
**Test cases**
- Parameterised round trip: for each of the 10 types, `decode(encode(m)) == m`, and `header.type == kType`.
- `PublishMsg` with an empty payload, a 64 KiB payload, a payload containing `00` bytes, and 3 headers.
- Correlation id and flags are copied into the header.
- Truncated: drop the last byte of an encoded `MessageMsg` → `MalformedFrame`.
- Trailing garbage: append 1 byte → `MalformedFrame`.
- Unknown type `0x50` → `MalformedFrame`; known but non-MVP type `QueueDeclare (0x20)` → `NotSupported`.
- `payloadLength` in the header equals `payload.size()`.

---

### Component D — Networking (`msgbus_net`) ★★★ (mentored)

> Read first: Asio's C++20 coroutine echo server example, and design.md §5–6.2. The #1 bug source here is **object lifetime**: a coroutine must hold a `shared_ptr` to its `Connection` (`shared_from_this()`) for as long as it runs.

#### T13 · Connection: read side and close ★★★ · 4 h · deps: T02, T10
**Description.** `include/msgbus/net/connection.hpp` + `src/net/connection.cpp`: `class Connection : public std::enable_shared_from_this<Connection>`. It's built from a connected `tcp::socket`, with its own strand (`asio::make_strand`) and a `maxFrameSize`.
- `class ConnectionHandler` (interface, same header): `virtual void onFrame(Frame&&) = 0; virtual void onClosed(std::error_code) = 0;`. The broker's `Session` (T19) and the client's `ClientImpl` (T27) implement it. (First built with two `std::function` callbacks; changed to an interface after review, because "Go to Implementations" finds an interface's users and it can't find a lambda's.)
- `void start(std::shared_ptr<ConnectionHandler> handler)` sets `TCP_NODELAY` and `co_spawn`s `readLoop()` on the strand.
- `readLoop` reads up to 64 KiB at a time, feeds a `FrameReader`, and calls `handler->onFrame(Frame&&)` for each complete frame, on the strand. On EOF, a socket error, or a `ProtocolError`, it calls `close(ec)`. MVP: framing errors close the connection without sending ERROR first (that's in the backlog).
- `void close(std::error_code reason)`: idempotent; cancels and closes the socket; calls `handler->onClosed(reason)` **exactly once**; drops its `shared_ptr` to the handler first, to break the Connection ↔ Session `shared_ptr` cycle.
- `executor()` returns the strand, so the owner (Session) can run on the same strand. `remoteEndpoint()` returns a string for logs.
- Threading rule, written in the header: all methods except `executor()` must be called on the connection's strand.

**Pass conditions:** the test cases pass; the `Connection` destructor runs once the peer disconnects and the owner drops its pointer (check with a `weak_ptr` that expires).
**Test cases** (loopback socket pair, from a small `tests/support/socket_pair.hpp` helper):
- The peer writes 3 frames in one `write` → `onFrame` is called 3 times, in order.
- The peer writes one frame byte by byte → `onFrame` is called once.
- The peer closes → `onClosed` is called once with `asio::error::eof`.
- The peer sends bad magic → `onClosed` is called with `MalformedFrame`.
- `close()` called twice → `onClosed` is called once.
- After close and dropping all references → the `weak_ptr<Connection>` has expired.

#### T14 · Connection: write side, bounded outbox ★★★ · 4 h · deps: T13
**Description.** Add to `Connection`:
- `bool send(Frame)` (on the strand): encodes the 16-byte header plus payload into one buffer and appends it to `std::deque<Bytes> outbox_`. Returns `false` *without* queueing if `outboxBytes_ + size > outboxLimit` (constructor parameter, default 8 MiB). The caller decides what to do; the Session will disconnect.
- One `writeLoop()` coroutine drains the outbox with `async_write`. Use the classic "timer as condition variable" pattern: a `steady_timer` set to `max()` and cancelled by `send()` to wake the loop. Never run two `async_write`s at once.
- `void closeAfterFlush(std::error_code reason)`: stops reading, lets the write loop finish the outbox, then calls `close(reason)`. The Session needs this so an ERROR or DISCONNECT frame actually reaches the peer.
- `size_t outboxBytes() const` for tests and stats.

**Pass conditions:** frames arrive at the peer complete and in order; the limit is enforced; `closeAfterFlush` delivers everything queued before it.
**Test cases**
- Send 1 000 frames of random sizes (0–4 KiB) → the peer's `FrameReader` reassembles all 1 000 in order with identical payloads.
- With `outboxLimit = 10 KiB` and a peer that **doesn't read**, keep sending 1 KiB frames → eventually `send()` returns `false`, and `outboxBytes() <= 10 KiB`.
- `send(ERROR)` then `closeAfterFlush()` → the peer receives the ERROR frame, then EOF.
- `send()` after `close()` → returns `false` and doesn't crash.

#### T15 · TcpServer (accept loop) ★★ · 3 h · deps: T13
**Description.** `include/msgbus/net/tcp_server.hpp` + `src/net/tcp_server.cpp`: `TcpServer(asio::io_context&, NewConnectionHandler&)`, where `NewConnectionHandler` is an interface with `virtual void onNewConnection(std::shared_ptr<Connection>) = 0`. (First written with a `std::function` factory; changed to an interface so "Go to Implementations" finds every implementer.) `void listen(const tcp::endpoint&)` opens, sets `reuse_address`, binds, listens, and `co_spawn`s `acceptLoop()`. `uint16_t localPort() const` returns the real port (tests use port 0). `void stop()` closes the acceptor; the loop exits quietly on `operation_aborted`. A failed `accept` (other than abort) is logged and the loop continues.

**Pass conditions:** tests can start a server on `127.0.0.1:0` and connect to `localPort()`. Use 127.0.0.1, not 0.0.0.0, in tests so Windows Firewall doesn't prompt.
**Test cases:** 10 clients connect → `onNewConnection` is called 10 times with distinct connections; `stop()` → later connect attempts fail with `connection_refused`; `stop()` twice doesn't crash; `listen` on a port already in use → throws `std::system_error`.

#### T16 · Raw test client and echo integration test ★★ · 3 h · deps: T12, T14, T15
**Description.** Two pieces:
1. `tests/support/raw_client.hpp/.cpp`: a simple test helper that integration tests will reuse. `RawClient::connect(port)`, `send(const ProtocolMessage&, corrId = 0)`, `sendRaw(std::span<const std::byte>)`, `std::optional<ProtocolMessage> receive(std::chrono::milliseconds timeout)`, `lastHeader()` (the last received frame's header, for the correlation id), `bool waitClosed(timeout)`, and `close()`. Implement it with its own `io_context` and `run_for(timeout)` so tests never hang.
2. `tests/integration/test_echo.cpp`: a test-only echo server (TcpServer + Connections that `send` every received frame back).

**Pass conditions:** the echo tests pass reliably; run the suite 20 times in a row with `ctest --repeat until-fail:20`.
**Test cases:** 1 client sends 100 frames → all echoed in order; **100 clients × 10 frames each**, concurrently → every client gets its own 10 back; a client disconnects mid-stream → the server keeps serving the others; `receive()` with nothing incoming returns `nullopt` after the timeout instead of hanging.

---

### Component E — Broker (`msgbus_broker`)

> **Design refinement (please confirm):** to keep the broker core testable without sockets, `Broker` is plain synchronous C++ that must only be called on the broker strand. Sessions post lambdas to that strand. The broker reaches sessions through a small interface, `SessionSink { virtual SessionId id() const; virtual void deliverMessage(MessagePtr, SubscriptionId) = 0; }`, held as `std::weak_ptr<SessionSink>`. `Session` implements `deliverMessage` by posting to its own strand. Unit tests use a fake sink that just records calls.

#### T17 · TopicRouter (exact match) ★ · 2.5 h · deps: T03, T04
**Description.** `include/msgbus/broker/topic_router.hpp` + `src/broker/topic_router.cpp`: `struct Subscription { SubscriptionId id; SessionId sessionId; std::string topic; std::weak_ptr<SessionSink> sink; };`. `TopicRouter` provides `add(Subscription)`, `bool remove(SubscriptionId)`, `void removeSession(SessionId)`, `std::vector<Subscription> match(std::string_view topic) const`, and `size()`. MVP uses exact string matching: `unordered_map<string, vector<SubscriptionId>>` plus `unordered_map<SubscriptionId, Subscription>`. Keep the interface so the trie (backlog) can replace the internals later.

**Pass conditions:** all cases pass; no empty topic buckets are left behind after removal.
**Test cases:** one sub, matching publish → 1 result; a different topic → 0; 3 subs on the same topic → 3; the same session subscribed twice to one topic → 2 results, one per subscription id; `remove` → no longer matched and returns `true`, and removing again returns `false`; `removeSession(S1)` removes only S1's subs; `orders` doesn't match `orders.created` (exact match only); after removing everything, `size() == 0` and internal maps are empty.

#### T18 · Broker core ★★ · 4 h · deps: T05, T17
**Description.** `include/msgbus/broker/broker.hpp` + `src/broker/broker.cpp`: synchronous, not thread-safe (see the note above).
- `SubscriptionId subscribe(std::weak_ptr<SessionSink>, SessionId, std::string topic)`
- `bool unsubscribe(SessionId, SubscriptionId)`: only the owning session may remove its subscription; otherwise returns `false`.
- `MessageId publish(std::string topic, Headers, Bytes)` assigns a `MessageId`, builds one `MessagePtr`, and calls `deliverMessage` on every matching live sink. An expired `weak_ptr` is skipped and that subscription removed.
- `void onSessionClosed(SessionId)`
- `BrokerStats stats() const` with counters: published, delivered, subscriptions.

The broker does not validate names; the Session does that before calling.

**Pass conditions:** all cases pass with fake sinks; no asio needed in these tests.
**Test cases:** fan-out to 3 sinks → each gets the **same** `MessagePtr` (pointer-equal) and correct subscription ids; a publisher subscribed to its own topic receives its own message (there's no "no-local" option); publish with no subscribers → returns an id, 0 deliveries; message ids are strictly increasing; an expired sink is skipped and its subscription removed; `unsubscribe` by a different session → `false`, still subscribed; `onSessionClosed` → no further deliveries to that session; stats counters are correct after a scripted sequence.

#### T19 · Session: lifecycle and CONNECT ★★★ · 4 h · deps: T12, T14, T18
**Description.** `include/msgbus/broker/session.hpp` + `src/broker/session.cpp`: `class Session : public SessionSink, public net::ConnectionHandler, public std::enable_shared_from_this<Session>`. It owns a `shared_ptr<Connection>` and runs on the connection's strand. It holds a reference to the `Broker` plus the broker strand.
- States: `AwaitingConnect → Active → Closed` (design.md §7.3).
- `start()` calls `connection->start(shared_from_this())`, so the Connection calls the Session's `onFrame`/`onClosed`. Each frame is decoded with the Codec. A decode error sends `ERROR(code)` then `closeAfterFlush`.
- `CONNECT` in `AwaitingConnect`: stores the client name and replies `CONNACK{sessionId, heartbeatS = 0 (disabled in MVP), maxFrameSize}` with the request's correlation id.
- Any other frame in `AwaitingConnect` → `ERROR(NotConnected)` + close. A second `CONNECT` → `ERROR(AlreadyConnected)` + close.
- `DISCONNECT` from the client → close normally.
- On close: post `broker.onSessionClosed(id)` to the broker strand, exactly once.
- The session id is allocated by whoever creates sessions (T21). For this task, take it as a constructor argument.

**Pass conditions:** tests use a real `Connection` over a socket pair, with `RawClient` or the T13 helper as the peer, and a real `Broker`.
**Test cases:** CONNECT → CONNACK with the same correlation id and a non-zero session id; PUBLISH before CONNECT → ERROR `NotConnected`, then the socket closes; double CONNECT → ERROR `AlreadyConnected` + close; garbage payload in a CONNECT frame → ERROR `MalformedFrame` + close; client DISCONNECT → socket closes and `onSessionClosed` is called once; peer drops the socket → `onSessionClosed` is called once and the `Session` is destroyed (weak_ptr expires).

#### T20 · Session: subscribe, publish, deliver ★★★ · 4 h · deps: T19
**Description.** Handlers for the `Active` state:
- `SUBSCRIBE`: if `isValidTopic` fails → if `isValidPattern` passes, `ERROR(NotSupported, "wildcards not supported yet")`; otherwise `ERROR(InvalidName)`. The connection stays open either way. If valid, post to the broker strand: call `broker.subscribe`, then post back to the session strand to send `SUBACK{id}` with the request's correlation id. Remember the subscription id locally.
- `UNSUBSCRIBE`: post; on success send `OK`, otherwise `ERROR(UnknownSubscription)`.
- `PUBLISH`: validate the topic (invalid → `ERROR(InvalidName)`, keep the connection); post `broker.publish`. In the MVP the `CONFIRM` flag is ignored (no PUBACK).
- `deliverMessage(msg, subId)`: may be called from the broker strand; post to own strand, then `conn->send(MESSAGE{...})`. If `send` returns `false` → `send DISCONNECT(SlowConsumer)` is impossible because the outbox is full, so just log a warning and `close(SlowConsumer)`.
- Why the ordering is safe: SUBACK and later MESSAGEs are both posted from the broker strand to the session strand, so the client always sees SUBACK first. Add a comment saying so.

**Pass conditions:** the tests below pass.
**Test cases:** SUBSCRIBE `orders.created` → SUBACK with the same correlation id; then publishing to it from a second session → MESSAGE with the matching subscription id, topic, headers and payload; SUBSCRIBE `orders.*` → ERROR `NotSupported` and the connection stays usable; SUBSCRIBE `bad topic` → ERROR `InvalidName`; PUBLISH to `bad..topic` → ERROR `InvalidName`; UNSUBSCRIBE a valid id → OK and no more MESSAGEs; UNSUBSCRIBE an unknown id → ERROR `UnknownSubscription`; slow consumer: a subscriber that never reads, outbox limit 64 KiB, publish 1 000 × 1 KiB → that subscriber gets disconnected and other subscribers still receive every message.

#### T21 · SessionRegistry and BrokerServer ★★ · 3 h · deps: T15, T20
**Description.**
- `SessionRegistry`: `add(shared_ptr<Session>)`, `remove(SessionId)`, `closeAll()`, `size()`. It's mutex-protected because it's touched from the accept path and from session close; it's not on the hot path.
- `BrokerServer(BrokerConfig)` is the composition root (design.md §6.3). It owns the `io_context`, `N` `std::jthread`s (default 1), the broker strand, the `Broker`, the `TcpServer` and the `SessionRegistry`. It implements `NewConnectionHandler`: `onNewConnection` allocates a `SessionId`, creates a `Session`, registers it, and starts it. Sessions remove themselves from the registry on close. Methods: `start()` (non-blocking: listens and starts threads), `uint16_t port() const`, `shutdown()` (stop accepting → `closeAll()` sends `DISCONNECT(Ok)` via `closeAfterFlush` → wait up to 1 s → stop the io_context → join threads; idempotent, also called by the destructor).
- `BrokerConfig`: `listen` endpoint, `threads`, `maxFrameSize`, `outboxMaxBytes`.

**Pass conditions:** an integration test can create `BrokerServer{127.0.0.1:0}`, `start()`, use `port()`, and the destructor shuts down cleanly.
**Test cases:** start + shutdown with no clients finishes in under 1 s; with 5 connected RawClients, shutdown → each receives `DISCONNECT` then EOF; `shutdown()` twice is fine; after a client disconnects, `registry.size()` drops back (poll with a timeout).

#### T22 · `msgbusd` executable ★ · 2.5 h · deps: T21
**Description.** `apps/msgbusd/main.cpp`, replacing the demo `msgbus_app`; the Buffer demo stays in `learning/`. CLI11 flags as in design.md §10, MVP subset: `--listen` (default `0.0.0.0:7878`), `--threads` (default 1), `--max-frame-size`, `--outbox-max-bytes`, `--log-level`. It initialises logging, starts `BrokerServer`, waits for Ctrl+C / SIGTERM with `asio::signal_set` (on its own small io_context or the server's), then calls `shutdown()`. It logs `listening on <addr>:<port>` at info level.

**Pass conditions:** `msgbusd --help` lists the flags; Ctrl+C exits with code 0 within 2 s; an invalid `--listen abc` prints an error and exits with code 1.
**Test cases** (manual, written down in the PR): start → Ctrl+C → clean exit; `--listen 127.0.0.1:0` logs the real port chosen; a port already in use → readable error and exit code 1.

#### T23 · Broker integration tests (Demo 1) ★★ · 3.5 h · deps: T16, T21
**Description.** `tests/integration/test_broker_pubsub.cpp`: a fixture that starts `BrokerServer` on port 0 and gives a helper `RawClient connected(name)` that does the CONNECT/CONNACK handshake. These tests talk raw protocol, so they pin down the broker's behaviour independently of the client library.

**Pass conditions:** all pass, 20/20 repeated runs.
**Test cases:** **Demo 1:** 1 publisher, 3 subscribers on `orders.created`, publish 100 messages → each subscriber gets all 100, in publish order; topic isolation: a subscriber of `a` receives nothing published to `b`; unsubscribe stops delivery; a subscriber disconnects, then publishing continues and other subscribers are unaffected; two publishers interleaving → each subscriber sees each publisher's messages in that publisher's order; reconnect with a new connection → gets a new session id, and old subscriptions are gone.

---

### Component F — Client library (`msgbus_client`) and CLI

#### T24 · PendingRequests ★ · 2 h · deps: T11
**Description.** `include/msgbus/client/pending_requests.hpp` + `src/client/pending_requests.cpp`: maps correlation id → `std::promise<ProtocolMessage>`, mutex-protected. `std::pair<uint32_t, std::future<ProtocolMessage>> add()` allocates ids from 1 and wraps around, skipping 0 and ids still in use. `bool complete(uint32_t, ProtocolMessage)` returns `false` for an unknown id. `bool fail(uint32_t, std::error_code)` and `void failAll(std::error_code)` set an exception (`std::system_error`). It also stores optional per-request context; see T28.

**Test cases:** add → complete → the future holds that message; complete with an unknown id → `false`; `failAll` → every pending future throws `std::system_error` with that code; ids are unique across 10 000 adds; complete from another thread wakes a waiter (`future.wait_for` < 1 s).

#### T25 · CallbackDispatcher ★★ · 3 h · deps: T01
**Description.** `include/msgbus/client/callback_dispatcher.hpp` + `src/client/callback_dispatcher.cpp`: `CallbackDispatcher(size_t workers = 1)`, `bool post(std::function<void()>)` (returns `false` after stop), and `void stop()`. On stop it stops accepting tasks, runs the ones already queued, joins the workers, and is idempotent; the destructor calls it. Exceptions thrown by a task are caught and logged, and the worker keeps going. Implement with `std::mutex`, `std::condition_variable` and `std::jthread`.

**Test cases:** 1 worker, 1 000 tasks append to a vector → order preserved; a task throws → the next task still runs; `stop()` runs the remaining queued tasks then returns; `post` after `stop` → `false`; 4 workers, 4 tasks that wait on a shared latch → all complete, which proves they run in parallel; tasks run on a thread different from the poster's.

#### T26 · HandlerTable ★ · 1 h · deps: T03, T04
**Description.** `include/msgbus/client/handler_table.hpp` + `src/client/handler_table.cpp`: thread-safe `SubscriptionId → MessageHandler` with `add`, `remove`, and `std::optional<MessageHandler> find` (returns a copy, so the caller can run it without holding the lock). The public types `MessageHandler` and `ReceivedMessage` go in `include/msgbus/client/types.hpp`, per design.md §6.4.

**Test cases:** add/find/remove; find on a missing id → `nullopt`; concurrent add/remove/find from 4 threads for 1 s → no crash (useful later under TSan).

#### T27 · Client: connect and close ★★★ · 5 h · deps: T12, T14, T24, T25
**Description.** `include/msgbus/client/client.hpp` (public, pimpl) + `src/client/client.cpp`, plus `include/msgbus/client/client_impl.hpp` + `src/client/client_impl.cpp`. `ClientOptions` (design.md §6.4, MVP subset: `host`, `port`, `clientName`, `callbackThreads`, plus a new `connectTimeout = 5 s`). `ClientImpl` owns an `io_context` and an executor work guard on one `std::jthread`, and a `Connection`.
- `std::future<void> connect()`: resolve, connect, start the Connection, send `CONNECT` with a correlation id from `PendingRequests`. The future succeeds on `CONNACK`; it fails with `ConnectFailed` on refusal, `Timeout` after `connectTimeout`, or an error code when `ERROR` arrives.
- `ClientImpl` implements `net::ConnectionHandler`. `onFrame` (io thread): decode; for replies with a correlation id, call `pending.complete(...)`.
- `onClosed`: `pending.failAll(ConnectionClosed)`, and set state to `Closed`.
- `void close()`: send `DISCONNECT(Ok)` with `closeAfterFlush`, wait up to 1 s, stop the io_context, join, stop the dispatcher. Idempotent; the destructor calls it. Must not deadlock when called from inside a callback (dispatcher thread): detect this and don't join yourself.

**Pass conditions:** integration tests against a real `BrokerServer`.
**Test cases:** connect to a running broker → the future becomes ready in under 1 s; connect to a port with nothing listening → the future throws `ConnectFailed`; the broker accepts but never answers (use a bare `TcpServer` as a fake) → `Timeout` after `connectTimeout`; destroying a `Client` without calling `close()` → no hang, no crash; `close()` twice is fine; broker shutdown while connected → the client sees the close and pending futures throw `ConnectionClosed`.

#### T28 · Client: publish, subscribe, SubscriptionHandle ★★★ · 5 h · deps: T26, T27
**Description.**
- `void publish(std::string_view topic, std::span<const std::byte> payload, Headers = {})`: validates the topic client-side (`std::invalid_argument`), copies the data, posts to the io thread, and sends `PUBLISH`. It's fire-and-forget. If not connected → throws `std::system_error(NotConnected)`.
- `SubscriptionHandle subscribe(std::string_view topic, MessageHandler)`: sends `SUBSCRIBE` and **blocks** until `SUBACK` or `ERROR`, with a timeout. On SUBACK it returns a handle; on ERROR it throws `std::system_error` with the broker's code.
- **Race to avoid:** a MESSAGE can arrive on the io thread right after SUBACK, before the user thread wakes up. So the handler must be put into the `HandlerTable` **on the io thread when SUBACK is processed**. Store the handler as the pending request's context (T24) and insert it before completing the promise.
- `onFrame(MESSAGE)`: `handlers.find(subId)` → `dispatcher.post` with a task that builds a `ReceivedMessage` view over an owned copy of the data and calls the handler. An unknown subscription id is logged at debug level and dropped.
- `SubscriptionHandle`: move-only. `unsubscribe()` removes the handler immediately and sends `UNSUBSCRIBE` without waiting for the reply. The destructor calls `unsubscribe()`. It holds a `weak_ptr<ClientImpl>`, so it's safe if the Client is destroyed first.

**Pass conditions:** the tests below pass, 20/20 repeated runs.
**Test cases:** subscribe then publish from the same client → the callback is called once with the right topic, payload and headers; the callback runs on a thread that is neither the test thread nor the io thread (record `std::this_thread::get_id()`); subscribe `orders.*` → throws with `NotSupported`; publish `bad topic` → `std::invalid_argument`; handle goes out of scope → no further callbacks; moving a handle keeps the subscription alive; handle outlives Client → no crash; publish immediately after subscribe returns, 1 000 times in a loop → no message lost (this guards the race above).

#### T29 · `msgbus-cli` ★ · 2.5 h · deps: T28
**Description.** `apps/msgbus-cli/main.cpp` (CLI11 subcommands): global `--host` (default 127.0.0.1) and `--port` (default 7878).
- `pub <topic> <text> [--count N] [--header k=v ...]` publishes the text N times, then closes.
- `sub <topic>` prints `<topic>: <payload as text>` for each message until Ctrl+C (exit 0) or the broker goes away (prints `connection closed`, exits 2).
- Errors such as connect failure or an invalid topic print a short message and exit 1.

**Pass conditions:** the MVP demo from §1 works by hand.
**Test cases** (manual, written down in the PR): the demo in §1; `pub` with nothing listening → "could not connect to 127.0.0.1:7878", exit code 1; `sub "orders.*"` → "wildcards are not supported yet", exit code 1; stopping `msgbusd` while `sub` runs → "connection closed", exit code 2.

#### T30 · Client integration tests (Demo 2) ★★ · 3.5 h · deps: T21, T28
**Description.** `tests/integration/test_client_pubsub.cpp`: a fixture with an in-process `BrokerServer` on port 0 and real `Client`s. Wait for callbacks with a helper such as `waitFor(predicate, timeout)` and never with a fixed `sleep`.

**Test cases:** **Demo 2:** 3 client subscribers + 1 client publisher, 100 messages → each subscriber's callback receives 100 in order; topic isolation; unsubscribe via handle; one subscriber closes and the others are unaffected; a callback that throws doesn't stop later callbacks; `close()` called from inside a callback doesn't deadlock; broker shutdown → a subscribed client notices within 2 s (connection state is closed and new `publish` throws).

---

### Component G — Wrap-up

#### T31 · MVP docs and demo ★ · 2 h · deps: T22, T29, T30
**Description.** Update `README.md` (build, run `msgbusd`, the CLI demo, the MVP's known limitations from §1). Sync `design.md` with the code: error codes (T06), the `SessionSink` refinement (T18), `connectTimeout`, and the FetchContent build (ADR-0009). Add `scripts/demo.ps1`, which starts `msgbusd`, 3 `sub`s and 1 `pub` in separate windows.
**Pass conditions:** a new team member can follow the README from a clean clone to a working demo without asking questions. Test this with someone who didn't work on the code.

---

## 5. Risks to watch in the MVP

| Risk | Where | Mitigation |
|---|---|---|
| MinGW + Asio + coroutines toolchain issues | T02 | The smoke tests in T02 catch it on day one. Fallback: the `vs2022` preset, or a newer MinGW (GCC ≥ 13). |
| Lifetime bugs (use-after-free, sessions never destroyed) | T13–T14, T19 | Every lifetime test checks that a `weak_ptr` expires; run `ninja-asan` on WSL when possible; senior review. |
| Flaky timing in integration tests | T16, T23, T30 | No fixed sleeps; use `waitFor` with timeouts; port 0; run 20× in the PR. |
| SUBACK/MESSAGE race in the client | T28 | Register the handler on the io thread before completing the promise; covered by a dedicated test. |

## 6. After the MVP (milestones, to be broken into tasks the same way)

| Milestone | Contents | Design ref |
|---|---|---|
| **M2 — Queues** | `MessageQueue` (pure logic first: ready/unacked, round-robin, prefetch credit, ack/nack, requeue to front, overflow), `QueueManager`, queue frames in the Codec, Session handlers, client `declareQueue`/`send`/`consume`/`Delivery`/`ConsumerHandle`, `work_queue` example (Demo 3) | §2, §6.3, §7.2 |
| **M3 — Robustness** | `TopicTrie` with `*`/`#`; handshake timeout; PING/PONG heartbeats; ERROR before close on framing errors; publisher confirms (PUBACK); `drop_newest` slow-consumer policy; client auto-reconnect + resubscribe; graceful drain on shutdown; `--threads N` + TSan | §4, §8, §9 |
| **M4 — Hardening & v1.0** | GitHub Actions (Windows + Linux), fuzz target for FrameReader + Codec, benchmarks, `docs/protocol.md`, `v1.0` | §12, plan P7 |
