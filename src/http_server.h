// Minimal blocking HTTP/1.1 server on its own thread. One connection at a time,
// Connection: close. Only meant for the run sheet page on localhost / LAN.
#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

struct HttpRequest {
    std::string method;
    std::string path;                          // without query string
    std::map<std::string, std::string> query;  // URL-decoded
    std::string body;
};

struct HttpResponse {
    int status = 200;
    std::string content_type = "application/json; charset=utf-8";
    std::string body;
};

class HttpServer {
public:
    using Handler = std::function<HttpResponse(const HttpRequest&)>;
    using Tick = std::function<void()>;

    // Tries port, port+1 ... port+9. Returns false if none could be bound.
    bool start(int port, bool lan, Handler handler, Tick tick);
    void stop();
    int port() const { return port_; }
    // Primary IPv4 address of this PC on the local network (no packets are sent). "" if unknown.
    static std::string lan_ip();
    // GET http://127.0.0.1:<port><path> with a short timeout. Returns the body, or "" on any failure.
    static std::string get_local(int port, const std::string& path, int timeout_ms = 400);
    ~HttpServer() { stop(); }

private:
    void loop();
    void serve_one(long long client);

    struct Conn {
        std::thread t;
        std::shared_ptr<std::atomic<bool>> done;
    };
    void reap(bool all);

    std::thread thread_;
    std::vector<Conn> conns_;  // touched only by the accept thread (and stop() after it has joined)
    std::atomic<bool> running_{false};
    long long listen_sock_ = -1;
    int port_ = 0;
    Handler handler_;
    Tick tick_;
};
