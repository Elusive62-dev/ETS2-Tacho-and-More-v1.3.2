#include "http_server.h"

#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
typedef int socklen_t;
#define CLOSESOCK closesocket
#define BAD_SOCK INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef int sock_t;
#define CLOSESOCK close
#define BAD_SOCK (-1)
#endif

static const size_t kMaxHeader = 32 * 1024;
static const size_t kMaxBody = 12 * 1024 * 1024;  // signatures are PNG data URLs

static std::string url_decode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '+') {
            out += ' ';
        } else if (c == '%' && i + 2 < s.size()) {
            auto hex = [](char h) -> int {
                if (h >= '0' && h <= '9') return h - '0';
                if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                return -1;
            };
            int a = hex(s[i + 1]), b = hex(s[i + 2]);
            if (a >= 0 && b >= 0) {
                out += (char)(a * 16 + b);
                i += 2;
            } else {
                out += c;
            }
        } else {
            out += c;
        }
    }
    return out;
}

static const char* status_text(int code) {
    switch (code) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 409: return "Conflict";
        case 413: return "Payload Too Large";
        default: return "Error";
    }
}

bool HttpServer::start(int port, bool lan, Handler handler, Tick tick) {
    handler_ = std::move(handler);
    tick_ = std::move(tick);
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
#endif
    for (int p = port; p < port + 10; ++p) {
        sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == BAD_SOCK) continue;
#ifndef _WIN32
        int yes = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof yes);
#else
        // Exclusive so a second game instance can't silently share the port.
        BOOL excl = TRUE;
        setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
#endif
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons((unsigned short)p);
        addr.sin_addr.s_addr = htonl(lan ? INADDR_ANY : INADDR_LOOPBACK);
        if (bind(s, (sockaddr*)&addr, sizeof addr) == 0 && listen(s, 8) == 0) {
            listen_sock_ = (long long)s;
            port_ = p;
            running_ = true;
            thread_ = std::thread(&HttpServer::loop, this);
            return true;
        }
        CLOSESOCK(s);
    }
#ifdef _WIN32
    WSACleanup();
#endif
    return false;
}

std::string HttpServer::get_local(int port, const std::string& path, int timeout_ms) {
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return "";
    struct Cleanup { ~Cleanup() { WSACleanup(); } } cleanup;
#endif
    sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == BAD_SOCK) return "";
#ifdef _WIN32
    DWORD tv = (DWORD)timeout_ms;
#else
    timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
#endif
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof tv);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string out;
    if (connect(s, (sockaddr*)&addr, sizeof addr) == 0) {
        std::string req = "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
        send(s, req.data(), (int)req.size(), 0);
        char buf[4096];
        for (;;) {
            int n = (int)recv(s, buf, sizeof buf, 0);
            if (n <= 0) break;
            out.append(buf, (size_t)n);
            if (out.size() > 256 * 1024) break;
        }
    }
    CLOSESOCK(s);
    size_t hdr = out.find("\r\n\r\n");
    if (out.rfind("HTTP/1.", 0) != 0 || hdr == std::string::npos || out.find(" 200 ") > 12) return "";
    return out.substr(hdr + 4);
}

std::string HttpServer::lan_ip() {
    // Connecting a UDP socket only picks a route; nothing is transmitted.
    sock_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == BAD_SOCK) return "";
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(53);
    dst.sin_addr.s_addr = htonl(0x08080808);
    std::string out;
    if (connect(s, (sockaddr*)&dst, sizeof dst) == 0) {
        sockaddr_in me{};
        socklen_t len = sizeof me;
        if (getsockname(s, (sockaddr*)&me, &len) == 0) {
            unsigned long a = ntohl(me.sin_addr.s_addr);
            char b[32];
            std::snprintf(b, sizeof b, "%lu.%lu.%lu.%lu", (a >> 24) & 255, (a >> 16) & 255, (a >> 8) & 255, a & 255);
            out = b;
        }
    }
    CLOSESOCK(s);
    return out == "0.0.0.0" ? "" : out;
}

void HttpServer::reap(bool all) {
    for (size_t i = 0; i < conns_.size();) {
        if (all || conns_[i].done->load()) {
            if (conns_[i].t.joinable()) conns_[i].t.join();
            conns_.erase(conns_.begin() + (long)i);
        } else {
            ++i;
        }
    }
}

void HttpServer::stop() {
    if (!running_.exchange(false)) {
        if (thread_.joinable()) thread_.join();
        return;
    }
    if (thread_.joinable()) thread_.join();
    reap(true);
    if (listen_sock_ != -1) {
        CLOSESOCK((sock_t)listen_sock_);
        listen_sock_ = -1;
    }
#ifdef _WIN32
    WSACleanup();
#endif
}

void HttpServer::loop() {
    sock_t ls = (sock_t)listen_sock_;
    while (running_) {
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(ls, &rd);
        timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 250 * 1000;
        int r = select((int)ls + 1, &rd, nullptr, nullptr, &tv);
        if (r > 0 && FD_ISSET(ls, &rd)) {
            sock_t c = accept(ls, nullptr, nullptr);
            if (c != BAD_SOCK) {
                reap(false);
                if (conns_.size() >= 12) {  // browsers pre-connect; don't let idle sockets block others
                    serve_one((long long)c);
                    CLOSESOCK(c);
                } else {
                    auto done = std::make_shared<std::atomic<bool>>(false);
                    long long cc = (long long)c;
                    conns_.push_back({std::thread([this, cc, done] {
                                          serve_one(cc);
                                          CLOSESOCK((sock_t)cc);
                                          done->store(true);
                                      }),
                                      done});
                }
            }
        }
        reap(false);
        if (tick_) tick_();
    }
}

static bool send_all(sock_t c, const std::string& data) {
    size_t off = 0;
    while (off < data.size()) {
        int n = send(c, data.data() + off, (int)(data.size() - off), 0);
        if (n <= 0) return false;
        off += (size_t)n;
    }
    return true;
}

void HttpServer::serve_one(long long client) {
    sock_t c = (sock_t)client;
#ifdef _WIN32
    DWORD to = 3000;
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, (const char*)&to, sizeof to);
#else
    timeval to{3, 0};
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof to);
#endif
    std::string buf;
    char tmp[16384];
    size_t header_end = std::string::npos;
    while (header_end == std::string::npos) {
        int n = recv(c, tmp, sizeof tmp, 0);
        if (n <= 0) return;
        buf.append(tmp, (size_t)n);
        header_end = buf.find("\r\n\r\n");
        if (header_end == std::string::npos && buf.size() > kMaxHeader) return;
    }

    HttpRequest req;
    std::string head = buf.substr(0, header_end);
    size_t line_end = head.find("\r\n");
    std::string request_line = head.substr(0, line_end);
    size_t sp1 = request_line.find(' ');
    size_t sp2 = request_line.find(' ', sp1 == std::string::npos ? 0 : sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) return;
    req.method = request_line.substr(0, sp1);
    std::string target = request_line.substr(sp1 + 1, sp2 - sp1 - 1);
    size_t q = target.find('?');
    req.path = url_decode(target.substr(0, q));
    if (q != std::string::npos) {
        std::string qs = target.substr(q + 1);
        size_t pos = 0;
        while (pos <= qs.size()) {
            size_t amp = qs.find('&', pos);
            std::string kv = qs.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
            size_t eq = kv.find('=');
            if (!kv.empty()) {
                if (eq == std::string::npos) req.query[url_decode(kv)] = "";
                else req.query[url_decode(kv.substr(0, eq))] = url_decode(kv.substr(eq + 1));
            }
            if (amp == std::string::npos) break;
            pos = amp + 1;
        }
    }

    size_t content_length = 0;
    {
        size_t pos = line_end == std::string::npos ? head.size() : line_end + 2;
        while (pos < head.size()) {
            size_t e = head.find("\r\n", pos);
            std::string line = head.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
            size_t colon = line.find(':');
            if (colon != std::string::npos) {
                std::string k = line.substr(0, colon);
                for (auto& ch : k) ch = (char)tolower((unsigned char)ch);
                if (k == "content-length") content_length = (size_t)std::strtoull(line.c_str() + colon + 1, nullptr, 10);
            }
            if (e == std::string::npos) break;
            pos = e + 2;
        }
    }

    HttpResponse res;
    if (content_length > kMaxBody) {
        res.status = 413;
        res.body = "{\"ok\":false,\"error\":\"too large\"}";
    } else {
        req.body = buf.substr(header_end + 4);
        while (req.body.size() < content_length) {
            int n = recv(c, tmp, sizeof tmp, 0);
            if (n <= 0) return;
            req.body.append(tmp, (size_t)n);
        }
        if (req.body.size() > content_length) req.body.resize(content_length);
        try {
            res = handler_(req);
        } catch (...) {
            res.status = 500;
            res.body = "{\"ok\":false,\"error\":\"internal\"}";
        }
    }

    std::string out = "HTTP/1.1 " + std::to_string(res.status) + " " + status_text(res.status) + "\r\n";
    out += "Content-Type: " + res.content_type + "\r\n";
    out += "Content-Length: " + std::to_string(res.body.size()) + "\r\n";
    out += "Cache-Control: no-store\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n\r\n";
    if (send_all(c, out)) send_all(c, res.body);
}
