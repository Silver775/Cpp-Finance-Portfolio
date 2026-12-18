#include <doctest.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "risklens/api.hpp"
#include "risklens/config.hpp"
#include "risklens/http.hpp"
#include "risklens/repository.hpp"
#include "risklens/service.hpp"
#include "test_support.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

using json = nlohmann::json;
using risklens::HttpRequest;
using risklens::HttpResponse;
using risklens::HttpServer;
using risklens::HttpServerError;

namespace {

#ifdef _WIN32
using ClientSocket = SOCKET;
void close_client(ClientSocket socket) {
    closesocket(socket);
}
void shutdown_client(ClientSocket socket) {
    shutdown(socket, SD_SEND);
}
void ensure_winsock() {
    static struct Guard {
        Guard() {
            WSADATA data;
            WSAStartup(MAKEWORD(2, 2), &data);
        }
        ~Guard() {
            WSACleanup();
        }
    } guard;
    (void)guard;
}
#else
using ClientSocket = int;
void close_client(ClientSocket socket) {
    ::close(socket);
}
void shutdown_client(ClientSocket socket) {
    ::shutdown(socket, SHUT_WR);
}
void ensure_winsock() {}
#endif

/** Sends raw bytes to 127.0.0.1:port, half-closes, and reads everything until the server closes. */
std::string raw_exchange(int port, const std::string& request, bool halfClose = true) {
    ensure_winsock();
    const ClientSocket socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    REQUIRE(socket != static_cast<ClientSocket>(-1));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<unsigned short>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);

    std::size_t sent = 0;
    while (sent < request.size()) {
        const int written = static_cast<int>(::send(socket, request.data() + sent,
                                                    static_cast<int>(request.size() - sent), 0));
        REQUIRE(written > 0);
        sent += static_cast<std::size_t>(written);
    }
    if (halfClose) {
        shutdown_client(socket);
    }
    std::string response;
    char buffer[4096];
    while (true) {
        const int received = static_cast<int>(::recv(socket, buffer, static_cast<int>(sizeof(buffer)), 0));
        if (received <= 0) {
            break;
        }
        response.append(buffer, static_cast<std::size_t>(received));
    }
    close_client(socket);
    return response;
}

struct ParsedResponse {
    int status = 0;
    std::string headers;
    std::string body;
};

ParsedResponse parse_response(const std::string& raw) {
    ParsedResponse parsed;
    const std::size_t headerEnd = raw.find("\r\n\r\n");
    REQUIRE(headerEnd != std::string::npos);
    parsed.headers = raw.substr(0, headerEnd);
    parsed.body = raw.substr(headerEnd + 4U);
    const std::string statusLine = parsed.headers.substr(0, parsed.headers.find("\r\n"));
    REQUIRE(statusLine.rfind("HTTP/1.1 ", 0) == 0);
    parsed.status = std::stoi(statusLine.substr(9, 3));
    return parsed;
}

std::string header_value(const ParsedResponse& response, const std::string& name) {
    const std::string lowerName = name + ":";
    std::size_t start = response.headers.find("\r\n");
    if (start == std::string::npos) {
        return {};
    }
    start += 2;
    while (start < response.headers.size()) {
        const std::size_t end = response.headers.find("\r\n", start);
        const std::string line = response.headers.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (line.rfind(lowerName, 0) == 0) {
            return line.substr(lowerName.size() + 1);
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 2;
    }
    return {};
}

/** Runs a server on an ephemeral loopback port for the lifetime of the object. */
class RunningServer {
public:
    explicit RunningServer(HttpServer::Handler handler) : server_("127.0.0.1", 0, std::move(handler)) {
        thread_ = std::thread([this] { server_.start(); });
    }

    ~RunningServer() {
        server_.stop();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    RunningServer(const RunningServer&) = delete;
    RunningServer& operator=(const RunningServer&) = delete;

    int port() const noexcept {
        return server_.port();
    }

private:
    HttpServer server_;
    std::thread thread_;
};

}  // namespace

TEST_CASE("HTTP server exposes the REST API over a real loopback socket") {
    risklens::EvaluationStore store;
    const risklens::RiskConfig config;
    risklens::SequentialIdGenerator ids;
    risklens::EvaluationService service(store, config, testsupport::base_millis, [&ids] { return ids.next(); });
    risklens::ApiRouter router(service, store, config);
    RunningServer server([&router](const HttpRequest& request) { return router.handle(request); });
    REQUIRE(server.port() > 0);

    const std::string body = "{\"customerId\":\"CUST-1\",\"merchantId\":\"MER-1\",\"amountMinor\":60000,"
                             "\"currency\":\"EUR\",\"cardCountry\":\"DE\",\"ipCountry\":\"FR\"}";
    const std::string createRequest = "POST /evaluations HTTP/1.1\r\nHost: localhost\r\n"
                                      "Content-Type: application/json\r\nIdempotency-Key: http-key-1\r\n"
                                      "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    const std::string rawCreated = raw_exchange(server.port(), createRequest);
    CHECK(rawCreated.rfind("HTTP/1.1 201 Created\r\n", 0) == 0);
    const ParsedResponse created = parse_response(rawCreated);
    CHECK_EQ(created.status, 201);
    CHECK_EQ(header_value(created, "Content-Type"), "application/json");
    CHECK_EQ(header_value(created, "Location"), "/evaluations/evl_000000000000000000000001");
    CHECK_EQ(header_value(created, "Connection"), "close");
    CHECK_EQ(header_value(created, "Content-Length"), std::to_string(created.body.size()));
    const json createdBody = json::parse(created.body);
    CHECK_EQ(createdBody.at("decision"), "REVIEW");
    CHECK_EQ(createdBody.at("score"), 45);
    CHECK_EQ(createdBody.at("replayed"), false);

    const ParsedResponse health = parse_response(raw_exchange(server.port(), "GET /health HTTP/1.1\r\nHost: x\r\n\r\n"));
    CHECK_EQ(health.status, 200);
    const json healthBody = json::parse(health.body);
    CHECK_EQ(healthBody.at("status"), "UP");
    CHECK_EQ(healthBody.at("counts").at("REVIEW"), 1);

    const ParsedResponse fetched = parse_response(raw_exchange(
            server.port(), "GET /evaluations/evl_000000000000000000000001 HTTP/1.1\r\nHost: x\r\n\r\n"));
    CHECK_EQ(fetched.status, 200);
    CHECK_EQ(json::parse(fetched.body).at("id"), "evl_000000000000000000000001");

    // Header names are matched case-insensitively on replay.
    const ParsedResponse replay = parse_response(raw_exchange(
            server.port(), "POST /evaluations HTTP/1.1\r\nHost: x\r\ncontent-type: application/json\r\n"
                           "IDEMPOTENCY-KEY: http-key-1\r\nContent-Length: " + std::to_string(body.size())
                    + "\r\n\r\n" + body));
    CHECK_EQ(replay.status, 200);
    CHECK_EQ(header_value(replay, "Location"), "");
    CHECK_EQ(json::parse(replay.body).at("replayed"), true);

    const ParsedResponse missing = parse_response(raw_exchange(
            server.port(), "GET /evaluations/evl_nope HTTP/1.1\r\nHost: x\r\n\r\n"));
    CHECK_EQ(missing.status, 404);
    CHECK_EQ(json::parse(missing.body).at("error").at("code"), "EVALUATION_NOT_FOUND");

    const ParsedResponse unknown = parse_response(raw_exchange(
            server.port(), "GET /unknown HTTP/1.1\r\nHost: x\r\n\r\n"));
    CHECK_EQ(unknown.status, 404);
    CHECK_EQ(json::parse(unknown.body).at("error").at("code"), "NOT_FOUND");
}

TEST_CASE("HTTP server streams request bodies and tolerates multi-chunk requests") {
    RunningServer server([](const HttpRequest& request) {
        HttpResponse response;
        response.status = 201;
        response.headers["X-Custom"] = "yes";
        response.headers["Content-Type"] = "text/plain";
        response.headers["Content-Length"] = "999";  // overridden by the server
        response.headers["Connection"] = "keep-alive";  // overridden by the server
        response.body = request.method + " " + request.target + "|" + request.path + "|" + request.query + "|"
                + request.body + "|" + request.header("x-test") + "|" + (request.hasHeader("x-absent") ? "y" : "n");
        return response;
    });
    ensure_winsock();
    const std::string body(70'000, 'z');
    const std::string request = "POST /echo?x=1 HTTP/1.1\r\nHost: x\r\nX-Test: value\r\nContent-Length: "
            + std::to_string(body.size()) + "\r\n\r\n" + body;
    ensure_winsock();
    const ClientSocket socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    REQUIRE(socket != static_cast<ClientSocket>(-1));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<unsigned short>(server.port()));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
    std::size_t sent = 0;
    while (sent < request.size()) {
        const std::size_t chunk = request.size() - sent > 1000U ? 1000U : request.size() - sent;
        const int written = static_cast<int>(::send(socket, request.data() + sent, static_cast<int>(chunk), 0));
        REQUIRE(written > 0);
        sent += static_cast<std::size_t>(written);
    }
    std::string raw;
    char buffer[8192];
    while (true) {
        const int received = static_cast<int>(::recv(socket, buffer, static_cast<int>(sizeof(buffer)), 0));
        if (received <= 0) {
            break;
        }
        raw.append(buffer, static_cast<std::size_t>(received));
    }
    close_client(socket);
    const ParsedResponse response = parse_response(raw);
    CHECK_EQ(response.status, 201);
    CHECK(response.headers.rfind("HTTP/1.1 201 Created\r\n", 0) == 0);
    CHECK_EQ(header_value(response, "Content-Type"), "text/plain");
    CHECK_EQ(header_value(response, "X-Custom"), "yes");
    CHECK_EQ(header_value(response, "Connection"), "close");
    CHECK_EQ(header_value(response, "Content-Length"), std::to_string(response.body.size()));
    CHECK_EQ(response.body, "POST /echo?x=1|/echo|x=1|" + body + "|value|n");
}

TEST_CASE("HTTP server rejects malformed requests with stable error envelopes") {
    RunningServer server([](const HttpRequest& request) {
        HttpResponse response;
        response.status = 200;
        response.body = "ok:" + request.path;
        return response;
    });

    auto error_code = [](const ParsedResponse& response) {
        return json::parse(response.body).at("error").at("code").get<std::string>();
    };
    auto error_message = [](const ParsedResponse& response) {
        return json::parse(response.body).at("error").at("message").get<std::string>();
    };

    {
        const ParsedResponse response = parse_response(raw_exchange(server.port(), "GARBAGE\r\n\r\n"));
        CHECK_EQ(response.status, 400);
        CHECK_EQ(error_code(response), "INVALID_HTTP_REQUEST");
        CHECK_EQ(error_message(response), "Malformed HTTP request.");
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(server.port(), "GET /x\r\n\r\n"));
        CHECK_EQ(response.status, 400);
        CHECK_EQ(error_message(response), "Malformed HTTP request.");
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(server.port(), "GET /x HTTP/1.1 extra\r\n\r\n"));
        CHECK_EQ(response.status, 400);
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(server.port(), "GET relative HTTP/1.1\r\n\r\n"));
        CHECK_EQ(response.status, 400);
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(server.port(), "GET /x FTP/1.1\r\n\r\n"));
        CHECK_EQ(response.status, 400);
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(server.port(), "GET / HTTP/1.1\r\nBadHeader\r\n\r\n"));
        CHECK_EQ(response.status, 400);
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(server.port(), "GET / HTTP/1.1\r\n: novalue\r\n\r\n"));
        CHECK_EQ(response.status, 400);
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(
                server.port(), "POST / HTTP/1.1\r\nContent-Length: abc\r\n\r\n"));
        CHECK_EQ(response.status, 400);
        CHECK_EQ(error_message(response), "Invalid Content-Length header.");
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(
                server.port(), "POST / HTTP/1.1\r\nContent-Length: 1048577\r\n\r\n"));
        CHECK_EQ(response.status, 413);
        CHECK_EQ(error_code(response), "PAYLOAD_TOO_LARGE");
        CHECK_EQ(error_message(response), "Request body exceeds 1048576 bytes.");
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(
                server.port(), "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n"));
        CHECK_EQ(response.status, 400);
        CHECK_EQ(error_message(response), "Chunked request bodies are not supported.");
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(
                server.port(), "POST / HTTP/1.1\r\nContent-Length: 100\r\n\r\nshort"));
        CHECK_EQ(response.status, 400);
        CHECK_EQ(error_message(response), "Incomplete HTTP request body.");
    }
    {
        const ParsedResponse response = parse_response(raw_exchange(server.port(), std::string(65'537, 'a')));
        CHECK_EQ(response.status, 400);
        CHECK_EQ(error_message(response), "HTTP request headers are too large.");
    }
    {
        // An empty connection without any bytes is closed silently.
        CHECK_EQ(raw_exchange(server.port(), ""), "");
    }

    const ParsedResponse ok = parse_response(raw_exchange(server.port(), "GET /fine HTTP/1.1\r\nHost: x\r\n\r\n"));
    CHECK_EQ(ok.status, 200);
    CHECK_EQ(ok.body, "ok:/fine");
}

TEST_CASE("HTTP server maps handler failures to 500 and supports custom status codes") {
    RunningServer server([](const HttpRequest& request) {
        if (request.path == "/boom") {
            throw std::runtime_error("boom");
        }
        if (request.path == "/teapot") {
            HttpResponse response;
            response.status = 418;
            return response;
        }
        HttpResponse response;
        response.status = 204;
        return response;
    });
    const ParsedResponse boom = parse_response(raw_exchange(server.port(), "GET /boom HTTP/1.1\r\n\r\n"));
    CHECK_EQ(boom.status, 500);
    CHECK(boom.headers.rfind("HTTP/1.1 500 Internal Server Error\r\n", 0) == 0);
    CHECK_EQ(json::parse(boom.body).at("error").at("code"), "INTERNAL_ERROR");
    CHECK_EQ(json::parse(boom.body).at("error").at("message"), "Unexpected server error.");

    const ParsedResponse teapot = parse_response(raw_exchange(server.port(), "GET /teapot HTTP/1.1\r\n\r\n"));
    CHECK_EQ(teapot.status, 418);
    CHECK(teapot.headers.rfind("HTTP/1.1 418 Unknown\r\n", 0) == 0);
    CHECK_EQ(header_value(teapot, "Content-Length"), "0");

    const ParsedResponse empty = parse_response(raw_exchange(server.port(), "GET /empty HTTP/1.1\r\n\r\n"));
    CHECK_EQ(empty.status, 204);
    CHECK(empty.headers.rfind("HTTP/1.1 204 Unknown\r\n", 0) == 0);
}

TEST_CASE("HTTP server reports bind errors and reason phrases") {
    CHECK_EQ(risklens::reason_phrase(200), "OK");
    CHECK_EQ(risklens::reason_phrase(201), "Created");
    CHECK_EQ(risklens::reason_phrase(400), "Bad Request");
    CHECK_EQ(risklens::reason_phrase(404), "Not Found");
    CHECK_EQ(risklens::reason_phrase(405), "Method Not Allowed");
    CHECK_EQ(risklens::reason_phrase(409), "Conflict");
    CHECK_EQ(risklens::reason_phrase(413), "Payload Too Large");
    CHECK_EQ(risklens::reason_phrase(415), "Unsupported Media Type");
    CHECK_EQ(risklens::reason_phrase(422), "Unprocessable Entity");
    CHECK_EQ(risklens::reason_phrase(500), "Internal Server Error");
    CHECK_EQ(risklens::reason_phrase(299), "Unknown");

    auto handler = [](const HttpRequest&) { return HttpResponse{}; };
    HttpServer primary("127.0.0.1", 0, handler);
    CHECK(primary.port() > 0);
    CHECK_THROWS_AS(HttpServer("127.0.0.1", primary.port(), handler), HttpServerError);
    HttpServer wildcard("", 0, handler);
    CHECK(wildcard.port() > 0);
    primary.stop();
    primary.stop();  // idempotent

    // A server that is never started still releases its socket when destroyed.
    {
        HttpServer idle("127.0.0.1", 0, handler);
        CHECK(idle.port() > 0);
    }
}
