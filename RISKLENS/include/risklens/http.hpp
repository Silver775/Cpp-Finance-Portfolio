#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>

namespace risklens {

/** Parsed HTTP/1.1 request (one request per connection). */
struct HttpRequest {
    std::string method;
    std::string target;
    std::string path;
    std::string query;
    std::map<std::string, std::string> headers;  // lowercase names
    std::string body;

    /** Returns the header value or an empty optional-like string when absent. */
    bool hasHeader(const std::string& lowerName) const;
    std::string header(const std::string& lowerName) const;
};

/** HTTP response produced by the API router or the HTTP layer. */
struct HttpResponse {
    int status = 200;
    std::map<std::string, std::string> headers;
    std::string body;
};

/** HTTP status reason phrase. */
std::string reason_phrase(int status);

class HttpServerError : public std::runtime_error {
public:
    explicit HttpServerError(const std::string& message) : std::runtime_error(message) {}
};

/**
 * Small blocking HTTP/1.1 server (POSIX sockets or Winsock). Each accepted connection is
 * served on a detached thread, reads one request and answers with Connection: close.
 */
class HttpServer {
public:
    using Handler = std::function<HttpResponse(const HttpRequest&)>;

    HttpServer(std::string host, int port, Handler handler);
    ~HttpServer();

    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    /** Binds, listens and serves until stop() is called or the process is interrupted. */
    void start();

    /** Requests the accept loop to end; safe to call from another thread. */
    void stop();

    /** Actual bound port (useful when port 0 was requested). */
    int port() const noexcept;

private:
    static constexpr std::uintptr_t kInvalidSocket = ~static_cast<std::uintptr_t>(0);

    void serveConnection(std::uintptr_t clientSocket);
    std::uintptr_t acceptLoopSocket() const;

    std::string host_;
    int port_;
    Handler handler_;
    std::atomic<std::uintptr_t> listenSocket_{kInvalidSocket};
    bool started_ = false;
    std::atomic<bool> stopRequested_{false};
};

}  // namespace risklens
