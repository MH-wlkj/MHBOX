package com.proxy778.proxy_778

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Intent
import android.content.pm.ServiceInfo
import android.net.VpnService
import android.os.Build
import android.os.ParcelFileDescriptor
import hev.htproxy.TProxyService
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

/**
 * MHBOX Android VPN 服务：
 * 1. 启动内置 sing-box (lib_singbox.so) 监听本地 mixed 端口；
 * 2. 建立 Android VpnService 虚拟网卡（排除 MHBOX 自身防环路）；
 * 3. 通过 hev-socks5-tunnel (TProxyService) 将 TUN 流量高速转发至 sing-box。
 */
class MhboxVpnService : VpnService() {

    companion object {
        const val ACTION_START = "com.proxy778.proxy_778.action.START"
        const val ACTION_STOP = "com.proxy778.proxy_778.action.STOP"

        const val EXTRA_CONFIG_JSON = "config_json"
        const val EXTRA_MIXED_PORT = "mixed_port"
        const val EXTRA_NODE_NAME = "node_name"
        const val EXTRA_ROUTING_LABEL = "routing_label"
        const val EXTRA_SESSION_ID = "session_id"

        private const val CHANNEL_ID = "mhbox_vpn"
        private const val NOTIFICATION_ID = 1001
        private const val MAX_LOG_BYTES = 1024L * 1024L

        private val activeFlag = AtomicBoolean(false)
        private val startingFlag = AtomicBoolean(false)
        private val userStoppedFlag = AtomicBoolean(false)
        private val currentSessionId = AtomicLong(0L)

        @Volatile
        private var activeSingBoxProcess: Process? = null

        @Volatile
        var lastError: String? = null
            private set

        private fun safeTProxyIsRunning(): Boolean {
            return try {
                TProxyService.TProxyIsRunning()
            } catch (_: Throwable) {
                false
            }
        }

        private fun safeTProxyStats(): LongArray {
            return try {
                if (!safeTProxyIsRunning()) {
                    longArrayOf(0L, 0L, 0L, 0L)
                } else {
                    TProxyService.TProxyGetStats() ?: longArrayOf(0L, 0L, 0L, 0L)
                }
            } catch (_: Throwable) {
                longArrayOf(0L, 0L, 0L, 0L)
            }
        }

        val isRunning: Boolean
            get() = activeFlag.get() &&
                (activeSingBoxProcess?.isAlive == true) &&
                safeTProxyIsRunning()

        /**
         * 返回 VPN 运行状态快照供 Flutter 侧轮询判定，避免旧会话状态误判。
         */
        fun getStatusMap(): Map<String, Any?> {
            val stats = safeTProxyStats()
            val txBytes = if (stats.size > 1) stats[1] else 0L
            val rxBytes = if (stats.size > 3) stats[3] else 0L
            return mapOf(
                "running" to isRunning,
                "starting" to startingFlag.get(),
                "sessionId" to currentSessionId.get(),
                "userStopped" to userStoppedFlag.get(),
                "lastError" to lastError,
                "txBytes" to txBytes,
                "rxBytes" to rxBytes
            )
        }
    }

    private val executor = Executors.newSingleThreadExecutor()
    private val cleanupLock = Any()
    private var vpnInterface: ParcelFileDescriptor? = null
    private var singBoxProcess: Process? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_STOP -> {
                userStoppedFlag.set(true)
                startingFlag.set(false)
                executor.execute {
                    stopVpnInternal(userInitiated = true)
                }
                return START_NOT_STICKY
            }
            ACTION_START -> {
                val configJson = intent.getStringExtra(EXTRA_CONFIG_JSON) ?: ""
                val mixedPort = intent.getIntExtra(EXTRA_MIXED_PORT, 17780)
                val nodeName = intent.getStringExtra(EXTRA_NODE_NAME) ?: "已连接"
                val routingLabel = intent.getStringExtra(EXTRA_ROUTING_LABEL) ?: "配置"
                val sessionId = intent.getLongExtra(
                    EXTRA_SESSION_ID,
                    System.currentTimeMillis()
                )
                startingFlag.set(true)
                userStoppedFlag.set(false)
                lastError = null
                startForegroundCompat(nodeName, routingLabel)
                executor.execute {
                    startVpnInternal(
                        configJson = configJson,
                        mixedPort = mixedPort,
                        nodeName = nodeName,
                        routingLabel = routingLabel,
                        sessionId = sessionId
                    )
                }
                return START_STICKY
            }
        }
        return START_NOT_STICKY
    }

    private fun startForegroundCompat(nodeName: String, routingLabel: String) {
        val manager = getSystemService(NotificationManager::class.java)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val channel = NotificationChannel(
                CHANNEL_ID,
                "MHBOX VPN",
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = "MHBOX 代理服务运行状态"
            }
            manager?.createNotificationChannel(channel)
        }

        val openIntent = PendingIntent.getActivity(
            this,
            0,
            Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        )
        val stopIntent = PendingIntent.getService(
            this,
            1,
            Intent(this, MhboxVpnService::class.java).apply { action = ACTION_STOP },
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        )

        val builder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Notification.Builder(this, CHANNEL_ID)
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(this)
        }

        val notification = builder
            .setContentTitle("MHBOX · $routingLabel")
            .setContentText(nodeName)
            .setSmallIcon(android.R.drawable.ic_lock_lock)
            .setContentIntent(openIntent)
            .setOngoing(true)
            .addAction(
                Notification.Action.Builder(
                    null,
                    "断开",
                    stopIntent
                ).build()
            )
            .build()

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            startForeground(
                NOTIFICATION_ID,
                notification,
                ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE
            )
        } else {
            startForeground(NOTIFICATION_ID, notification)
        }
    }

    private fun rotateLogIfNeeded(file: File) {
        try {
            if (file.exists() && file.length() > MAX_LOG_BYTES) {
                file.writeText("", Charsets.UTF_8)
            }
        } catch (_: Throwable) {
        }
    }

    private fun readTail(file: File, fallback: String): String {
        return try {
            if (!file.exists()) return fallback
            val lines = file.readLines(Charsets.UTF_8)
                .map { it.trim() }
                .filter { it.isNotEmpty() }
                .takeLast(4)
            if (lines.isEmpty()) fallback else lines.joinToString(" | ")
        } catch (_: Throwable) {
            fallback
        }
    }

    private fun startVpnInternal(
        configJson: String,
        mixedPort: Int,
        nodeName: String,
        routingLabel: String,
        sessionId: Long
    ) {
        // 如果队列执行前已收到主动停止指令，直接放弃本次启动
        if (userStoppedFlag.get()) {
            startingFlag.set(false)
            return
        }

        // 重启前先干净停止旧实例，确保端口和 TUN 完全释放
        cleanupResources()
        activeFlag.set(false)
        lastError = null

        try {
            val binaryPath = "${applicationInfo.nativeLibraryDir}/lib_singbox.so"
            val binaryFile = File(binaryPath)
            if (!binaryFile.exists()) {
                throw IllegalStateException("未找到内置 sing-box 二进制文件")
            }

            // 写入运行配置并轮转日志
            val configFile = File(filesDir, "config.json")
            configFile.writeText(configJson, Charsets.UTF_8)

            val logFile = File(filesDir, "sing-box.log")
            rotateLogIfNeeded(logFile)

            val tproxyLogFile = File(filesDir, "tproxy.log")
            rotateLogIfNeeded(tproxyLogFile)

            // 1. 启动 sing-box 内核进程（直接追加写日志文件，避免管道写满死锁并保留启动期 FATAL）
            val pb = ProcessBuilder(binaryPath, "run", "-c", configFile.absolutePath)
                .directory(filesDir)
                .redirectErrorStream(true)
                .redirectOutput(ProcessBuilder.Redirect.appendTo(logFile))
            pb.environment()["GOMEMLIMIT"] = "32MiB"
            pb.environment()["GOGC"] = "30"
            val proc = pb.start()
            synchronized(cleanupLock) {
                singBoxProcess = proc
                activeSingBoxProcess = proc
            }

            Thread.sleep(350)
            if (!proc.isAlive) {
                val tailErr = readTail(logFile, "exitCode=${proc.exitValue()}")
                throw IllegalStateException("sing-box 启动失败: $tailErr")
            }

            // 2. 建立 Android VPN 虚拟网卡（仅接管 IPv4，避免无 IPv6 出口环境下国内 App 报 network is unreachable）
            val builder = Builder()
                .setSession("MHBOX")
                .setMtu(8500)
                .addAddress("10.10.14.1", 30)
                .addRoute("0.0.0.0", 0)
                .addDnsServer("8.8.8.8")
                .addDnsServer("223.5.5.5")
                .setBlocking(false)

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                builder.setMetered(false)
            }

            try {
                builder.addDisallowedApplication(packageName)
            } catch (_: Exception) {
                // 忽略异常
            }

            val pfd = builder.establish()
                ?: throw IllegalStateException("无法创建 VPN 虚拟网卡（可能未授权）")
            synchronized(cleanupLock) {
                vpnInterface = pfd
            }

            // 3. 写入 hev-socks5-tunnel v2.21+ 官方有效字段配置
            val tproxyYaml = """
                tunnel:
                  name: tun0
                  mtu: 8500
                  multi-queue: false
                  ipv4: 10.10.14.1
                socks5:
                  port: $mixedPort
                  address: 127.0.0.1
                  udp: 'udp'
                misc:
                  task-stack-size: 86016
                  tcp-buffer-size: 65536
                  connect-timeout: 5000
                  tcp-read-write-timeout: 300000
                  udp-read-write-timeout: 60000
                  log-file: '${tproxyLogFile.absolutePath}'
                  log-level: warn
            """.trimIndent()
            val yamlFile = File(filesDir, "tproxy.yml")
            yamlFile.writeText(tproxyYaml, Charsets.UTF_8)

            // TProxyStartService 为非阻塞调用：内部创建 pthread 后立即返回 boolean
            val started = TProxyService.TProxyStartService(yamlFile.absolutePath, pfd.fd)
            if (!started) {
                val tpErr = readTail(tproxyLogFile, "hev-socks5-tunnel 启动失败")
                throw IllegalStateException("隧道服务启动失败: $tpErr")
            }

            Thread.sleep(200)
            if (!safeTProxyIsRunning()) {
                val tpErr = readTail(tproxyLogFile, "hev-socks5-tunnel 意外退出")
                throw IllegalStateException("隧道服务异常退出: $tpErr")
            }
            if (!proc.isAlive) {
                val sbErr = readTail(logFile, "sing-box 意外退出")
                throw IllegalStateException("sing-box 意外退出: $sbErr")
            }

            currentSessionId.set(sessionId)
            activeFlag.set(true)
            startingFlag.set(false)
            startForegroundCompat(nodeName, routingLabel)
        } catch (t: Throwable) {
            lastError = t.message ?: "VPN 启动失败"
            activeFlag.set(false)
            startingFlag.set(false)
            cleanupResources()
            stopForegroundCompat()
            stopSelf()
        }
    }

    private fun stopVpnInternal(userInitiated: Boolean) {
        if (userInitiated) {
            userStoppedFlag.set(true)
        }
        activeFlag.set(false)
        startingFlag.set(false)
        cleanupResources()
        stopForegroundCompat()
        stopSelf()
    }

    private fun stopForegroundCompat() {
        try {
            stopForeground(STOP_FOREGROUND_REMOVE)
        } catch (_: Throwable) {
        }
    }

    private fun cleanupResources() {
        synchronized(cleanupLock) {
            // 严格按顺序停止：TProxy -> TUN fd -> sing-box 进程
            try {
                if (safeTProxyIsRunning()) {
                    TProxyService.TProxyStopService()
                    val deadline = System.currentTimeMillis() + 500L
                    while (safeTProxyIsRunning() && System.currentTimeMillis() < deadline) {
                        Thread.sleep(25)
                    }
                }
            } catch (_: Throwable) {
            }

            try {
                vpnInterface?.close()
            } catch (_: Throwable) {
            }
            vpnInterface = null

            val proc = singBoxProcess
            if (proc != null) {
                try {
                    proc.destroy()
                    if (!proc.waitFor(600, TimeUnit.MILLISECONDS)) {
                        proc.destroyForcibly()
                        proc.waitFor(400, TimeUnit.MILLISECONDS)
                    }
                } catch (_: Throwable) {
                }
            }
            singBoxProcess = null
            activeSingBoxProcess = null
        }
    }

    override fun onRevoke() {
        userStoppedFlag.set(false)
        startingFlag.set(false)
        lastError = "VPN 连接已被系统或其他应用断开"
        executor.execute {
            stopVpnInternal(userInitiated = false)
        }
        super.onRevoke()
    }

    override fun onDestroy() {
        activeFlag.set(false)
        startingFlag.set(false)
        cleanupResources()
        executor.shutdown()
        super.onDestroy()
    }
}
