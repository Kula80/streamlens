package com.streamlens.app.net

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.io.BufferedReader
import java.io.InputStreamReader
import java.net.Socket
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit

class RemoteControlTest {

    @Test
    fun parsesCommandAndValue() {
        assertEquals("zoom" to "2.5", RemoteControl.parse("zoom 2.5\n"))
        assertEquals("lock" to "", RemoteControl.parse("lock"))
        assertEquals("focus" to "auto", RemoteControl.parse("  focus   auto "))
    }

    @Test
    fun onlyTheRightKeyCanControlTheCamera() {
        val received = LinkedBlockingQueue<String>()
        val remote = RemoteControl { received.add(it) }
        remote.start()
        remote.publish("zoom=1.000;locked=0")
        try {
            // Wrong key: the phone hangs up and ignores the command.
            Socket("127.0.0.1", remote.port).use { s ->
                s.getOutputStream().write("hello wrong\nlock\n".toByteArray())
                assertEquals(-1, s.getInputStream().read())
            }
            assertNull(received.poll(200, TimeUnit.MILLISECONDS))

            // Right key: the computer gets the current settings, and commands reach the phone.
            Socket("127.0.0.1", remote.port).use { s ->
                s.getOutputStream().write("hello ${remote.key}\nzoom 3\n".toByteArray())
                val reader = BufferedReader(InputStreamReader(s.getInputStream()))
                assertEquals("state zoom=1.000;locked=0", reader.readLine())
                assertEquals("zoom 3", received.poll(2, TimeUnit.SECONDS))
                remote.publish("zoom=3.000;locked=0")
                assertEquals("state zoom=3.000;locked=0", reader.readLine())
            }
        } finally {
            remote.stop()
        }
    }
}
