package com.horeyeus.udpchat

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import java.io.File
import java.io.OutputStream

/**
 * Runs this phone's node of the serverless Driftline mesh (libdriftlinenode.so, the Go
 * driftline-node) as a foreground service, so friends can reach the phone while the app is in the
 * background. The node serves the chat app on a local goudp:// address that MainActivity opens.
 */
class MeshService : Service() {
    companion object {
        const val EXTRA_NAME = "name"
        const val ACTION_STOP = "com.horeyeus.udpchat.MESH_STOP"
        @Volatile var url: String? = null
            private set
        @Volatile var status: String = ""
            private set
        /** Called on the node's reader thread when its local address is known or it stops. */
        @Volatile var listener: ((String?) -> Unit)? = null
    }

    private var process: Process? = null
    private var stdin: OutputStream? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            stopSelf()
            return START_NOT_STICKY
        }
        startInForeground("Starting...")
        if (process == null) launch(intent?.getStringExtra(EXTRA_NAME) ?: "")
        return START_STICKY
    }

    private fun notification(text: String): Notification {
        val nm = getSystemService(NotificationManager::class.java)
        if (Build.VERSION.SDK_INT >= 26 && nm.getNotificationChannel("mesh") == null) {
            nm.createNotificationChannel(NotificationChannel("mesh", "Driftline mesh", NotificationManager.IMPORTANCE_LOW))
        }
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        val stop = PendingIntent.getService(this, 1, Intent(this, MeshService::class.java).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE)
        return Notification.Builder(this, "mesh")
            .setSmallIcon(R.drawable.ic_launcher_foreground)
            .setContentTitle("Driftline is on the mesh")
            .setContentText(text)
            .setOngoing(true)
            .setContentIntent(open)
            .addAction(Notification.Action.Builder(null, "Stop", stop).build())
            .build()
    }

    private fun startInForeground(text: String) {
        val n = notification(text)
        if (Build.VERSION.SDK_INT >= 34) {
            startForeground(7, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_REMOTE_MESSAGING)
        } else {
            startForeground(7, n)
        }
    }

    private fun launch(name: String) {
        val bin = File(applicationInfo.nativeLibraryDir, "libdriftlinenode.so")
        val state = File(filesDir, "mesh").apply { mkdirs() }
        val client = File(filesDir, "udp").apply { mkdirs() }
        val app = File(filesDir, "app.wasm")
        assets.open("app.wasm").use { input -> app.outputStream().use { input.copyTo(it) } }
        val p = try {
            ProcessBuilder(bin.path, "-state", state.path, "-client-state", client.path, "-name", name, "-app", app.path)
                .redirectErrorStream(false).start()
        } catch (e: Exception) {
            listener?.invoke(null)
            stopSelf()
            return
        }
        process = p
        stdin = p.outputStream
        Thread({
            p.inputStream.bufferedReader().forEachLine { line ->
                val (k, v) = line.split(' ', limit = 2).let { it[0] to it.getOrElse(1) { "" } }
                when (k) {
                    "URL" -> { url = v; listener?.invoke(v) }
                    "STATE" -> {
                        val parts = v.split(' ')
                        status = when (parts.getOrNull(0)) {
                            "direct" -> "Reachable directly"
                            "relayed" -> "Reachable through a peer relay"
                            else -> "Looking for peers"
                        } + " · " + (parts.getOrNull(1) ?: "0") + " peers"
                        getSystemService(NotificationManager::class.java).notify(7, notification(status))
                    }
                }
            }
            url = null
            listener?.invoke(null)
        }, "driftline-node").start()
        Thread({ p.errorStream.bufferedReader().forEachLine { } }, "driftline-node-log").start()
    }

    override fun onDestroy() {
        try { stdin?.close() } catch (_: Exception) {}  // the node stops when stdin closes
        process?.let { p -> Thread { Thread.sleep(500); p.destroy() }.start() }
        process = null
        url = null
        super.onDestroy()
    }
}
