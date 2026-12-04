#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

// The camera remote control: changes the phone's zoom, brightness and locks from this computer.
//
// The phone announces its address, control port and a key inside the video (see PhoneInfo). This connects
// out to the phone over TCP, so Windows Firewall needs no new rule, and only a computer receiving the video
// knows the key. Protocol (one line each): "hello <key>", then commands such as "zoom 2.5"; the phone answers
// with "state <key=value;...>" after every change. See android/.../net/RemoteControl.kt.
class PhoneControl {
public:
    // The phone's camera settings as "key=value;..." text, or "" when the control connection is down.
    using StateFn = std::function<void(const std::string&)>;

    explicit PhoneControl(StateFn onState);
    ~PhoneControl();

    // Where the phone said it can be reached. Called about once a second; reconnects if it changed.
    void setTarget(const std::string& ip, int port, const std::string& key);
    // Sends one command, for example "zoom 2.5". False if the phone isn't connected.
    bool send(const std::string& command);

private:
    void run();
    // Waits up to ms, returning early when stopping or the target changes.
    void pause(int ms, uint64_t generation);

    StateFn onState_;
    std::mutex lock_;
    std::condition_variable wake_;
    std::string ip_, key_;
    int port_ = 0;
    uint64_t generation_ = 0;
    uintptr_t socket_ = ~uintptr_t(0);  // SOCKET; INVALID_SOCKET when not connected
    std::atomic<bool> running_{true};
    std::thread thread_;
};
