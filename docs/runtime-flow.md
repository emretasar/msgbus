# msgbus runtime flow

How bytes and frames move through msgbus at runtime: what `Connection` does with
its two loops, who calls `start()` and `send()`, and how one PUBLISH travels from
a publisher to its subscribers.

The diagrams are activity diagrams drawn as Mermaid flowcharts. Boxes are steps,
diamonds are decisions, rounded boxes are start and end points, and each grey area
("swimlane") is one strand.

**Status.** `Connection` (sections 2–6, T13–T14) and `TcpServer` (section 7, T15)
are implemented. The other callers in sections 7–8 are planned: `Broker` (T18),
`Session` (T19–T20) and the client library (T27–T28). Update this file when those
tasks land.

---

## 1. The rules behind every diagram

- **One strand per Connection/Session, one strand for the broker core** (design.md §5).
  Code on one strand never runs in parallel with other code on the same strand,
  so the state it owns needs no mutex.
- **Crossing strands is always a `post`**, never a direct call. A post queues the
  work; it runs when that strand is free.
- **Waiting costs nothing.** At every `co_await`, a coroutine is suspended and its
  thread goes off to do other work. Nothing busy-waits.
- **Between two `co_await`s, nothing else on the same strand can run.** At a
  `co_await`, other work on the strand may run in between, so code re-checks
  state such as `closed_` after it resumes.

---

## 2. Connection lifecycle

```mermaid
flowchart TD
    A(["Owner creates the Connection<br/>std::make_shared&lt;Connection&gt;(socket)"]) --> B["Owner calls start(handler)<br/>handler: a ConnectionHandler, e.g. the Session"]
    B --> C["co_spawn readLoop() on the strand"]
    B --> D["co_spawn writeLoop() on the strand"]
    C --> E["Both loops hold self = shared_from_this()<br/>so the Connection stays alive while they run"]
    D --> E
    E --> F{"How does it end?"}
    F -->|"peer closes, socket error,<br/>protocol error, or close()"| G["close(reason)"]
    F -->|"closeAfterFlush(reason)"| H["write loop sends the rest of the outbox"] --> G
    G --> I["socket closed, write loop woken up"]
    I --> J["Connection drops its handler pointer<br/>(breaks the Session ⇄ Connection cycle)"]
    J --> K["handler.onClosed(reason) called exactly once"]
    K --> L["both loops see the closed socket and end,<br/>releasing their self pointers"]
    L --> M(["last shared_ptr gone: Connection destroyed"])
```

---

## 3. readLoop()

```mermaid
flowchart TD
    S(["readLoop starts"]) --> W["co_await socket.async_read_some(up to 64 KiB)<br/>suspended until bytes arrive: no thread is used"]
    W --> FL{"closeAfterFlush()<br/>was called?"}
    FL -->|yes| E(["loop ends"])
    FL -->|no| ER{"read error?<br/>(eof, reset, aborted)"}
    ER -->|yes| C1["close(error)"] --> E
    ER -->|no| FEED["frameReader.feed(chunk)"]
    FEED --> N{"frameReader.next()"}
    N -->|"a complete frame"| CALL["handler.onFrame(frame)<br/>(the Session handles it)"]
    CALL --> CL{"closed or flushing now?<br/>(the handler may have closed it)"}
    CL -->|yes| E
    CL -->|no| N
    N -->|"nullopt: need more bytes"| W
    N -->|"throws ProtocolError<br/>(bad magic, version, too large)"| C2["close(MalformedFrame / ...)"] --> E
```

---

## 4. writeLoop()

```mermaid
flowchart TD
    S(["writeLoop starts"]) --> CLOSED{"closed?"}
    CLOSED -->|yes| E(["loop ends"])
    CLOSED -->|no| EMPTY{"outbox empty?"}
    EMPTY -->|yes| FL{"closeAfterFlush()<br/>was called?"}
    FL -->|yes| C1["close(flushReason)"] --> E
    FL -->|no| SLEEP["co_await wakeWriter timer<br/>sleeps until send(), close() or<br/>closeAfterFlush() cancels the timer"]
    SLEEP --> CLOSED
    EMPTY -->|no| GATHER["take every frame queued right now<br/>(gathered write)"]
    GATHER --> WRITE["co_await async_write(socket, frames)<br/>new send() calls may add frames meanwhile"]
    WRITE --> ER{"write error?"}
    ER -->|yes| C2["close(error)"] --> E
    ER -->|no| POP["remove the written frames,<br/>outboxBytes -= their size"]
    POP --> CLOSED
```

---

## 5. send(frame)

```mermaid
flowchart TD
    S(["send(frame)<br/>called on the connection's strand"]) --> A{"closed, or<br/>closeAfterFlush() called?"}
    A -->|yes| F1(["return false"])
    A -->|no| B{"outboxBytes + frame size<br/>&gt; outboxLimit?"}
    B -->|"yes: the peer reads too slowly"| F2(["return false<br/>(the caller decides: Session disconnects)"])
    B -->|no| C["encode header + payload into one buffer"]
    C --> D["append to outbox, outboxBytes += size"]
    D --> W["cancel wakeWriter timer<br/>(wakes the write loop if it sleeps)"]
    W --> T(["return true"])
```

---

## 6. close() and closeAfterFlush()

```mermaid
flowchart TD
    subgraph CLOSE ["close(reason)"]
        direction TB
        C0{"already closed?"} -->|yes| CX(["do nothing"])
        C0 -->|no| C1["closed = true"]
        C1 --> C2["shut down and close the socket<br/>(a pending read wakes up with 'aborted')"]
        C2 --> C3["cancel wakeWriter timer<br/>(a sleeping write loop wakes up and ends)"]
        C3 --> C4["move handler_ into a local<br/>(handler_ is now empty)"]
        C4 --> C5(["call handler.onClosed(reason)"])
    end

    subgraph FLUSH ["closeAfterFlush(reason)"]
        direction TB
        F0{"closed or<br/>already flushing?"} -->|yes| FX(["do nothing"])
        F0 -->|no| F1["flushing = true, remember reason<br/>send() now returns false,<br/>readLoop ignores incoming data"]
        F1 --> F2(["cancel wakeWriter timer<br/>the write loop empties the outbox,<br/>then calls close(reason)"])
    end
```

Use `close()` when the peer must go away now (slow consumer, socket error).
Use `closeAfterFlush()` when a last frame must reach the peer first (an ERROR or
DISCONNECT frame).

---

## 7. Who calls start() and send()

| Caller | Calls | When | Task |
|---|---|---|---|
| Broker `Session` | `connection->start(...)` | right after `TcpServer` accepted the socket and its `NewConnectionHandler` created the Session | T15, T19 |
| Broker `Session` | `send(reply)` | inside `onFrame`, to answer a request: CONNACK, SUBACK, OK, ERROR | T19, T20 |
| Broker `Session` | `send(MESSAGE)` | when the broker strand posts a delivery to this session's strand | T20 |
| Client library | `connection->start(...)` | in `Client::connect()`, after the socket connected to the broker | T27 |
| Client library | `send(request)` | when the user calls `publish()` / `subscribe()`; posted from the user's thread to the strand | T27, T28 |

### Broker side: from accept to start()

```mermaid
flowchart TD
    subgraph SRV ["server strand (TcpServer::executor())"]
        A(["TcpServer::acceptLoop<br/>co_await acceptor.async_accept"]) --> B["new socket accepted<br/>(on the io_context's plain executor)"]
        B --> C["make_shared&lt;Connection&gt;(socket)"]
        C --> D["handler.onNewConnection(connection)<br/>(broker: BrokerServer)"]
        D --> A
    end
    subgraph SS ["session strand (the connection's strand)"]
        E["make_shared&lt;Session&gt;(connection, broker)"] --> F["connection->start(session)<br/>Session implements ConnectionHandler,<br/>so frames go to session.onFrame"]
        F --> G(["Session waits for CONNECT"])
    end
    D --> E
```

---

## 8. One PUBLISH, end to end

The publisher sends PUBLISH to `orders.created`; subscriber B has a matching
subscription.

```mermaid
flowchart LR
    subgraph PUB ["publisher client"]
        P1(["user calls client.publish(topic, payload)"]) --> P2["post to connection strand"]
        P2 --> P3["send(encode(PUBLISH))"]
        P3 --> P4["writeLoop → socket"]
    end

    subgraph SA ["broker: Session A strand"]
        A1["readLoop → FrameReader"] --> A2["onFrame → Session A"]
        A2 --> A3["decode PUBLISH,<br/>validate topic name,<br/>build shared Message"]
    end

    subgraph BR ["broker strand (one for the whole broker)"]
        R1["Broker::publish:<br/>look up subscribers of the topic"] --> R2["for each subscriber:<br/>post the Message to its session strand"]
    end

    subgraph SB ["broker: Session B strand"]
        B1["Session B: encode MESSAGE frame"] --> B2{"send(frame)<br/>accepted?"}
        B2 -->|yes| B3["writeLoop → socket"]
        B2 -->|"no: outbox full"| B4(["close(SlowConsumer)"])
    end

    subgraph SUB ["subscriber client"]
        S1["readLoop → FrameReader"] --> S2["onFrame → decode MESSAGE"]
        S2 --> S3(["user's callback runs<br/>on the dispatcher thread"])
    end

    P4 -- "TCP" --> A1
    A3 -- "post" --> R1
    R2 -- "post" --> B1
    B3 -- "TCP" --> S1
```

Only the routing step runs on the shared broker strand, and it is short: a map
lookup and a few posts. Decoding, encoding and socket I/O run on the session
strands, in parallel across clients (see design.md §5).
