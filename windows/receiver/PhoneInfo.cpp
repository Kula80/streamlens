#include "PhoneInfo.h"

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

// Must match PhoneInfoSei.UUID in the phone app.
constexpr char kPhoneInfoUuid[16] = {'S', 't', 'r', 'e', 'a', 'm', 'L', 'e', 'n', 's', '.', 'p', 'h', 'o', 'n', 'e'};

// Undoes emulation prevention (00 00 03 → 00 00).
std::vector<uint8_t> unescape(const uint8_t* p, size_t n) {
    std::vector<uint8_t> out;
    out.reserve(n);
    int zeros = 0;
    for (size_t i = 0; i < n; i++) {
        if (zeros >= 2 && p[i] == 3) {
            zeros = 0;
            continue;
        }
        out.push_back(p[i]);
        zeros = p[i] == 0 ? zeros + 1 : 0;
    }
    return out;
}

// "battery=57;charging=1" → info. Unknown keys are ignored, so the phone can add more later.
bool parse(const std::string& text, PhoneInfo& out) {
    PhoneInfo info;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(';', start);
        if (end == std::string::npos) end = text.size();
        const std::string item = text.substr(start, end - start);
        const size_t eq = item.find('=');
        if (eq != std::string::npos) {
            const std::string key = item.substr(0, eq), value = item.substr(eq + 1);
            if (key == "battery") info.battery = std::atoi(value.c_str());
            else if (key == "charging") info.charging = value == "1";
            else if (key == "ip" && value.size() <= 15 && value.find_first_not_of("0123456789.") == std::string::npos)
                info.ip = value;
            else if (key == "ctl") info.controlPort = std::atoi(value.c_str());
            else if (key == "key" && value.size() <= 64 &&
                     value.find_first_not_of("0123456789abcdef") == std::string::npos)
                info.controlKey = value;
        }
        start = end + 1;
    }
    if (info.battery < 0 || info.battery > 100) return false;
    if (info.ip.empty() || info.controlKey.empty() || info.controlPort <= 0 || info.controlPort > 65535) {
        info.ip.clear();
        info.controlKey.clear();
        info.controlPort = 0;
    }
    out = info;
    return true;
}

// Walks the SEI messages in one SEI NAL's payload.
bool fromSei(const std::vector<uint8_t>& rbsp, PhoneInfo& out) {
    size_t i = 0;
    while (i + 2 <= rbsp.size() && rbsp[i] != 0x80) {
        size_t type = 0, size = 0;
        while (i < rbsp.size() && rbsp[i] == 0xFF) type += rbsp[i++];
        if (i >= rbsp.size()) return false;
        type += rbsp[i++];
        while (i < rbsp.size() && rbsp[i] == 0xFF) size += rbsp[i++];
        if (i >= rbsp.size()) return false;
        size += rbsp[i++];
        if (i + size > rbsp.size()) return false;
        if (type == 5 && size >= 16 && std::memcmp(&rbsp[i], kPhoneInfoUuid, 16) == 0) {
            return parse(std::string(reinterpret_cast<const char*>(&rbsp[i + 16]), size - 16), out);
        }
        i += size;
    }
    return false;
}

}  // namespace

bool findPhoneInfo(const uint8_t* data, size_t size, bool hevc, PhoneInfo& out) {
    // Start of each NAL unit: right after a 00 00 01 start code.
    std::vector<size_t> starts;
    for (size_t i = 0; i + 3 <= size; i++) {
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1) {
            starts.push_back(i + 3);
            i += 2;
        }
    }
    const size_t headerSize = hevc ? 2 : 1;
    for (size_t n = 0; n < starts.size(); n++) {
        const size_t begin = starts[n];
        size_t end = n + 1 < starts.size() ? starts[n + 1] - 3 : size;
        while (end > begin && data[end - 1] == 0) end--;  // a 4-byte start code's leading zero
        if (end <= begin + headerSize) continue;
        const int type = hevc ? (data[begin] >> 1) & 0x3F : data[begin] & 0x1F;
        if (type != (hevc ? 39 : 6)) continue;  // prefix SEI
        if (fromSei(unescape(data + begin + headerSize, end - begin - headerSize), out)) return true;
    }
    return false;
}
