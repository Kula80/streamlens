package com.streamlens.app.mux

import java.io.ByteArrayOutputStream

/**
 * Phone status (battery) carried inside the video as an SEI "user data unregistered" message.
 *
 * Decoders, OBS and other players skip it; StreamLens for Windows reads it and shows the phone's battery,
 * so whoever runs the stream sees it running low even when they're away from the phone. Travelling with the
 * video means it needs no extra port and follows every reconnect. Payload text: "battery=57;charging=1", plus
 * "ip=…;ctl=…;key=…" for the camera remote control (see net/RemoteControl.kt).
 */
object PhoneInfoSei {

    /** Marks StreamLens messages among other user data. Must match kPhoneInfoUuid in windows/receiver/PhoneInfo.cpp. */
    val UUID: ByteArray = "StreamLens.phone".toByteArray(Charsets.US_ASCII)

    fun text(batteryPercent: Int, charging: Boolean, extra: String = "") =
        "battery=${batteryPercent.coerceIn(0, 100)};charging=${if (charging) 1 else 0}" +
            if (extra.isEmpty()) "" else ";$extra"

    /** One complete Annex-B SEI NAL unit, ready to sit in an access unit before the first slice. */
    fun nal(hevc: Boolean, text: String): ByteArray {
        val payload = UUID + text.toByteArray(Charsets.US_ASCII)
        val rbsp = ByteArrayOutputStream()
        rbsp.write(5) // payload type: user data unregistered
        var size = payload.size
        while (size >= 255) {
            rbsp.write(255)
            size -= 255
        }
        rbsp.write(size)
        rbsp.write(payload)
        rbsp.write(0x80) // rbsp trailing bits
        // HEVC: prefix SEI (type 39), layer 0, temporal id 1. H.264: SEI (type 6).
        val header = if (hevc) byteArrayOf(0x4E, 0x01) else byteArrayOf(0x06)
        return byteArrayOf(0, 0, 0, 1) + header + escape(rbsp.toByteArray())
    }

    /** Emulation prevention: inside a NAL unit, 00 00 followed by 00..03 gets a 03 in between. */
    internal fun escape(rbsp: ByteArray): ByteArray {
        val out = ByteArrayOutputStream(rbsp.size + 8)
        var zeros = 0
        for (b in rbsp) {
            val v = b.toInt() and 0xFF
            if (zeros >= 2 && v <= 3) {
                out.write(3)
                zeros = 0
            }
            out.write(v)
            zeros = if (v == 0) zeros + 1 else 0
        }
        return out.toByteArray()
    }
}
