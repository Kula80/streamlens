package com.streamlens.app.mux

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Test

class PhoneInfoSeiTest {

    @Test
    fun textIsClampedAndSimple() {
        assertEquals("battery=57;charging=1", PhoneInfoSei.text(57, true))
        assertEquals("battery=100;charging=0", PhoneInfoSei.text(140, false))
    }

    @Test
    fun remoteControlAddressFollowsBattery() {
        assertEquals(
            "battery=57;charging=0;ip=192.168.1.5;ctl=9711;key=ab12",
            PhoneInfoSei.text(57, false, "ip=192.168.1.5;ctl=9711;key=ab12"),
        )
    }

    @Test
    fun hevcAndH264HeadersAndPayload() {
        val text = PhoneInfoSei.text(9, false)
        for ((hevc, header) in listOf(true to byteArrayOf(0x4E, 0x01), false to byteArrayOf(0x06))) {
            val nal = PhoneInfoSei.nal(hevc, text)
            assertArrayEquals(byteArrayOf(0, 0, 0, 1) + header, nal.copyOf(4 + header.size))
            val body = nal.copyOfRange(4 + header.size, nal.size)
            assertEquals(5, body[0].toInt()) // user data unregistered
            assertEquals(16 + text.length, body[1].toInt())
            assertArrayEquals(PhoneInfoSei.UUID, body.copyOfRange(2, 18))
            assertEquals(text, String(body, 18, text.length, Charsets.US_ASCII))
            assertEquals(0x80, body.last().toInt() and 0xFF)
        }
    }

    @Test
    fun emulationPrevention() {
        assertArrayEquals(byteArrayOf(0, 0, 3, 1), PhoneInfoSei.escape(byteArrayOf(0, 0, 1)))
        assertArrayEquals(byteArrayOf(0, 0, 3, 0, 0, 3, 3), PhoneInfoSei.escape(byteArrayOf(0, 0, 0, 0, 3)))
        assertArrayEquals(byteArrayOf(0, 0, 4), PhoneInfoSei.escape(byteArrayOf(0, 0, 4)))
    }
}
