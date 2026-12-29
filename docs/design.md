# msgbus — System Design

> Status: **Draft v0.1** (2026-12-14) · Owner: Emre · Language: C++20
> Companion docs: [plan.md](plan.md) (roadmap, estimates, learning path) · [decisions.md](decisions.md) (ADR log)

---

## 1. Goals and non-goals

### Goals (v1)
1. **One broker process** (`msgbusd`) that accepts many clients over TCP.
2. **Publish/subscribe (topics):** a message published to a topic is delivered to **every** matching subscriber (fan-out).
3. **Point-to-point (queues):** a message sent to a queue is delivered to **exactly one** of the queue's consumers (competing consumers), with acknowledgements and redelivery.
4. **Client library** (`msgbus::Client`) where applications register **callbacks** that run when a message arrives.
5. Hierarchical topic names with wildcards (`orders.*.created`, `orders.#`).
6. Clear behaviour under stress: bounded memory, back-pressure, slow-consumer handling, heartbeats, clean shutdown.
7. Builds and runs on **Windows (MSVC)** and **Linux (GCC/Clang)**.

### Non-goals (v1) — candidates for later phases
- Persistence to disk (designed for via `IMessageStore`, implemented in a stretch phase).
- TLS, authentication, authorization.
- Clustering / replication / multiple brokers.
- Exactly-once delivery, transactions.
- Compatibility with existing protocols (AMQP, MQTT, STOMP). We design our own small binary protocol, borrowing ideas from them.

---

## 2. Core concepts and semantics

| Concept | Meaning |
|---|---|
| **Message** | Immutable unit of data: `id`, `destination`, `headers` (string→string), `payload` (bytes), `publishedAt`. Shared between recipients via `std::shared_ptr<const Message>` (no copy on fan-out). |
| **Topic** | Named channel for pub/sub. Dot-separated segments: `orders.eu.created`. Topics are **not declared**; they exist while someone publishes/subscribes. |
| **Topic pattern** | What a subscriber subscribes to. `*` = exactly one segment, `#` = zero or more trailing segments (`#` only allowed as last segment). |
| **Subscription** | (session, pattern) pair with a broker-assigned `SubscriptionId`. |
| **Queue** | Named, **declared** buffer for point-to-point messaging. Holds messages until a consumer acknowledges them. |
| **Consumer** | A session attached to a queue with a **prefetch** limit (max un-acked deliveries). |
| **Delivery tag** | Per-queue id of one delivery attempt; used in ACK/NACK. |
| **Session** | Broker-side state of one connected client (one TCP connection). |

### Delivery guarantees

| | Topics | Queues |
|---|---|---|
| Recipients | All matching subscribers | One consumer (round-robin among consumers with free credit) |
| Guarantee | **At-most-once**. If a subscriber is offline or too slow, it misses messages. | **At-least-once** (while broker runs). Un-acked messages are redelivered if the consumer disconnects or NACKs with `requeue=true`. |
| Ordering | Per publisher connection → per subscriber: FIFO. | FIFO dequeue; redelivered messages go back to the **front**, so strict ordering is not guaranteed with >1 consumer or redelivery. |
| Retention | None (fire-and-forget). | In memory until acked (v1); on disk in the persistence phase. |
| Flow control | Bounded per-session outbox; slow-consumer policy (drop or disconnect). | Credit-based: broker never has more than `prefetch` un-acked messages per consumer. |

**Publisher confirms (optional):** a PUBLISH/SEND frame with the `CONFIRM` flag gets a `PUBACK` once the broker has routed/enqueued it. Lets producers know the broker accepted the message.

---

## 3. Architecture overview

### 3.1 Big picture

```mermaid
flowchart LR
    subgraph Apps["Client applications"]
        P["Publisher app<br/>msgbus::Client"]
        S["Subscriber app<br/>msgbus::Client"]
        W["Queue workers<br/>msgbus::Client"]
    end

    subgraph D["msgbusd (broker process)"]
        TS["TcpServer<br/>(accept loop)"]
        SR["SessionRegistry"]
        SE["Session x N<br/>(one per connection)"]
        BR["Broker core<br/>(single strand)"]
        TR["TopicRouter<br/>(TopicTrie)"]
        QM["QueueManager"]
        MQ["MessageQueue x M"]
        ST[("IMessageStore<br/>(stretch: WAL)")]
    end

    P -- "TCP frames" --> TS
    S -- "TCP frames" --> TS
    W -- "TCP frames" --> TS
    TS --> SE
    TS --> SR
    SE <--> BR
    BR --> TR
    BR --> QM
    QM --> MQ
    MQ -.-> ST
```

### 3.2 Library layering

The code is split into small static libraries with a strict dependency direction (lower layers never include upper layers). This keeps the broker and the client sharing the same protocol and networking code.

```mermaid
flowchart BT
    common["msgbus_common<br/>Message, ids, errors, logging, config"]
    protocol["msgbus_protocol<br/>Frame, Codec, FrameReader, message structs"]
    net["msgbus_net<br/>Connection, TcpServer"]
    broker["msgbus_broker<br/>Broker, Session, TopicRouter, QueueManager"]
    client["msgbus_client<br/>Client, CallbackDispatcher"]
    msgbusd["apps/msgbusd"]
    cli["apps/msgbus-cli"]
    examples["examples/*"]

    protocol --> common
    net --> protocol
    broker --> net
    client --> net
    msgbusd --> broker
    cli --> client
    examples --> client
```

### 3.3 Third-party dependencies (via vcpkg manifest)

| Library | Use |
|---|---|
| **standalone Asio** | Async TCP, timers, strands, C++20 coroutines (`asio::awaitable`). See ADR-0001. |
| **spdlog** | Logging. |
| **GoogleTest** | Unit + integration tests. |
| **CLI11** | Command-line parsing for `msgbusd` and `msgbus-cli`. |
| **Google Benchmark** | Micro-benchmarks (codec, trie). |
| *(later)* nlohmann-json or toml++ | Config file. |

---

## 4. Wire protocol (v1)

Binary, length-prefixed frames over TCP. TCP is a byte stream, so **framing** is the protocol's first job: the reader must handle partial frames and several frames in one `read`.

### 4.1 Frame header (16 bytes, big-endian)

```
 0      2      3      4      5             8                12               16
 +------+------+------+------+-------------+----------------+----------------+
 | 'MB' | ver  | type | flags| reserved(3) | correlation_id | payload_length |  payload ...
 +------+------+------+------+-------------+----------------+----------------+
   u16    u8     u8     u8                     u32               u32
```

- `magic` = `0x4D42` ("MB") – detects garbage / wrong port quickly.
- `ver` = `1`.
- `flags`: bit0 `CONFIRM` (producer wants PUBACK), bit1 `REDELIVERED` (on DELIVER), others reserved = 0.
- `correlation_id`: set by the client on requests; the broker copies it into the reply (SUBACK, PUBACK, ERROR…). `0` = no reply expected.
- `payload_length` ≤ `max_frame_size` (default **1 MiB**, negotiated in CONNACK). Bigger → ERROR + disconnect.

### 4.2 Payload primitives

| Type | Encoding |
|---|---|
| `u8/u16/u32/u64` | big-endian |
| `str` | `u16` length + UTF-8 bytes |
| `bytes` | `u32` length + raw bytes |
| `headers` | `u16` count + count × (`str` key, `str` value) |

### 4.3 Message types

| Code | Name | Direction | Payload | Reply |
|---|---|---|---|---|
| 0x01 | CONNECT | C→B | `str client_name`, `u16 heartbeat_s` | CONNACK |
| 0x02 | CONNACK | B→C | `u64 session_id`, `u16 heartbeat_s`, `u32 max_frame_size` | – |
| 0x03 | DISCONNECT | both | `u16 reason` | – |
| 0x04 | PING | both | – | PONG |
| 0x05 | PONG | both | – | – |
| 0x10 | SUBSCRIBE | C→B | `str pattern` | SUBACK |
| 0x11 | SUBACK | B→C | `u64 subscription_id` | – |
| 0x12 | UNSUBSCRIBE | C→B | `u64 subscription_id` | OK |
| 0x14 | PUBLISH | C→B | `str topic`, `headers`, `bytes payload` | PUBACK if `CONFIRM` |
| 0x15 | PUBACK | B→C | `u64 message_id` | – |
| 0x16 | MESSAGE | B→C | `u64 subscription_id`, `u64 message_id`, `str topic`, `headers`, `bytes payload` | – |
| 0x20 | QUEUE_DECLARE | C→B | `str queue`, `u32 max_length`, `u8 overflow_policy` | OK |
| 0x22 | SEND | C→B | `str queue`, `headers`, `bytes payload` | PUBACK if `CONFIRM` |
| 0x23 | CONSUME | C→B | `str queue`, `u16 prefetch` | CONSUME_OK |
| 0x24 | CONSUME_OK | B→C | `u64 consumer_id` | – |
| 0x25 | CANCEL | C→B | `u64 consumer_id` | OK |
| 0x26 | DELIVER | B→C | `u64 consumer_id`, `u64 delivery_tag`, `u64 message_id`, `str queue`, `headers`, `bytes payload` (+`REDELIVERED` flag) | ACK / NACK |
| 0x27 | ACK | C→B | `u64 consumer_id`, `u64 delivery_tag` | – |
| 0x28 | NACK | C→B | `u64 consumer_id`, `u64 delivery_tag`, `u8 requeue` | – |
| 0x7E | OK | B→C | – (generic success for requests with no data) | – |
| 0x7F | ERROR | B→C | `u16 code`, `str text` | – |

**Session lifecycle:** first frame must be CONNECT (within `handshake_timeout`, default 5 s) or the broker closes the socket. Either side sends PING if idle for `heartbeat_s`; no traffic for `2 × heartbeat_s` → connection is considered dead.

**Error codes** (`u16 code` in ERROR, `u16 reason` in DISCONNECT; `msgbus::ErrorCode` in `common/errors.hpp`). Codes below 1000 go over the wire and must never be renumbered. Codes from 1000 up exist only inside the client library.

| Code | Name | Meaning |
|---|---|---|
| 0 | `Ok` | No error; reason for a normal DISCONNECT |
| 1 | `MalformedFrame` | Bytes don't form a valid frame or message |
| 2 | `UnsupportedVersion` | Unknown protocol version in the frame header |
| 3 | `FrameTooLarge` | Frame exceeds `max_frame_size` |
| 4 | `NotConnected` | Request arrived before CONNECT |
| 5 | `AlreadyConnected` | Second CONNECT on the same connection |
| 6 | `InvalidName` | Topic, queue or pattern breaks §4.4 |
| 7 | `UnknownSubscription` | Subscription id doesn't exist |
| 8 | `NotSupported` | Valid but not implemented yet (e.g. wildcards in the MVP) |
| 9 | `SlowConsumer` | DISCONNECT reason: client reads too slowly |
| 100 | `InternalError` | Unexpected broker failure |
| 1000 | `Timeout` | Client only: no reply in time |
| 1001 | `ConnectionClosed` | Client only: connection closed while waiting |
| 1002 | `ConnectFailed` | Client only: could not reach the broker |

Decode and validation failures throw `msgbus::ProtocolError`, which carries one of these codes; the network layer turns it into an ERROR frame.

### 4.4 Name rules
- Topic / queue names: 1–255 bytes; segments match `[A-Za-z0-9_-]+`; max 32 segments.
- Patterns additionally allow `*` as a whole segment and `#` as the last segment.
- Queue and topic names live in separate namespaces.

---

## 5. Threading and concurrency model

Chosen design (ADR-0004): **one `asio::io_context` run by N threads, strands for serialization, no locks in the hot path.**

| Component | Runs on | Why |
|---|---|---|
| `TcpServer` accept loop | any io thread | Only touches the acceptor. |
| Each `Connection` / `Session` | its **own strand** | All reads, writes and session state of one client are serialized, so no mutex inside a session. |
| `Broker` core (`TopicRouter`, `QueueManager`, all `MessageQueue`s) | **one broker strand** | Routing tables and queues are touched by one logical thread → simple, race-free, deterministic ordering. Easy to reason about; fast enough for a first version (100k+ msgs/s is plausible). |
| User callbacks (client side) | `CallbackDispatcher` thread(s) | A slow user callback must never block network I/O. |

Message path: `Session strand` (decode PUBLISH) → `post` to **broker strand** (route) → `post` to each target **session strand** (enqueue frame in outbox) → async write.

Rules:
1. Cross-component calls are **posts**, never direct calls into another strand's state.
2. Broker holds sessions as `std::weak_ptr<Session>`; a session that died is skipped and cleaned up.
3. `Message` objects are immutable after creation and shared with `shared_ptr<const Message>` → safe to read from any thread.
4. Start with `threads = 1` (easier debugging); raising it to `std::thread::hardware_concurrency()` must not need code changes. TSan (on Linux/WSL) runs in CI with `threads = 4`.

Future scaling option (not v1): shard the broker core by destination hash into K strands.

---

## 6. Class design

Type aliases used below: `SessionPtr = shared_ptr<Session>`, `SessionWeakPtr = weak_ptr<Session>`, `MessagePtr = shared_ptr<const Message>`, `Bytes = vector<std::byte>`, ids are strong `u64` wrappers.

### 6.1 Protocol layer (`msgbus_protocol`)

```mermaid
classDiagram
    direction LR
    class MessageType {
        <<enumeration>>
        Connect
        ConnAck
        Subscribe
        SubAck
        Publish
        PubAck
        Message
        QueueDeclare
        Send
        Consume
        Deliver
        Ack
        Nack
        Ping
        Pong
        Error
    }
    class FrameHeader {
        +uint16 magic
        +uint8 version
        +MessageType type
        +uint8 flags
        +uint32 correlationId
        +uint32 payloadLength
        +encode(span out) void
        +decode(span in)$ FrameHeader
    }
    class Frame {
        +FrameHeader header
        +Bytes payload
    }
    class FrameReader {
        -Bytes buffer
        -uint32 maxFrameSize
        +feed(span data) void
        +next() optional~Frame~
    }
    class BufferWriter {
        +u8(v) +u16(v) +u32(v) +u64(v)
        +str(s) +bytes(b) +headers(h)
        +take() Bytes
    }
    class BufferReader {
        +u8() +u16() +u32() +u64()
        +str() +bytes() +headers()
        +remaining() size_t
    }
    class Codec {
        +encode(ProtocolMessage, corrId)$ Frame
        +decode(Frame)$ ProtocolMessage
    }
    class ProtocolMessage {
        <<variant>>
        ConnectMsg
        SubscribeMsg
        PublishMsg
        MessageMsg
        SendMsg
        ConsumeMsg
        DeliverMsg
        AckMsg
        NackMsg
        ErrorMsg
    }
    Frame *-- FrameHeader
    FrameHeader --> MessageType
    FrameReader ..> Frame : produces
    Codec ..> Frame
    Codec ..> ProtocolMessage
    Codec ..> BufferWriter
    Codec ..> BufferReader
```

| Class | Responsibility |
|---|---|
| `FrameHeader` / `Frame` | Raw frame representation. |
| `FrameReader` | Incremental de-framing: accepts arbitrary byte chunks from the socket, returns complete frames. Validates magic, version, max size. **Heavily unit-tested and fuzzed.** |
| `BufferWriter` / `BufferReader` | Endian-safe primitive encode/decode; reader throws/returns error on truncation. |
| `Codec` | `Frame` ↔ typed message structs (`ProtocolMessage = std::variant<...>`). Handlers use `std::visit`. |

### 6.2 Networking layer (`msgbus_net`) — shared by broker and client

```mermaid
classDiagram
    direction LR
    class Connection {
        -tcp_socket socket
        -strand strand
        -FrameReader reader
        -deque~Frame~ outbox
        -size_t outboxBytes
        -size_t outboxLimit
        -steady_timer heartbeat
        +start(shared_ptr~ConnectionHandler~) void
        +send(Frame) bool
        +close(error_code) void
        +remoteEndpoint() string
        -readLoop() awaitable
        -writeLoop() awaitable
        -heartbeatLoop() awaitable
    }
    class TcpServer {
        -io_context ref
        -tcp_acceptor acceptor
        -NewConnectionHandler handler
        +listen(endpoint) void
        +stop() void
        -acceptLoop() awaitable
    }
    class ConnectionHandler {
        <<interface>>
        +onFrame(Frame) void
        +onClosed(error_code) void
    }
    class NewConnectionHandler {
        <<interface>>
        +onNewConnection(ConnectionPtr) void
    }
    Connection --> ConnectionHandler : notifies
    TcpServer --> NewConnectionHandler : notifies
    TcpServer ..> Connection : creates
```

| Class | Responsibility |
|---|---|
| `Connection` | Owns one TCP socket. Read loop feeds `FrameReader` and hands each frame to its `ConnectionHandler` (an interface with `onFrame` and `onClosed`; the broker's `Session` and the client's `ClientImpl` implement it). `send()` appends to a **bounded outbox** (returns `false` when full → caller applies slow-consumer policy); one write loop drains it with gathered writes. Heartbeat timer. Lives in `shared_ptr` (`enable_shared_from_this`) so async ops keep it alive. |
| `TcpServer` | Accept loop; for each socket creates a `Connection` and hands it to a `NewConnectionHandler` (an interface; the broker's implementation wraps it in a `Session`). |

### 6.3 Broker layer (`msgbus_broker`)

```mermaid
classDiagram
    direction TB
    class BrokerServer {
        -io_context io
        -vector~jthread~ threads
        -TcpServer server
        -Broker broker
        -SessionRegistry sessions
        +BrokerServer(BrokerConfig)
        +run() void
        +shutdown() void
    }
    class SessionRegistry {
        -map~SessionId, SessionWeakPtr~ sessions
        +add(SessionPtr) void
        +remove(SessionId) void
        +closeAll() void
    }
    class Session {
        -SessionId id
        -SessionState state
        -string clientName
        -ConnectionPtr conn
        -Broker ref
        +start() void
        +deliverMessage(MessagePtr, SubscriptionId) bool
        +deliverFromQueue(MessagePtr, DeliveryInfo) bool
        +onFrame(Frame) void
        -handle(ConnectMsg) void
        -handle(SubscribeMsg) void
        -handle(PublishMsg) void
        -handle(ConsumeMsg) void
        -handle(AckMsg) void
        +onClosed(error_code) void
    }
    class Broker {
        -strand strand
        -TopicRouter router
        -QueueManager queues
        -IdGenerator ids
        -BrokerStats stats
        +subscribe(SessionPtr, TopicPattern) SubscriptionId
        +unsubscribe(SubscriptionId) void
        +publish(MessagePtr) void
        +declareQueue(QueueOptions) void
        +send(QueueName, MessagePtr) void
        +consume(QueueName, SessionPtr, prefetch) ConsumerId
        +cancel(ConsumerId) void
        +ack(ConsumerId, DeliveryTag) void
        +nack(ConsumerId, DeliveryTag, bool requeue) void
        +onSessionClosed(SessionId) void
    }
    class TopicRouter {
        -TopicTrie trie
        -map~SubscriptionId, Subscription~ byId
        +add(Subscription) void
        +remove(SubscriptionId) void
        +removeSession(SessionId) void
        +match(Topic) vector~Subscription~
    }
    class TopicTrie {
        -Node root
        +insert(TopicPattern, SubscriptionId) void
        +erase(TopicPattern, SubscriptionId) void
        +collect(Topic, vector out) void
    }
    class Subscription {
        +SubscriptionId id
        +SessionId sessionId
        +TopicPattern pattern
        +SessionWeakPtr session
    }
    class QueueManager {
        -map~QueueName, MessageQueue~ queues
        -IMessageStore store
        +declare(QueueOptions) MessageQueue
        +find(QueueName) MessageQueue
        +removeSession(SessionId) void
    }
    class MessageQueue {
        -QueueOptions options
        -deque~MessagePtr~ ready
        -map~DeliveryTag, InFlight~ unacked
        -vector~Consumer~ consumers
        -size_t rrIndex
        -DeliveryTag nextTag
        +enqueue(MessagePtr) bool
        +addConsumer(Consumer) void
        +removeConsumer(ConsumerId) void
        +ack(DeliveryTag) void
        +nack(DeliveryTag, bool requeue) void
        -dispatch() void
    }
    class Consumer {
        +ConsumerId id
        +SessionWeakPtr session
        +uint16 prefetch
        +uint16 inFlight
        +hasCredit() bool
    }
    class InFlight {
        +MessagePtr message
        +ConsumerId consumer
        +uint32 deliveryCount
        +time_point sentAt
    }
    class Message {
        +MessageId id
        +string destination
        +Headers headers
        +Bytes payload
        +time_point publishedAt
    }
    class IMessageStore {
        <<interface>>
        +append(QueueName, Message) void
        +markAcked(QueueName, MessageId) void
        +recover(QueueName) vector~Message~
    }
    class NullStore
    class WalStore

    BrokerServer *-- Broker
    BrokerServer *-- SessionRegistry
    BrokerServer ..> Session : creates via TcpServer
    SessionRegistry o-- Session
    Session --> Broker : posts calls
    Broker *-- TopicRouter
    Broker *-- QueueManager
    TopicRouter *-- TopicTrie
    TopicRouter *-- Subscription
    Subscription ..> Session : weak ref
    QueueManager *-- MessageQueue
    QueueManager --> IMessageStore
    MessageQueue *-- Consumer
    MessageQueue *-- InFlight
    MessageQueue ..> Message
    Consumer ..> Session : weak ref
    IMessageStore <|.. NullStore
    IMessageStore <|.. WalStore
```

| Class | Responsibility |
|---|---|
| `BrokerServer` | Composition root: owns `io_context`, thread pool, `TcpServer`, `Broker`, `SessionRegistry`. Handles SIGINT/SIGTERM → graceful shutdown (stop accepting, send DISCONNECT, drain outboxes with a deadline). |
| `Session` | Protocol state machine for one client (`AwaitingConnect → Active → Closing`). Implements `ConnectionHandler`, so its `onFrame`/`onClosed` are called by its `Connection`. Decodes frames, validates, translates them to `Broker` calls (posted to the broker strand), and turns broker deliveries into MESSAGE/DELIVER frames. Remembers its subscriptions/consumers so it can clean up on disconnect. |
| `Broker` | Facade over the routing core; every public method runs on the broker strand. Assigns message ids. |
| `TopicRouter` / `TopicTrie` | Pattern storage and matching. The trie has one node per segment plus special children for `*` and `#`; `match()` walks literal, `*` and `#` branches. Cost ∝ topic depth, not number of subscriptions. |
| `QueueManager` | Declares/finds queues; on session close removes its consumers (which triggers redelivery). |
| `MessageQueue` | The heart of point-to-point: `ready` FIFO, `unacked` map, round-robin dispatch to consumers with credit, max-length overflow policy (`reject` new or `drop-oldest`), redelivery with `deliveryCount` (optional dead-letter after N attempts — stretch). |
| `IMessageStore` | Persistence seam. v1 uses `NullStore`; stretch phase adds an append-only `WalStore`. |

### 6.4 Client library (`msgbus_client`)

Public API sketch (`include/msgbus/client/client.hpp`):

```cpp
namespace msgbus {

struct ClientOptions {
    std::string host = "127.0.0.1";
    uint16_t    port = 7878;
    std::string clientName;
    std::chrono::seconds heartbeat{10};
    std::size_t callbackThreads = 1;      // threads that run user callbacks
    bool autoReconnect = true;
};

struct ReceivedMessage {                  // passed to topic callbacks
    std::string_view topic;
    const Headers&   headers;
    std::span<const std::byte> payload;
};

class Delivery {                          // passed to queue callbacks
public:
    const ReceivedMessage& message() const;
    bool redelivered() const;
    void ack();
    void nack(bool requeue = true);
};

using MessageHandler  = std::function<void(const ReceivedMessage&)>;
using DeliveryHandler = std::function<void(Delivery&)>;

class Client {
public:
    explicit Client(ClientOptions);
    ~Client();                            // closes cleanly

    std::future<void> connect();
    void close();

    // topics
    void publish(std::string_view topic, std::span<const std::byte> payload, Headers = {});
    std::future<MessageId> publishConfirmed(std::string_view topic, std::span<const std::byte>, Headers = {});
    SubscriptionHandle subscribe(std::string_view pattern, MessageHandler);   // RAII

    // queues
    std::future<void> declareQueue(QueueOptions);
    void send(std::string_view queue, std::span<const std::byte> payload, Headers = {});
    ConsumerHandle consume(std::string_view queue, DeliveryHandler, uint16_t prefetch = 10); // RAII
private:
    std::shared_ptr<detail::ClientImpl> impl_;
};
}
```

```mermaid
classDiagram
    direction LR
    class Client {
        +connect() future
        +close() void
        +publish(topic, payload, headers) void
        +publishConfirmed(topic, payload, headers) future
        +subscribe(pattern, MessageHandler) SubscriptionHandle
        +declareQueue(QueueOptions) future
        +send(queue, payload, headers) void
        +consume(queue, DeliveryHandler, prefetch) ConsumerHandle
        -impl shared_ptr~ClientImpl~
    }
    class ClientImpl {
        -io_context io
        -jthread ioThread
        -ConnectionPtr conn
        -PendingRequests pending
        -HandlerTable handlers
        -CallbackDispatcher dispatcher
        -ClientState state
        +onFrame(Frame) void
        -reconnectLoop() awaitable
        -resubscribeAll() void
    }
    class PendingRequests {
        -map~CorrelationId, Promise~ entries
        -uint32 nextId
        +add() pair~CorrelationId, future~
        +complete(CorrelationId, Result) void
        +failAll(error_code) void
    }
    class HandlerTable {
        -map~SubscriptionId, MessageHandler~ topicHandlers
        -map~ConsumerId, DeliveryHandler~ queueHandlers
        -mutex m
        +find(SubscriptionId) MessageHandler
    }
    class CallbackDispatcher {
        -vector~jthread~ workers
        -BlockingQueue tasks
        +post(Task) void
        +stop() void
    }
    class SubscriptionHandle {
        -weak_ptr~ClientImpl~ client
        -SubscriptionId id
        +unsubscribe() void
    }
    class ConsumerHandle {
        -weak_ptr~ClientImpl~ client
        -ConsumerId id
        +cancel() void
    }
    class Delivery {
        +message() ReceivedMessage
        +redelivered() bool
        +ack() void
        +nack(bool requeue) void
    }
    Client *-- ClientImpl
    ClientImpl *-- PendingRequests
    ClientImpl *-- HandlerTable
    ClientImpl *-- CallbackDispatcher
    ClientImpl --> Connection
    Client ..> SubscriptionHandle : returns
    Client ..> ConsumerHandle : returns
    CallbackDispatcher ..> Delivery : runs handler with
```

| Class | Responsibility |
|---|---|
| `Client` | Thin public facade (pimpl) – stable API, hides Asio from users. |
| `ClientImpl` | Runs its own `io_context` on a background `jthread`; owns the `Connection`; matches replies to requests via correlation ids; on reconnect re-sends SUBSCRIBE/CONSUME for all live handles. |
| `PendingRequests` | `correlation_id → std::promise`; fails all with an error on disconnect. |
| `CallbackDispatcher` | Worker thread(s) that run user callbacks. With 1 worker, callbacks for a subscription run in order. Exceptions from callbacks are caught and logged. |
| `SubscriptionHandle` / `ConsumerHandle` | RAII: destructor unsubscribes/cancels. Movable, not copyable. |
| `Delivery` | Lets a queue callback `ack()`/`nack()`; if the callback returns without either, the dispatcher auto-acks (configurable: `AckMode::Auto / Manual`). |

---

## 7. Key flows

### 7.1 Connect, subscribe, publish (fan-out)

```mermaid
sequenceDiagram
    autonumber
    participant Sub as Subscriber Client
    participant S2 as Session (sub)
    participant B as Broker (strand)
    participant TR as TopicRouter
    participant S1 as Session (pub)
    participant Pub as Publisher Client

    Sub->>S2: CONNECT name=sub-1
    S2-->>Sub: CONNACK session_id, heartbeat
    Sub->>S2: SUBSCRIBE corr=1 pattern=orders.*
    S2->>B: post subscribe(session, orders.*)
    B->>TR: add(subscription)
    B-->>S2: post SubscriptionId=42
    S2-->>Sub: SUBACK corr=1 sub=42
    Pub->>S1: PUBLISH orders.created payload (CONFIRM)
    S1->>B: post publish(msg)
    B->>TR: match(orders.created)
    TR-->>B: [sub 42 -> S2]
    B->>S2: post deliverMessage(msg, 42)
    B-->>S1: post PubAck(message_id)
    S1-->>Pub: PUBACK
    S2-->>Sub: MESSAGE sub=42 topic payload
    Note over Sub: CallbackDispatcher runs the user's MessageHandler
```

### 7.2 Queue: competing consumers, ack and redelivery

```mermaid
sequenceDiagram
    autonumber
    participant A as Worker A
    participant Bk as Broker
    participant Q as MessageQueue jobs
    participant Bw as Worker B
    participant P as Producer

    A->>Bk: CONSUME jobs prefetch=1
    Bw->>Bk: CONSUME jobs prefetch=1
    P->>Bk: SEND jobs m1
    Bk->>Q: enqueue(m1)
    Q-->>A: DELIVER tag=1 m1
    P->>Bk: SEND jobs m2
    Bk->>Q: enqueue(m2)
    Q-->>Bw: DELIVER tag=2 m2
    P->>Bk: SEND jobs m3
    Bk->>Q: enqueue(m3)
    Note over Q: A and B have no credit, m3 waits in ready
    A->>Bk: ACK tag=1
    Bk->>Q: ack(1) frees A credit
    Q-->>A: DELIVER tag=3 m3
    Note over Bw: Worker B crashes before acking m2
    Bk->>Q: removeConsumer(B) requeues m2 at front
    A->>Bk: ACK tag=3
    Q-->>A: DELIVER tag=4 m2 REDELIVERED
```

### 7.3 Session state machine

```mermaid
stateDiagram-v2
    [*] --> AwaitingConnect : socket accepted
    AwaitingConnect --> Active : CONNECT valid
    AwaitingConnect --> Closed : timeout or bad frame
    Active --> Active : SUBSCRIBE, PUBLISH, SEND, CONSUME, ACK, PING
    Active --> Closing : DISCONNECT, protocol error, heartbeat timeout, slow consumer, broker shutdown
    Closing --> Closed : outbox drained or deadline
    Closed --> [*] : broker.onSessionClosed cleans subscriptions and consumers
```

---

## 8. Flow control and back-pressure

| Problem | Mechanism |
|---|---|
| Subscriber slower than publishers (topics) | Per-session outbox limit (`outbox_max_bytes`, default 8 MiB). Policy `slow_consumer = disconnect` (default) or `drop_newest`; counters in `BrokerStats`. |
| Consumer slower than producers (queues) | Credit/prefetch: messages stay in the queue, not in socket buffers. Queue `max_length` + overflow policy (`reject` → ERROR to producer, or `drop_oldest`). |
| Producer floods the broker | v1: TCP back-pressure (we stop reading a session whose pending broker work exceeds a limit). Later: explicit publish credit. |
| Huge frames | `max_frame_size` enforced in `FrameReader` before allocating. |

## 9. Failure handling

- **Malformed frame / unknown type / bad name** → ERROR (with correlation id) and, for framing errors, disconnect.
- **Client disconnect** → `Broker::onSessionClosed`: remove subscriptions, remove consumers, requeue their un-acked deliveries.
- **Callback throws (client)** → caught by dispatcher, logged; queue delivery is NACKed with `requeue=true`.
- **Broker shutdown** → stop accept, DISCONNECT all, drain outboxes up to `shutdown_grace` (default 3 s), then close. In-memory queue contents are lost in v1 (documented).
- **Client reconnect** → exponential backoff (100 ms → 10 s, jitter), re-subscribe, re-consume; topic messages during the gap are lost (at-most-once).

## 10. Configuration (`msgbusd`)

CLI flags in v1, config file later:

| Key | Default |
|---|---|
| `--listen` | `0.0.0.0:7878` |
| `--threads` | `1` |
| `--max-frame-size` | `1 MiB` |
| `--outbox-max-bytes` | `8 MiB` |
| `--slow-consumer` | `disconnect` |
| `--heartbeat` | `10 s` |
| `--handshake-timeout` | `5 s` |
| `--log-level` | `info` |

---

## 11. Source tree

```
msgbus/
├── CMakeLists.txt              # top-level: options, warnings, add_subdirectory
├── CMakePresets.json           # msvc-debug, msvc-release, linux-debug, linux-asan, linux-tsan
├── vcpkg.json                  # asio, spdlog, gtest, cli11, benchmark
├── .clang-format  .clang-tidy  .gitignore  .editorconfig
├── README.md
├── cmake/
│   ├── CompilerWarnings.cmake
│   └── Sanitizers.cmake
├── docs/
│   ├── design.md               # this document
│   ├── plan.md                 # roadmap, estimates, learning path
│   ├── decisions.md            # ADR log
│   └── protocol.md             # (later) full wire spec split out of design.md
├── include/msgbus/             # headers of every layer, same folders as src/
│   ├── common/                 # ids, message, names, errors (codes + error_category), logging
│   ├── protocol/               # frame, frame_reader, buffer, messages, codec
│   ├── net/                    # connection, tcp_server
│   ├── broker/                 # one header per class below (+ store/)
│   └── client/                 # client.hpp + types.hpp (the API users include), internals
├── src/                        # "x.hpp/.cpp" below = include/msgbus/<layer>/x.hpp + src/<layer>/x.cpp
│   ├── common/                 # -> msgbus_common
│   │   ├── message.hpp/.cpp
│   │   ├── ids.hpp             # IdBase -> SessionId, SubscriptionId, MessageId; IdGenerator
│   │   ├── names.hpp/.cpp      # topic/queue/pattern validation
│   │   ├── errors.hpp/.cpp     # ErrorCode, error_category, ProtocolError
│   │   └── logging.hpp/.cpp
│   ├── protocol/               # -> msgbus_protocol
│   │   ├── frame.hpp/.cpp
│   │   ├── frame_reader.hpp/.cpp
│   │   ├── buffer.hpp/.cpp     # BufferWriter / BufferReader
│   │   ├── messages.hpp        # ConnectMsg, PublishMsg, ... + ProtocolMessage variant
│   │   └── codec.hpp/.cpp
│   ├── net/                    # -> msgbus_net
│   │   ├── connection.hpp/.cpp
│   │   └── tcp_server.hpp/.cpp
│   ├── broker/                 # -> msgbus_broker
│   │   ├── broker_server.hpp/.cpp
│   │   ├── broker.hpp/.cpp
│   │   ├── session.hpp/.cpp
│   │   ├── session_registry.hpp/.cpp
│   │   ├── topic_trie.hpp/.cpp
│   │   ├── topic_router.hpp/.cpp
│   │   ├── queue_manager.hpp/.cpp
│   │   ├── message_queue.hpp/.cpp
│   │   ├── stats.hpp
│   │   ├── config.hpp/.cpp
│   │   └── store/
│   │       ├── message_store.hpp     # IMessageStore
│   │       ├── null_store.hpp
│   │       └── wal_store.hpp/.cpp    # stretch
│   └── client/                 # -> msgbus_client
│       ├── types.hpp           # MessageHandler, ReceivedMessage, QueueOptions
│       ├── client.hpp/.cpp     # public API (pimpl)
│       ├── client_impl.hpp/.cpp
│       ├── pending_requests.hpp/.cpp
│       ├── handler_table.hpp/.cpp
│       └── callback_dispatcher.hpp/.cpp
├── apps/
│   ├── msgbusd/main.cpp        # broker executable
│   └── msgbus-cli/main.cpp     # msgbus-cli pub|sub|send|consume ...
├── learning/                   # -> msgbus_learning: C++ exercises (Buffer), not part of the broker
├── examples/
│   ├── pubsub_chat/            # tiny chat over topics
│   └── work_queue/             # producer + N workers
├── tests/
│   ├── unit/                   # buffer, frame_reader, codec, names, topic_trie, message_queue, ...
│   ├── integration/            # start BrokerServer in-process on port 0, real Clients
│   └── fuzz/                   # libFuzzer target for FrameReader + Codec (Linux/clang)
└── benchmarks/
    ├── bench_codec.cpp
    ├── bench_trie.cpp
    └── throughput/             # end-to-end msgs/s and latency tool
```

Rationale: each layer is one CMake static library: its `.cpp` files are in `src/<layer>/` and its headers in `include/msgbus/<layer>/`. Headers are always included with the layer name (`#include "msgbus/protocol/frame.hpp"`), so every include says where it comes from. The layering in §3.2 (a layer only includes from itself and the layers below) is checked by the `layering` test (`cmake/CheckLayering.cmake`), which fails with file and line for every include that breaks it. The client API users need is `msgbus/client/client.hpp` and `msgbus/client/types.hpp`; everything else is internal even though it sits in `include/`.

## 12. Testing strategy

| Level | What | Tooling |
|---|---|---|
| Unit | `BufferReader/Writer`, `FrameReader` (split/merged/oversized/garbage input), `Codec` round-trips for every message type, name validation, `TopicTrie` (wildcards table-driven), `MessageQueue` (round-robin, credit, ack/nack, requeue order, overflow). Pure logic → no sockets. | GoogleTest |
| Integration | In-process `BrokerServer` on an ephemeral port + real `Client`s: pub/sub fan-out, wildcard delivery, queue competing consumers, consumer crash → redelivery, slow consumer disconnect, heartbeat timeout, reconnect + resubscribe, graceful shutdown. | GoogleTest + timeouts |
| Robustness | Fuzz `FrameReader`+`Codec`; ASan/UBSan on all tests; TSan with `threads=4`. | clang/libFuzzer on Linux or WSL; MSVC `/fsanitize=address` on Windows |
| Performance | Codec and trie micro-benchmarks; end-to-end throughput (msgs/s) and p50/p99 latency for 1→1, 1→N, N→queue. | Google Benchmark + custom tool |
| CI | GitHub Actions: windows-latest (MSVC) + ubuntu-latest (GCC, Clang+sanitizers). | |

## 13. Future work (after v1)
1. **Persistence:** `WalStore` — append-only segment files per queue, CRC per record, periodic compaction, recovery on startup; durable queues.
2. **Topic → queue bindings:** a queue can subscribe to a topic pattern, giving durable fan-out (AMQP exchange-like).
3. **Dead-letter queue** after N redeliveries; per-message TTL.
4. **TLS** (asio::ssl) and **auth** (token in CONNECT), per-destination ACLs.
5. **Metrics/admin:** stats over a small HTTP endpoint or `$SYS.*` topics.
6. **Sharded broker core** (K strands by destination hash) for multi-core scaling.
7. Clustering/replication (large; would need its own design).

## 14. Open questions
1. Target platforms: Windows + Linux both from day 1? (Assumed yes.)
2. Comfortable using C++20 coroutines with Asio, or prefer classic callback style? (Assumed coroutines — ADR-0001.)
3. Is durability (surviving broker restart) required for the first release? (Assumed no.)
4. Expected scale (clients, msgs/s, message size)? Drives whether the single broker strand is enough. (Assumed ≤ 1 000 clients, ≤ 100k msgs/s, ≤ 64 KiB messages.)
