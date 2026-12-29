// A walk through the code built so far. It uses each class the way the real
// broker will, and logs every step, so running it shows how the pieces fit.
// It grows as the MVP grows: each task adds what it built to the end.
//
//   1. showCommon()      ids, Message, names, error codes        (T03-T06)
//   2. showProtocol()    message -> frame -> bytes and back       (T07-T12)
//   3. showNetworking()  a TcpServer whose connections echo back  (T13-T15)

#include "msgbus/common/errors.hpp"
#include "msgbus/common/ids.hpp"
#include "msgbus/common/logging.hpp"
#include "msgbus/common/message.hpp"
#include "msgbus/common/names.hpp"
#include "msgbus/net/connection.hpp"
#include "msgbus/net/tcp_server.hpp"
#include "msgbus/protocol/codec.hpp"
#include "msgbus/protocol/frame.hpp"
#include "msgbus/protocol/frame_reader.hpp"
#include "msgbus/protocol/messages.hpp"

#include <array>
#include <asio.hpp>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <thread>
#include <variant>
#include <vector>

namespace {

using msgbus::Bytes;
using msgbus::ErrorCode;
using msgbus::net::Connection;
using msgbus::net::ConnectionHandler;
using msgbus::net::NewConnectionHandler;
using msgbus::net::TcpServer;
using msgbus::protocol::Frame;
using msgbus::protocol::FrameReader;
using msgbus::protocol::kHeaderSize;
using msgbus::protocol::ProtocolMessage;
using msgbus::protocol::PublishMsg;

// "4d 42 01 0a ..." for logging raw bytes.
std::string toHex(std::span<const std::byte> bytes)
{
    std::string text;
    for (const std::byte byte : bytes) {
        if (!text.empty()) {
            text += ' ';
        }
        text += fmt::format("{:02x}", std::to_integer<int>(byte));
    }
    return text;
}

// The bytes of one frame exactly as they travel over TCP: 16-byte header, then payload.
Bytes toWire(const Frame& frame)
{
    std::array<std::byte, kHeaderSize> header{};
    frame.header.encode(header);

    Bytes wire(header.begin(), header.end());
    wire.insert(wire.end(), frame.payload.begin(), frame.payload.end());
    return wire;
}

// ---------------------------------------------------------------------------
// 1. Common layer
// ---------------------------------------------------------------------------

void showCommon()
{
    spdlog::info("=== 1. Common: ids, Message, names, error codes ===");

    // Every kind of id has its own generator. The broker will own one per kind.
    msgbus::IdGenerator<msgbus::MessageId> messageIds;
    const msgbus::MessageId first = messageIds.next();
    const msgbus::MessageId second = messageIds.next();
    spdlog::info("message ids from the generator: {} and {}", first, second);

    // A published message is stored once and shared by every subscriber.
    const msgbus::MessagePtr message = msgbus::makeMessage(
        first, "orders.created", {{"content-type", "text"}}, msgbus::toBytes("order 42"));
    spdlog::info("message {} on '{}': \"{}\"", message->id, message->destination,
                 msgbus::toString(message->payload));

    // The Session will check names like this before calling the broker.
    spdlog::info("is 'orders.created' a valid topic? {}", msgbus::isValidTopic("orders.created"));
    spdlog::info("is 'orders created' a valid topic? {}", msgbus::isValidTopic("orders created"));

    // Our error codes work with std::error_code, like Asio's own errors.
    const std::error_code error = ErrorCode::SlowConsumer;
    spdlog::info("error {} in category '{}': {}", error.value(), error.category().name(),
                 error.message());
}

// ---------------------------------------------------------------------------
// 2. Protocol layer
// ---------------------------------------------------------------------------

void showProtocol()
{
    spdlog::info("=== 2. Protocol: message -> frame -> bytes, and back ===");

    // What a publisher wants to send.
    PublishMsg publish;
    publish.topic = "orders.created";
    publish.payload = msgbus::toBytes("order 42");

    // Codec: message struct -> Frame (header + payload bytes).
    const Frame frame = msgbus::protocol::encode(publish, /*correlationId=*/7);
    spdlog::info("encoded PUBLISH: correlation id {}, payload {} bytes", frame.header.correlationId,
                 frame.header.payloadLength);

    const Bytes wire = toWire(frame);
    spdlog::info("on the wire, the 16-byte header is: {}",
                 toHex(std::span(wire).first(kHeaderSize)));

    // TCP may deliver those bytes in any pieces. Feed them in two halves to see
    // that FrameReader waits until the whole frame is there.
    FrameReader reader;
    const std::size_t half = wire.size() / 2;
    reader.feed(std::span(wire).first(half));
    spdlog::info("after {} of {} bytes, next() gives a frame? {}", half, wire.size(),
                 reader.next().has_value());

    reader.feed(std::span(wire).subspan(half));
    const std::optional<Frame> received = reader.next();
    spdlog::info("after all {} bytes, next() gives a frame? {}", wire.size(), received.has_value());

    // Codec: Frame -> message struct. The variant holds whichever type arrived.
    const ProtocolMessage decoded = msgbus::protocol::decode(*received);
    const PublishMsg& decodedPublish = std::get<PublishMsg>(decoded);
    spdlog::info("decoded PUBLISH to '{}': \"{}\"", decodedPublish.topic,
                 msgbus::toString(decodedPublish.payload));

    // Bytes that aren't our protocol (here: a web browser) are a ProtocolError.
    FrameReader strangerReader;
    const Bytes http = msgbus::toBytes("GET / HTTP/1.1\r\n\r\n");
    strangerReader.feed(http);
    try {
        (void)strangerReader.next();
    } catch (const msgbus::ProtocolError& error) {
        spdlog::info("HTTP bytes were rejected: {} ({})", error.what(),
                     std::error_code(error.code()).message());
    }
}

// ---------------------------------------------------------------------------
// 3. Networking layer
// ---------------------------------------------------------------------------

// Plays the part the broker's Session will play (T19): it hears about everything
// that happens on one connection, and answers on that same connection.
// Here it simply sends every frame back.
class EchoSession : public ConnectionHandler
{
public:
    explicit EchoSession(std::shared_ptr<Connection> connection)
        : connection_(std::move(connection))
    {}

    // Runs on the connection's strand, once per complete frame.
    void onFrame(Frame&& frame) override
    {
        const ProtocolMessage message = msgbus::protocol::decode(frame);
        if (const auto* publish = std::get_if<PublishMsg>(&message)) {
            spdlog::info("[server] onFrame: PUBLISH to '{}': \"{}\", sending it back",
                         publish->topic, msgbus::toString(publish->payload));
        }
        connection_->send(std::move(frame)); // queued in the outbox; the write loop sends it
    }

    // Runs on the connection's strand, exactly once.
    void onClosed(std::error_code reason) override
    {
        spdlog::info("[server] onClosed: {} ({})", connection_->remoteEndpoint(), reason.message());
    }

    // Logged to show that the Session <-> Connection cycle really gets broken.
    ~EchoSession() override { spdlog::info("[server] EchoSession destroyed"); }

private:
    // We hold the Connection and, after start(), it holds us. Connection::close()
    // drops its side, so both get destroyed once the connection is over.
    std::shared_ptr<Connection> connection_;
};

// Plays the part BrokerServer will play (T21): TcpServer calls it for every
// client that connects.
class EchoServer : public NewConnectionHandler
{
public:
    // Runs on the server's strand.
    void onNewConnection(std::shared_ptr<Connection> connection) override
    {
        spdlog::info("[server] onNewConnection: {}", connection->remoteEndpoint());

        auto session = std::make_shared<EchoSession>(connection);

        // Connection methods must run on the connection's own strand, not the server's.
        asio::post(connection->executor(), [connection, session] { connection->start(session); });
    }
};

// A minimal client, with plain blocking socket calls. The real client library
// comes in T27; until then this is all a client needs to do.
void runClient(asio::io_context& io, std::uint16_t port)
{
    asio::ip::tcp::socket socket(io);
    socket.connect({asio::ip::make_address("127.0.0.1"), port});
    spdlog::info("[client] connected");

    PublishMsg publish;
    publish.topic = "orders.created";
    publish.payload = msgbus::toBytes("hello over TCP");
    asio::write(socket, asio::buffer(toWire(msgbus::protocol::encode(publish, 1))));
    spdlog::info("[client] sent PUBLISH");

    // Read until FrameReader has one complete frame: the echo.
    FrameReader reader;
    std::array<std::byte, 4096> chunk{};
    std::optional<Frame> reply;
    while (!reply) {
        const std::size_t bytesRead = socket.read_some(asio::buffer(chunk));
        reader.feed(std::span(chunk).first(bytesRead));
        reply = reader.next();
    }
    const PublishMsg echoed = std::get<PublishMsg>(msgbus::protocol::decode(*reply));
    spdlog::info("[client] got it back: \"{}\"", msgbus::toString(echoed.payload));

    // Closing makes the server's read loop see end-of-file -> close() -> onClosed.
    socket.shutdown(asio::ip::tcp::socket::shutdown_both);
    socket.close();
    spdlog::info("[client] closed");
}

void showNetworking()
{
    spdlog::info("=== 3. Networking: TcpServer + Connection, echoing frames ===");

    asio::io_context io;
    EchoServer echoServer;
    TcpServer server(io, echoServer);
    server.listen({asio::ip::make_address("127.0.0.1"), 0}); // port 0: the OS picks one

    // The server side runs on this thread: accept loop, read and write loops,
    // and every handler call. io.run() returns once all of them have ended.
    std::thread ioThread([&io] { io.run(); });

    runClient(io, server.localPort());

    // Stop accepting. After this, and after the connection above has closed,
    // there is no work left, so io.run() returns and the thread ends.
    asio::post(server.executor(), [&server] { server.stop(); });
    ioThread.join();
    spdlog::info("server stopped, io thread finished");
}

} // namespace

int main()
{
    msgbus::tools::log::init();

    showCommon();
    showProtocol();
    showNetworking();

    msgbus::tools::log::shutdown();
    return 0;
}
