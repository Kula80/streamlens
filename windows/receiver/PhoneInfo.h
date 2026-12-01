#pragma once

#include <cstddef>
#include <cstdint>

// The phone's status, which the StreamLens phone app sends inside the video about once a second (an SEI
// "user data unregistered" message that decoders and OBS ignore; see android/.../mux/PhoneInfoSei.kt).
struct PhoneInfo {
    int battery = -1;  // percent, or -1 if not known
    bool charging = false;
};

// Looks for that message in one encoded video packet (Annex B). False if the packet doesn't carry one.
bool findPhoneInfo(const uint8_t* data, size_t size, bool hevc, PhoneInfo& out);
