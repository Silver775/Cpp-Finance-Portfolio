#include "risklens/http.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace risklens {

namespace {

#ifdef _WIN32
using NativeSocket = SOCKET;
#else
using NativeSocket = int;
#endif

#ifdef _WIN32
using SockLen = int;
#else
using SockLen = socklen_t;
#endif

constexpr std::size_t kMaxHeaderBytes = 64U * 1024U;
constexpr std::size_t kMaxBodyBytes = 1024U * 1024U;

NativeSocket native(std::uintptr_t handle) {
    return static_cast<NativeSocket>(static_cast<std::intptr_t>(handle));
}

std::uintptr_t handle_of(NativeSocket socket) {
    return static_cast<std::uintptr_t>(static_cast<std::intptr_t>(socket));
}

bool invalid_native(NativeSocket socket) {
    return socket == static_cast<NativeSocket>(-1);
}

void close_native(NativeSocket socket) {
#ifdef _WIN32
    closesocket(socket);
#else
    ::close(socket);
#endif
}

std::string last_socket_error() {
#ifdef _WIN32
    return "WSA error " + std::to_string(WSAGetLastError());
#else
    return std::strerror(errno);
#endif
}

void ensure_network_initialized() {
#ifdef _WIN32
    struct WinsockGuard {
        WinsockGuard() {
            WSADATA data;
            if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
                throw HttpServerError("WSAStartup failed");
            }
        }
        ~WinsockGuard() {
            WSACleanup();
        }
    };
    static WinsockGuard guard;
    (void)guard;
#else
    static const bool once = [] {
        std::signal(SIGPIPE, SIG_IGN);
        return true;
    }();
    (void)once;
#endif
}

int recv_chunk(NativeSocket socket, char* buffer, int length) {
#ifdef _WIN32
    return recv(socket, buffer, length, 0);
#else
    return static_cast<int>(::recv(socket, buffer, static_cast<std::size_t>(length), 0));
#endif
}

bool send_all(NativeSocket socket, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const std::size_t remaining = data.size() - sent;
        const int chunk = static_cast<int>(std::min<std::size_t>(remaining, 64U * 1024U));
#ifdef _WIN32
        const int written = send(socket, data.data() + sent, chunk, 0);
#else
        const int written = static_cast<int>(::send(socket, data.data() + sent, static_cast<std::size_t>(chunk), 0));
#endif
        if (written <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(written);
    }
    return true;
}

std::string trim_ows(const std::string& value) {
    std::size_t begin = 0;
    while (begin < value.size() && (value[begin] == ' ' || value[begin] == '\t')) {
        ++begin;
    }
    std::size_t end = value.size();
    while (end > begin && (value[end - 1] == ' ' || value[end - 1] == '\t')) {
        --end;
    }
    return value.substr(begin, end - begin);
}

std::string lower_ascii(std::string value) {
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

HttpResponse transport_error(int status, const std::string& code, const std::string& message) {
    HttpResponse response;
    response.status = status;
    response.headers["Content-Type"] = "application/json";
    response.body = "{\"error\":{\"code\":\"" + code + "\",\"message\":\"" + message + "\"}}";
    return response;
}

bool parse_non_negative(const std::string& raw, std::size_t& out) {
    if (raw.empty()) {
        return false;
    }
    for (const char ch : raw) {
        if (ch < '0' || ch > '9') {
            return false;
        }
    }
    std::size_t value = 0;
    for (const char ch : raw) {
        if (value <= kMaxBodyBytes) {
            value = value * 10U + static_cast<std::size_t>(ch - '0');
            if (value > kMaxBodyBytes) {
                value = kMaxBodyBytes + 1U;  // saturate: valid number, but over the limit
            }
        }
    }
    out = value;
    return true;
}

/** Parses the header block (without the final CRLFCRLF) and returns false when malformed. */
bool parse_head(const std::string& head, HttpRequest& request) {
    const std::size_t firstBreak = head.find("\r\n");
    const std::string requestLine = firstBreak == std::string::npos ? head : head.substr(0, firstBreak);
    const std::size_t firstSpace = requestLine.find(' ');
    const std::size_t secondSpace = firstSpace == std::string::npos ? std::string::npos
                                                                     : requestLine.find(' ', firstSpace + 1);
    if (firstSpace == std::string::npos || secondSpace == std::string::npos
            || requestLine.find(' ', secondSpace + 1) != std::string::npos) {
        return false;
    }
    request.method = requestLine.substr(0, firstSpace);
    request.target = requestLine.substr(firstSpace + 1, secondSpace - firstSpace - 1);
    const std::string version = requestLine.substr(secondSpace + 1);
    if (request.method.empty() || request.target.empty() || version.rfind("HTTP/", 0) != 0) {
        return false;
    }
    if (request.target[0] != '/') {
        return false;
    }
    const std::size_t question = request.target.find('?');
    if (question == std::string::npos) {
        request.path = request.target;
        request.query.clear();
    } else {
        request.path = request.target.substr(0, question);
        request.query = request.target.substr(question + 1);
    }
    if (firstBreak != std::string::npos) {
        std::size_t pos = firstBreak + 2;
        while (pos < head.size()) {
            const std::size_t next = head.find("\r\n", pos);
            const std::string line = next == std::string::npos ? head.substr(pos) : head.substr(pos, next - pos);
            const std::size_t colon = line.find(':');
            if (colon == std::string::npos || colon == 0) {
                return false;
            }
            const std::string name = lower_ascii(trim_ows(line.substr(0, colon)));
            const std::string value = trim_ows(line.substr(colon + 1));
            if (name.empty()) {
                return false;
            }
            request.headers[name] = value;
            if (next == std::string::npos) {
                break;
            }
            pos = next + 2;
        }
    }
    return true;
}

void write_response(NativeSocket socket, const HttpResponse& response) {
    std::string out = "HTTP/1.1 " + std::to_string(response.status) + " " + reason_phrase(response.status) + "\r\n";
    bool hasContentType = false;
    for (const auto& [name, value] : response.headers) {
        if (lower_ascii(name) == "content-length" || lower_ascii(name) == "connection") {
            continue;
        }
        if (lower_ascii(name) == "content-type") {
            hasContentType = true;
        }
        out += name + ": " + value + "\r\n";
    }
    if (!hasContentType) {
        out += "Content-Type: application/json\r\n";
    }
    out += "Content-Length: " + std::to_string(response.body.size()) + "\r\n";
    out += "Connection: close\r\n\r\n";
    out += response.body;
    send_all(socket, out);
}

}  // namespace

std::string reason_phrase(int status) {
    switch (status) {
        case 200:
            return "OK";
        case 201:
            return "Created";
        case 400:
            return "Bad Request";
        case 404:
            return "Not Found";
        case 405:
            return "Method Not Allowed";
        case 409:
            return "Conflict";
        case 413:
            return "Payload Too Large";
        case 415:
            return "Unsupported Media Type";
        case 422:
            return "Unprocessable Entity";
        case 500:
            return "Internal Server Error";
        default:
            return "Unknown";
    }
}

HttpServer::HttpServer(std::string host, int port, Handler handler)
    : host_(std::move(host)), port_(port), handler_(std::move(handler)) {
    ensure_network_initialized();
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;
    addrinfo* addresses = nullptr;
    const std::string portText = std::to_string(port_);
    const char* node = host_.empty() ? nullptr : host_.c_str();
    if (getaddrinfo(node, portText.c_str(), &hints, &addresses) != 0 || addresses == nullptr) {
        throw HttpServerError("cannot resolve bind address " + host_ + " (" + last_socket_error() + ")");
    }
    std::string lastError;
    for (addrinfo* address = addresses; address != nullptr; address = address->ai_next) {
        NativeSocket candidate = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (invalid_native(candidate)) {
            lastError = last_socket_error();
            continue;
        }
#ifndef _WIN32
        int reuse = 1;
        setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
        if (bind(candidate, address->ai_addr, static_cast<SockLen>(address->ai_addrlen)) != 0) {
            lastError = last_socket_error();
            close_native(candidate);
            continue;
        }
        if (listen(candidate, SOMAXCONN) != 0) {
            lastError = last_socket_error();
            close_native(candidate);
            continue;
        }
        sockaddr_in bound{};
        SockLen boundLength = static_cast<SockLen>(sizeof(bound));
        if (getsockname(candidate, reinterpret_cast<sockaddr*>(&bound), &boundLength) == 0) {
            port_ = static_cast<int>(ntohs(bound.sin_port));
        }
        listenSocket_.store(handle_of(candidate));
        break;
    }
    freeaddrinfo(addresses);
    if (listenSocket_.load() == kInvalidSocket) {
        throw HttpServerError("cannot bind " + host_ + ":" + std::to_string(port_) + " (" + lastError + ")");
    }
}

HttpServer::~HttpServer() {
    stop();
}

void HttpServer::stop() {
    stopRequested_.store(true);
    const std::uintptr_t handle = listenSocket_.exchange(kInvalidSocket);
    if (handle != kInvalidSocket) {
        const NativeSocket socket = native(handle);
#ifndef _WIN32
        // On POSIX, close() does not reliably wake a thread blocked in accept();
        // shutdown() makes accept() return immediately with an error.
        ::shutdown(socket, SHUT_RDWR);
#endif
        close_native(socket);
    }
}

int HttpServer::port() const noexcept {
    return port_;
}

std::uintptr_t HttpServer::acceptLoopSocket() const {
    return listenSocket_.load();
}

void HttpServer::serveConnection(std::uintptr_t clientHandle) {
    const NativeSocket client = native(clientHandle);
    std::string buffer;
    char chunk[4096];
    std::size_t headerEnd = std::string::npos;
    while ((headerEnd = buffer.find("\r\n\r\n")) == std::string::npos) {
        if (buffer.size() > kMaxHeaderBytes) {
            write_response(client, transport_error(400, "INVALID_HTTP_REQUEST", "HTTP request headers are too large."));
            close_native(client);
            return;
        }
        const int received = recv_chunk(client, chunk, static_cast<int>(sizeof(chunk)));
        if (received <= 0) {
            if (!buffer.empty()) {
                write_response(client, transport_error(400, "INVALID_HTTP_REQUEST", "Malformed HTTP request."));
            }
            close_native(client);
            return;
        }
        buffer.append(chunk, static_cast<std::size_t>(received));
    }

    HttpRequest request;
    if (!parse_head(buffer.substr(0, headerEnd), request)) {
        write_response(client, transport_error(400, "INVALID_HTTP_REQUEST", "Malformed HTTP request."));
        close_native(client);
        return;
    }

    std::size_t contentLength = 0;
    const auto lengthIt = request.headers.find("content-length");
    if (lengthIt != request.headers.end() && !parse_non_negative(lengthIt->second, contentLength)) {
        write_response(client, transport_error(400, "INVALID_HTTP_REQUEST", "Invalid Content-Length header."));
        close_native(client);
        return;
    }
    if (contentLength > kMaxBodyBytes) {
        write_response(client, transport_error(413, "PAYLOAD_TOO_LARGE", "Request body exceeds 1048576 bytes."));
        close_native(client);
        return;
    }
    if (request.headers.find("transfer-encoding") != request.headers.end()) {
        write_response(client, transport_error(400, "INVALID_HTTP_REQUEST", "Chunked request bodies are not supported."));
        close_native(client);
        return;
    }

    std::size_t bodyStart = headerEnd + 4U;
    while (buffer.size() - bodyStart < contentLength) {
        const int received = recv_chunk(client, chunk, static_cast<int>(sizeof(chunk)));
        if (received <= 0) {
            write_response(client, transport_error(400, "INVALID_HTTP_REQUEST", "Incomplete HTTP request body."));
            close_native(client);
            return;
        }
        buffer.append(chunk, static_cast<std::size_t>(received));
    }
    request.body = buffer.substr(bodyStart, contentLength);

    HttpResponse response;
    try {
        response = handler_(request);
    } catch (const std::exception&) {
        response = transport_error(500, "INTERNAL_ERROR", "Unexpected server error.");
    } catch (...) {
        response = transport_error(500, "INTERNAL_ERROR", "Unexpected server error.");
    }
    write_response(client, response);
    close_native(client);
}

void HttpServer::start() {
    if (started_) {
        throw HttpServerError("HTTP server is already running");
    }
    started_ = true;
    const std::uintptr_t handle = acceptLoopSocket();
    if (handle == kInvalidSocket) {
        throw HttpServerError("HTTP server is not bound");
    }
    const NativeSocket listenSocket = native(handle);
    while (!stopRequested_.load()) {
        sockaddr_storage address{};
        SockLen addressLength = static_cast<SockLen>(sizeof(address));
        const NativeSocket client = accept(listenSocket, reinterpret_cast<sockaddr*>(&address), &addressLength);
        if (invalid_native(client)) {
            if (stopRequested_.load()) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        std::thread([this, client]() { serveConnection(handle_of(client)); }).detach();
    }
}

}  // namespace risklens
