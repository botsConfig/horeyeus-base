package com.horeyeus.udpchat

import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong

// The horeyeus-udp helper (Go, shipped as lib/<abi>/libhoreyeusudp.so so Android installs it executable)
// for one goudp:// address. stdout lines go to onLine on a reader thread, then onExit once; stdin lines
// are written by a writer thread. stop() closes stdin so the helper stores what is queued, and kills it
// after 3 s.
class HelperSession(
    binary: File,
    url: String,
    stateDir: File,
    dialAddress: String?,
    relayAddress: String?,  // ip:port of the HorEYEuS relay, null to connect directly
    private val onLine: (String) -> Unit,
    private val onExit: () -> Unit,
) {
    private val process: Process
    private val queue = LinkedBlockingQueue<String>()
    private val queuedBytes = AtomicLong(0)
    @Volatile private var closing = false

    init {
        val pb = ProcessBuilder(binary.absolutePath, url, stateDir.absolutePath)
            .redirectError(ProcessBuilder.Redirect.to(File("/dev/null")))
        if (dialAddress != null) pb.environment()["HOREYEUS_UDP_DIAL"] = dialAddress
        // The helper cannot look up names here (Go without cgo), so the app gives it the relay itself.
        pb.environment()["HOREYEUS_UDP_RELAY"] = relayAddress ?: "off"
        process = pb.start()  // IOException: the caller reports it
        Thread({ readLoop() }, "goudp-read").apply { isDaemon = true }.start()
        Thread({ writeLoop() }, "goudp-write").apply { isDaemon = true }.start()
    }

    fun queued(): Long = queuedBytes.get()

    fun write(line: String) {
        if (closing) return
        queuedBytes.addAndGet(line.length.toLong())
        queue.put(line)
    }

    fun stop() {
        if (closing) return
        closing = true
        queue.put(EOF)  // after what is queued: the helper still gets it
        Thread({
            try {
                if (!process.waitFor(3, TimeUnit.SECONDS)) process.destroyForcibly()
            } catch (_: InterruptedException) {
                process.destroyForcibly()
            }
        }, "goudp-stop").apply { isDaemon = true }.start()
    }

    private fun readLoop() {
        val input = process.inputStream
        val line = ByteArrayOutputStream(64 * 1024)
        val buf = ByteArray(64 * 1024)
        try {
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                var start = 0
                for (i in 0 until n) {
                    if (buf[i] != '\n'.code.toByte()) continue
                    line.write(buf, start, i - start)
                    onLine(line.toString(Charsets.UTF_8.name()))
                    line.reset()
                    start = i + 1
                }
                line.write(buf, start, n - start)
                if (line.size() > GoUdp.MAX_LINE) {
                    onLine("ERR The goudp helper sent a line that is too long.")
                    process.destroyForcibly()
                    break
                }
            }
        } catch (_: IOException) {
        }
        closing = true
        queue.put(EOF)
        onExit()
    }

    private fun writeLoop() {
        val out = process.outputStream
        try {
            while (true) {
                val line = queue.take()
                if (line === EOF) break
                out.write(line.toByteArray(Charsets.UTF_8))
                out.flush()
                queuedBytes.addAndGet(-line.length.toLong())
            }
        } catch (_: IOException) {
        } catch (_: InterruptedException) {
        }
        try { out.close() } catch (_: IOException) {}
    }

    private companion object {
        val EOF = String(charArrayOf('\u0000'))  // compared by identity
    }
}
