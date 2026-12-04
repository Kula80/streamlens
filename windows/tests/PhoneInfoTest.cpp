// Checks that the laptop reads the battery message exactly as the phone app writes it
// (android/.../mux/PhoneInfoSei.kt). Run build\phoneinfo-test.exe; it prints PASS/FAIL lines.

#include <cstdio>
#include <string>
#include <vector>

#include "PhoneInfo.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    failures += !ok;
}

// The same bytes PhoneInfoSei.nal() produces.
std::vector<uint8_t> sei(bool hevc, const std::string& text) {
    std::vector<uint8_t> rbsp = {5, static_cast<uint8_t>(16 + text.size())};
    const std::string uuid = "StreamLens.phone";
    rbsp.insert(rbsp.end(), uuid.begin(), uuid.end());
    rbsp.insert(rbsp.end(), text.begin(), text.end());
    rbsp.push_back(0x80);
    std::vector<uint8_t> nal = {0, 0, 0, 1};
    if (hevc) nal.insert(nal.end(), {0x4E, 0x01});
    else nal.push_back(0x06);
    nal.insert(nal.end(), rbsp.begin(), rbsp.end());
    return nal;
}

std::vector<uint8_t> join(std::initializer_list<std::vector<uint8_t>> parts) {
    std::vector<uint8_t> out;
    for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}

}  // namespace

int main() {
    const std::vector<uint8_t> hevcAud = {0, 0, 0, 1, 0x46, 0x01, 0x50};
    const std::vector<uint8_t> hevcSlice = {0, 0, 0, 1, 0x02, 0x01, 0xAF, 0x12, 0x34};
    const std::vector<uint8_t> h264Aud = {0, 0, 0, 1, 0x09, 0xF0};
    const std::vector<uint8_t> h264Slice = {0, 0, 0, 1, 0x41, 0x9A, 0x12, 0x34};
    PhoneInfo info;

    auto frame = join({hevcAud, sei(true, "battery=57;charging=1"), hevcSlice});
    check(findPhoneInfo(frame.data(), frame.size(), true, info) && info.battery == 57 && info.charging,
          "HEVC frame: 57%, charging");

    frame = join({h264Aud, sei(false, "battery=8;charging=0"), h264Slice});
    check(findPhoneInfo(frame.data(), frame.size(), false, info) && info.battery == 8 && !info.charging,
          "H.264 frame: 8%, not charging");

    frame = join({h264Aud, sei(false, "battery=100;charging=0;future=1"), h264Slice});
    check(findPhoneInfo(frame.data(), frame.size(), false, info) && info.battery == 100,
          "unknown extra fields are ignored");

    frame = join({hevcAud, sei(true, "battery=57;charging=0;ip=192.168.1.23;ctl=9711;key=0a1b2c3d4e5f6071"), hevcSlice});
    check(findPhoneInfo(frame.data(), frame.size(), true, info) && info.battery == 57 && info.ip == "192.168.1.23" &&
              info.controlPort == 9711 && info.controlKey == "0a1b2c3d4e5f6071",
          "camera remote control address and key");

    frame = join({hevcAud, sei(true, "battery=57;charging=0;ip=192.168.1.23;ctl=9711"), hevcSlice});
    check(findPhoneInfo(frame.data(), frame.size(), true, info) && info.controlPort == 0 && info.ip.empty(),
          "no remote control without a key");

    frame = join({hevcAud, sei(true, "battery=57;charging=0;ip=evil.example;ctl=9711;key=0a1b"), hevcSlice});
    check(findPhoneInfo(frame.data(), frame.size(), true, info) && info.controlPort == 0,
          "only a plain address is accepted");

    frame = join({hevcAud, hevcSlice});
    check(!findPhoneInfo(frame.data(), frame.size(), true, info), "frame without the message");

    // Someone else's user data (another UUID) is not ours.
    auto other = sei(true, "battery=50;charging=0");
    other[8] = 'X';
    frame = join({hevcAud, other, hevcSlice});
    check(!findPhoneInfo(frame.data(), frame.size(), true, info), "other SEI user data is ignored");

    frame = join({hevcAud, sei(true, "battery=250;charging=0"), hevcSlice});
    check(!findPhoneInfo(frame.data(), frame.size(), true, info), "impossible battery value is rejected");

    // Cut off half way: must not read past the end.
    frame = join({hevcAud, sei(true, "battery=57;charging=1")});
    frame.resize(frame.size() - 12);
    check(!findPhoneInfo(frame.data(), frame.size(), true, info), "truncated message is ignored safely");

    std::printf(failures ? "%d FAILED\n" : "ALL PASSED\n", failures);
    return failures ? 1 : 0;
}
