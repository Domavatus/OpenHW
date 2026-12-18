#include "WebSocket.h"
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <strings.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/x509v3.h>

namespace {
constexpr auto stepTimeout = std::chrono::seconds(10);
constexpr auto pingInterval = std::chrono::seconds(20);
constexpr auto silenceLimit = std::chrono::seconds(60);
constexpr size_t maximumHeaders = 16384;

std::string base64(const unsigned char *data, int size)
{
    std::string text(4 * ((size + 2) / 3) + 1, '\0');
    text.resize(EVP_EncodeBlock(reinterpret_cast<unsigned char *>(text.data()), data, size));
    return text;
}
std::string acceptKey(const std::string &key)
{
    const std::string source = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned size = 0;
    if (!EVP_Digest(source.data(), source.size(), digest, &size, EVP_sha1(), nullptr)) return {};
    return base64(digest, static_cast<int>(size));
}
std::string header(const std::string &response, const char *name)
{
    const size_t length = std::strlen(name);
    for (size_t at = response.find("\r\n"); at != std::string::npos; at = response.find("\r\n", at)) {
        at += 2;
        if (strncasecmp(response.c_str() + at, name, length) || response[at + length] != ':') continue;
        size_t first = at + length + 1, last = response.find("\r\n", first);
        if (last == std::string::npos) last = response.size();
        while (first < last && (response[first] == ' ' || response[first] == '\t')) ++first;
        while (last > first && (response[last - 1] == ' ' || response[last - 1] == '\t')) --last;
        return response.substr(first, last - first);
    }
    return {};
}
}

WebSocket::WebSocket()
{
    if (pipe2(wake_, O_NONBLOCK | O_CLOEXEC)) wake_[0] = wake_[1] = -1;
}
WebSocket::~WebSocket()
{
    close();
    for (int end : wake_) if (end >= 0) ::close(end);
}
void WebSocket::wake()
{
    const char byte = 0;
    if (write(wake_[1], &byte, 1) < 0) {} // A full pipe already wakes the owner.
}
void WebSocket::close()
{
    if (tls_) { SSL_free(tls_); tls_ = nullptr; }
    if (context_) { SSL_CTX_free(context_); context_ = nullptr; }
    if (socket_ >= 0) { ::close(socket_); socket_ = -1; }
    input_.clear();
    partial_.clear();
    fragmented_ = false;
}
bool WebSocket::waitFor(short events, Clock::time_point deadline)
{
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (left <= 0 || (stop_ && *stop_)) return false;
        pollfd item{socket_, events, 0};
        // Short slices let the player cancel while a server does not answer.
        const int result = poll(&item, 1, static_cast<int>(std::min<long long>(left, 100)));
        if (result > 0) return true;
        if (result < 0 && errno != EINTR) return false;
    }
}
bool WebSocket::connectTcp(const std::string &host, const std::string &port, const std::atomic<bool> &stop)
{
    addrinfo hints{}, *list = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_ADDRCONFIG;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &list)) return false;
    for (addrinfo *item = list; item && socket_ < 0 && !stop; item = item->ai_next) {
        socket_ = socket(item->ai_family, item->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, item->ai_protocol);
        if (socket_ < 0) continue;
        int failure = 0;
        socklen_t size = sizeof(failure);
        if (connect(socket_, item->ai_addr, item->ai_addrlen) &&
            (errno != EINPROGRESS || !waitFor(POLLOUT, Clock::now() + stepTimeout) ||
             getsockopt(socket_, SOL_SOCKET, SO_ERROR, &failure, &size) || failure)) {
            ::close(socket_);
            socket_ = -1;
        }
    }
    freeaddrinfo(list);
    if (socket_ < 0) return false;
    const int enabled = 1;
    setsockopt(socket_, IPPROTO_TCP, TCP_NODELAY, &enabled, sizeof(enabled));
    return true;
}
bool WebSocket::startTls(const std::string &host)
{
    context_ = SSL_CTX_new(TLS_client_method());
    if (!context_ || !SSL_CTX_set_min_proto_version(context_, TLS1_2_VERSION) ||
        !SSL_CTX_set_default_verify_paths(context_)) return false;
    SSL_CTX_set_verify(context_, SSL_VERIFY_PEER, nullptr);
    tls_ = SSL_new(context_);
    if (!tls_ || !SSL_set_fd(tls_, socket_) || !SSL_set_tlsext_host_name(tls_, host.c_str()) ||
        !SSL_set1_host(tls_, host.c_str())) return false;
    SSL_set_mode(tls_, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    const auto deadline = Clock::now() + stepTimeout;
    for (;;) {
        ERR_clear_error();
        const int result = SSL_connect(tls_);
        if (result == 1) return true;
        const int reason = SSL_get_error(tls_, result);
        if (reason != SSL_ERROR_WANT_READ && reason != SSL_ERROR_WANT_WRITE) return false;
        if (!waitFor(reason == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, deadline)) return false;
    }
}
// Bytes read, 0 when the socket would block (events says for what), -1 at the end.
int WebSocket::readSome(unsigned char *data, size_t size, short &events)
{
    events = POLLIN;
    if (tls_) {
        ERR_clear_error();
        const int result = SSL_read(tls_, data, static_cast<int>(size));
        if (result > 0) return result;
        const int reason = SSL_get_error(tls_, result);
        if (reason == SSL_ERROR_WANT_WRITE) events = POLLOUT;
        return reason == SSL_ERROR_WANT_READ || reason == SSL_ERROR_WANT_WRITE ? 0 : -1;
    }
    const ssize_t result = recv(socket_, data, size, 0);
    if (result > 0) return static_cast<int>(result);
    return result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 0 : -1;
}
bool WebSocket::writeAll(const unsigned char *data, size_t size)
{
    const auto deadline = Clock::now() + stepTimeout;
    while (size) {
        short events = POLLOUT;
        ssize_t result;
        if (tls_) {
            ERR_clear_error();
            result = SSL_write(tls_, data, static_cast<int>(std::min<size_t>(size, 1 << 20)));
            if (result <= 0) {
                const int reason = SSL_get_error(tls_, static_cast<int>(result));
                if (reason != SSL_ERROR_WANT_READ && reason != SSL_ERROR_WANT_WRITE) return false;
                if (reason == SSL_ERROR_WANT_READ) events = POLLIN;
                result = 0;
            }
        } else {
            result = ::send(socket_, data, size, MSG_NOSIGNAL);
            if (result < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return false;
                result = 0;
            }
        }
        data += result;
        size -= static_cast<size_t>(result);
        if (size && !result && !waitFor(events, deadline)) return false;
    }
    return true;
}
bool WebSocket::upgrade(const std::string &authority, const std::string &path)
{
    unsigned char nonce[16];
    if (RAND_bytes(nonce, sizeof(nonce)) != 1) return false;
    const std::string key = base64(nonce, sizeof(nonce));
    const std::string request = "GET " + path + " HTTP/1.1\r\nHost: " + authority +
        "\r\nUser-Agent: OpenHW dedicated multiplayer/1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
        "Sec-WebSocket-Key: " + key + "\r\nSec-WebSocket-Version: 13\r\n\r\n";
    if (!writeAll(reinterpret_cast<const unsigned char *>(request.data()), request.size())) return false;

    const auto deadline = Clock::now() + stepTimeout;
    std::string response;
    size_t end;
    while ((end = response.find("\r\n\r\n")) == std::string::npos) {
        unsigned char buffer[4096];
        short events;
        const int size = readSome(buffer, sizeof(buffer), events);
        if (size < 0 || response.size() > maximumHeaders) return false;
        if (size) response.append(reinterpret_cast<char *>(buffer), static_cast<size_t>(size));
        else if (!waitFor(events, deadline)) return false;
    }
    input_.assign(response.begin() + static_cast<std::ptrdiff_t>(end) + 4, response.end());
    response.resize(end);
    return response.compare(0, 12, "HTTP/1.1 101") == 0 &&
        !strcasecmp(header(response, "Upgrade").c_str(), "websocket") &&
        header(response, "Sec-WebSocket-Accept") == acceptKey(key);
}
bool WebSocket::open(const std::string &url, const std::atomic<bool> &stop, std::string &error)
{
    close();
    stop_ = &stop;
    const bool secure = !url.compare(0, 8, "https://");
    if (!secure && url.compare(0, 7, "http://")) { error = "Invalid server address"; return false; }
    const size_t start = secure ? 8 : 7, slash = url.find('/', start);
    const std::string authority = url.substr(start, slash == std::string::npos ? slash : slash - start);
    const std::string path = slash == std::string::npos ? "/" : url.substr(slash);
    const size_t colon = authority.find(':');
    const std::string host = authority.substr(0, colon);
    const std::string port = colon == std::string::npos ? (secure ? "443" : "80") : authority.substr(colon + 1);
    if (host.empty() || port.empty() || port.find_first_not_of("0123456789") != std::string::npos ||
        std::any_of(url.begin(), url.end(), [](unsigned char c) { return c <= ' ' || c == 127; })) {
        error = "Invalid server address";
        return false;
    }
    if (!secure && host != "127.0.0.1" && host != "localhost") {
        error = "Online play requires HTTPS";
        return false;
    }
    if (!connectTcp(host, port, stop) || stop || (secure && !startTls(host)) || stop) {
        error = "Cannot reach the multiplayer server";
        close();
        return false;
    }
    if (!upgrade(authority, path)) {
        error = "Server connection was not accepted";
        close();
        return false;
    }
    heard_ = pinged_ = Clock::now();
    return true;
}
bool WebSocket::frame(unsigned opcode, const unsigned char *data, size_t size)
{
    std::vector<unsigned char> bytes{static_cast<unsigned char>(0x80 | opcode)};
    const int extra = size < 126 ? 0 : size <= 0xffff ? 2 : 8;
    bytes.push_back(static_cast<unsigned char>(0x80 | (extra == 0 ? size : extra == 2 ? 126 : 127)));
    for (int i = extra - 1; i >= 0; --i) bytes.push_back(static_cast<unsigned char>(static_cast<uint64_t>(size) >> (8 * i)));
    unsigned char mask[4];
    if (RAND_bytes(mask, sizeof(mask)) != 1) return false;
    bytes.insert(bytes.end(), mask, mask + 4);
    for (size_t i = 0; i < size; ++i) bytes.push_back(data[i] ^ mask[i & 3]);
    return writeAll(bytes.data(), bytes.size());
}
bool WebSocket::send(const unsigned char *data, size_t size) { return frame(2, data, size); }

// Consumes at most one frame of input_. Servers must not mask their frames and
// no extension was negotiated, so any reserved bit is a protocol error.
WebSocket::Event WebSocket::parse(std::vector<unsigned char> &message, size_t maximum, bool &progress)
{
    progress = false;
    if (input_.size() < 2) return Event::Idle;
    const bool final = input_[0] & 0x80;
    const unsigned opcode = input_[0] & 15;
    uint64_t size = input_[1] & 127;
    size_t at = 2;
    if ((input_[0] & 0x70) || (input_[1] & 0x80)) return Event::Closed;
    if (size >= 126) {
        const size_t extra = size == 126 ? 2 : 8;
        if (input_.size() < 2 + extra) return Event::Idle;
        size = 0;
        for (; at < 2 + extra; ++at) size = size << 8 | input_[at];
    }
    if (opcode >= 8 ? !final || size > 125 : size > maximum || partial_.size() + size > maximum) return Event::Closed;
    if (input_.size() - at < size) return Event::Idle;
    const unsigned char *payload = input_.data() + at;
    Event result = Event::Idle;
    if (opcode == 9) {
        if (!frame(10, payload, size)) return Event::Closed;
    } else if (opcode == 8) {
        frame(8, payload, std::min<size_t>(size, 2));
        return Event::Closed;
    } else if (opcode == 0 || opcode == 2) {
        if ((opcode == 0) != fragmented_) return Event::Closed;
        partial_.insert(partial_.end(), payload, payload + size);
        fragmented_ = !final;
        if (final) {
            message.swap(partial_);
            partial_.clear();
            result = Event::Message;
        }
    } else if (opcode != 10) return Event::Closed;
    input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>(at + size));
    progress = true;
    return result;
}
WebSocket::Event WebSocket::receive(std::vector<unsigned char> &message, size_t maximum)
{
    for (;;) {
        bool progress;
        const Event event = parse(message, maximum, progress);
        if (event != Event::Idle) return event;
        if (progress) continue;

        unsigned char buffer[16384];
        short events;
        const int size = readSome(buffer, sizeof(buffer), events);
        const auto now = Clock::now();
        if (size < 0) return Event::Closed;
        if (size) {
            input_.insert(input_.end(), buffer, buffer + size);
            heard_ = now;
            continue;
        }
        if (now - heard_ > silenceLimit) return Event::Closed;
        if (now - heard_ > pingInterval && now - pinged_ > pingInterval) {
            if (!frame(9, nullptr, 0)) return Event::Closed;
            pinged_ = now;
        }
        pollfd items[2] = {{socket_, events, 0}, {wake_[0], POLLIN, 0}};
        if (poll(items, 2, 1000) < 0 && errno != EINTR) return Event::Closed;
        if (items[1].revents & POLLIN) {
            char drained[64];
            while (read(wake_[0], drained, sizeof(drained)) > 0) {}
            return Event::Idle;
        }
    }
}
