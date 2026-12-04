#include "PhoneControl.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <chrono>

namespace {

// Connects with a time limit, so a phone that went away doesn't hold things up.
SOCKET connectTo(const std::string& ip, int port, int timeoutMs) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port));
    if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) return INVALID_SOCKET;

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return s;
    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);
    connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr);
    fd_set writable, failed;
    FD_ZERO(&writable);
    FD_ZERO(&failed);
    FD_SET(s, &writable);
    FD_SET(s, &failed);
    timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    if (select(0, nullptr, &writable, &failed, &tv) != 1 || !FD_ISSET(s, &writable)) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    nonBlocking = 0;
    ioctlsocket(s, FIONBIO, &nonBlocking);
    BOOL noDelay = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof noDelay);
    return s;
}

bool sendAll(SOCKET s, const std::string& text) {
    size_t sent = 0;
    while (sent < text.size()) {
        int n = ::send(s, text.data() + sent, static_cast<int>(text.size() - sent), 0);
        if (n <= 0) return false;
        sent += n;
    }
    return true;
}

}  // namespace

PhoneControl::PhoneControl(StateFn onState) : onState_(std::move(onState)) {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    thread_ = std::thread([this] { run(); });
}

PhoneControl::~PhoneControl() {
    running_ = false;
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    WSACleanup();
}

void PhoneControl::setTarget(const std::string& ip, int port, const std::string& key) {
    {
        std::lock_guard<std::mutex> g(lock_);
        if (ip == ip_ && port == port_ && key == key_) return;
        ip_ = ip;
        port_ = port;
        key_ = key;
        generation_++;
    }
    wake_.notify_all();
}

bool PhoneControl::send(const std::string& command) {
    if (command.empty() || command.find('\n') != std::string::npos) return false;
    std::lock_guard<std::mutex> g(lock_);
    if (socket_ == INVALID_SOCKET) return false;
    return sendAll(static_cast<SOCKET>(socket_), command + "\n");
}

void PhoneControl::pause(int ms, uint64_t generation) {
    std::unique_lock<std::mutex> g(lock_);
    wake_.wait_for(g, std::chrono::milliseconds(ms), [&] { return !running_ || generation_ != generation; });
}

void PhoneControl::run() {
    while (running_) {
        std::string ip, key;
        int port;
        uint64_t generation;
        {
            std::lock_guard<std::mutex> g(lock_);
            ip = ip_;
            key = key_;
            port = port_;
            generation = generation_;
        }
        if (ip.empty() || port <= 0) {
            pause(1000, generation);
            continue;
        }

        SOCKET s = connectTo(ip, port, 2000);
        if (s == INVALID_SOCKET || !sendAll(s, "hello " + key + "\n")) {
            if (s != INVALID_SOCKET) closesocket(s);
            pause(1000, generation);
            continue;
        }
        {
            std::lock_guard<std::mutex> g(lock_);
            socket_ = s;
        }

        std::string buffer, lastState;
        char chunk[2048];
        while (running_) {
            {
                std::lock_guard<std::mutex> g(lock_);
                if (generation_ != generation) break;  // the phone moved, or a new phone took over
            }
            fd_set readable;
            FD_ZERO(&readable);
            FD_SET(s, &readable);
            timeval tv{0, 300 * 1000};
            int ready = select(0, &readable, nullptr, nullptr, &tv);
            if (ready < 0) break;
            if (ready == 0) continue;
            int n = recv(s, chunk, sizeof chunk, 0);
            if (n <= 0) break;
            buffer.append(chunk, n);
            if (buffer.size() > 65536) break;  // not a StreamLens phone
            size_t end;
            while ((end = buffer.find('\n')) != std::string::npos) {
                std::string line = buffer.substr(0, end);
                buffer.erase(0, end + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.rfind("state ", 0) == 0 && line.size() > 6) {
                    lastState = line.substr(6);
                    if (onState_) onState_(lastState);
                }
            }
        }

        {
            std::lock_guard<std::mutex> g(lock_);
            socket_ = ~uintptr_t(0);
        }
        closesocket(s);
        if (!lastState.empty() && onState_) onState_("");
        if (running_) pause(1000, generation);
    }
}
