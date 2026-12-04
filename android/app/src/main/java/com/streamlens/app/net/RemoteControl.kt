package com.streamlens.app.net

import java.io.BufferedReader
import java.io.InputStreamReader
import java.io.OutputStream
import java.net.InetSocketAddress
import java.net.ServerSocket
import java.net.Socket
import java.security.SecureRandom
import java.util.concurrent.Executors
import kotlin.concurrent.thread

/**
 * Lets StreamLens for Windows change the camera (zoom, brightness, locks) from the control room.
 *
 * The phone listens on a TCP port and announces "ctl=<port>;key=<key>" plus its address inside the video
 * (see PhoneInfoSei), so only the computer receiving the video can find it and knows the key. The
 * computer connects out to the phone, so Windows Firewall needs no new rule.
 *
 * Line protocol, one message per line:
 * - computer → phone: "hello <key>" first, then commands such as "zoom 2.5" or "lock".
 * - phone → computer: "state <key=value;...>" on connect and after every change.
 */
class RemoteControl(private val onCommand: (String) -> Unit) {

    companion object {
        const val PREFERRED_PORT = 9711

        /** Splits "zoom 2.5" into ("zoom", "2.5"). */
        fun parse(line: String): Pair<String, String> {
            val t = line.trim()
            val space = t.indexOf(' ')
            return if (space < 0) t to "" else t.substring(0, space) to t.substring(space + 1).trim()
        }
    }

    val key: String = ByteArray(8).also { SecureRandom().nextBytes(it) }.joinToString("") { "%02x".format(it) }

    @Volatile
    var port = 0
        private set

    private val writer = Executors.newSingleThreadExecutor()
    @Volatile private var server: ServerSocket? = null
    @Volatile private var client: Socket? = null
    @Volatile private var out: OutputStream? = null
    @Volatile private var lastState = ""

    fun start() {
        if (server != null) return
        val s = ServerSocket()
        s.reuseAddress = true
        runCatching { s.bind(InetSocketAddress(PREFERRED_PORT)) }.onFailure { s.bind(InetSocketAddress(0)) }
        server = s
        port = s.localPort
        thread(name = "remote-control", isDaemon = true) {
            while (!s.isClosed) {
                val c = runCatching { s.accept() }.getOrNull() ?: break
                thread(name = "remote-client", isDaemon = true) { serve(c) }
            }
        }
    }

    private fun serve(c: Socket) {
        try {
            c.tcpNoDelay = true
            c.soTimeout = 10_000
            val reader = BufferedReader(InputStreamReader(c.getInputStream(), Charsets.UTF_8))
            if (reader.readLine()?.trim() != "hello $key") return c.close()
            c.soTimeout = 0
            // One control room at a time: a new connection replaces the old one.
            client?.let { runCatching { it.close() } }
            client = c
            out = c.getOutputStream()
            publish(lastState)
            while (true) {
                val line = reader.readLine() ?: break
                if (line.isNotBlank()) onCommand(line)
            }
        } catch (_: Exception) {
            // The computer went away or the phone stopped; it reconnects by itself.
        } finally {
            runCatching { c.close() }
            if (client === c) {
                client = null
                out = null
            }
        }
    }

    /** Sends the camera's current settings to the computer, if one is connected. */
    fun publish(state: String) {
        lastState = state
        if (state.isEmpty()) return
        writer.execute {
            val o = out ?: return@execute
            runCatching { o.write("state $state\n".toByteArray(Charsets.UTF_8)); o.flush() }
        }
    }

    fun stop() {
        runCatching { server?.close() }
        runCatching { client?.close() }
        server = null
        client = null
        writer.shutdownNow()
    }
}
