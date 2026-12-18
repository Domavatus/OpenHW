// Client side of RFC 6455 over TLS (OpenSSL) or, for loopback tests, plain TCP.
// One thread owns the socket; wake() may be called from any other thread.
#ifndef OPENHW_LINUX_WEBSOCKET_H
#define OPENHW_LINUX_WEBSOCKET_H
#include <atomic>
#include <chrono>
#include <cstddef>
#include <string>
#include <vector>
#include <openssl/ssl.h>

class WebSocket {
public:
    enum class Event { Message, Idle, Closed };

    WebSocket();
    ~WebSocket();
    WebSocket(const WebSocket &) = delete;
    WebSocket &operator=(const WebSocket &) = delete;

    // Blocks for at most about ten seconds per network step. On failure,
    // returns false with a message that can be shown to the player.
    bool open(const std::string &url, const std::atomic<bool> &stop, std::string &error);
    bool send(const unsigned char *data, size_t size);
    // Returns after one complete binary message, after wake(), or when the
    // connection ends. Idle tells the owner to look at its outgoing queue.
    Event receive(std::vector<unsigned char> &message, size_t maximum);
    void wake();
    void close();

private:
    using Clock = std::chrono::steady_clock;
    bool connectTcp(const std::string &host, const std::string &port, const std::atomic<bool> &stop);
    bool startTls(const std::string &host);
    bool upgrade(const std::string &authority, const std::string &path);
    bool waitFor(short events, Clock::time_point deadline);
    int readSome(unsigned char *data, size_t size, short &events);
    bool writeAll(const unsigned char *data, size_t size);
    bool frame(unsigned opcode, const unsigned char *data, size_t size);
    Event parse(std::vector<unsigned char> &message, size_t maximum, bool &progress);

    const std::atomic<bool> *stop_ = nullptr;
    int socket_ = -1;
    int wake_[2] = {-1, -1};
    SSL_CTX *context_ = nullptr;
    SSL *tls_ = nullptr;
    std::vector<unsigned char> input_, partial_;
    bool fragmented_ = false;
    Clock::time_point heard_{}, pinged_{};
};
#endif
