package com.proxy778.proxy_778

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.net.VpnService
import android.os.Build
import android.provider.Settings
import androidx.core.content.FileProvider
import com.google.zxing.BarcodeFormat
import com.google.zxing.BinaryBitmap
import com.google.zxing.DecodeHintType
import com.google.zxing.MultiFormatReader
import com.google.zxing.RGBLuminanceSource
import com.google.zxing.client.android.Intents
import com.google.zxing.common.GlobalHistogramBinarizer
import com.google.zxing.common.HybridBinarizer
import com.journeyapps.barcodescanner.CaptureActivity
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel
import java.io.File
import java.util.EnumMap
import java.util.concurrent.Executors
import kotlin.math.max

/**
 * MHBOX Android 主入口：暴露 mhbox/android_vpn MethodChannel（含 VPN 控制与离线扫码/相册识别）。
 */
class MainActivity : FlutterActivity() {
    companion object {
        private const val CHANNEL = "mhbox/android_vpn"
        private const val REQ_VPN_PERMISSION = 7781
        private const val REQ_CAMERA_PERMISSION = 7782
        private const val REQ_SCAN_QR = 7783
        private const val REQ_PICK_QR_IMAGE = 7784
        private const val REQ_NOTIFICATION_PERMISSION = 7785
        private const val MAX_QR_IMAGE_DIM = 1600
    }

    private val worker = Executors.newSingleThreadExecutor()
    private var pendingStartResult: MethodChannel.Result? = null
    private var pendingStartArgs: Map<String, Any?>? = null
    private var pendingQrResult: MethodChannel.Result? = null
    private var notificationPermissionRequested = false

    private fun replacePendingStartResult(next: MethodChannel.Result?) {
        val old = pendingStartResult
        pendingStartResult = next
        if (old != null) {
            try {
                old.error("CANCELLED", "新的启动请求已覆盖旧请求", null)
            } catch (_: Exception) {
            }
        }
    }

    private fun replacePendingQrResult(next: MethodChannel.Result?) {
        val old = pendingQrResult
        pendingQrResult = next
        if (old != null) {
            try {
                old.success(null)
            } catch (_: Exception) {
            }
        }
    }

    private fun requestNotificationPermissionIfNeeded() {
        if (notificationPermissionRequested) return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) !=
            PackageManager.PERMISSION_GRANTED
        ) {
            notificationPermissionRequested = true
            try {
                requestPermissions(
                    arrayOf(Manifest.permission.POST_NOTIFICATIONS),
                    REQ_NOTIFICATION_PERMISSION
                )
            } catch (_: Exception) {
            }
        }
    }

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)

        MethodChannel(flutterEngine.dartExecutor.binaryMessenger, CHANNEL)
            .setMethodCallHandler { call, result ->
                when (call.method) {
                    "getDataDir" -> result.success(filesDir.absolutePath)

                    "getCacheDir" -> result.success(cacheDir.absolutePath)

                    "getAppVersion" -> {
                        val ver = try {
                            @Suppress("DEPRECATION")
                            packageManager.getPackageInfo(packageName, 0).versionName ?: "1.1.0"
                        } catch (_: Exception) {
                            "1.1.0"
                        }
                        result.success(ver)
                    }

                    "installApk" -> {
                        val apkPath = call.argument<String>("apkPath") ?: ""
                        val status = installApk(apkPath)
                        if (status == "OK" || status == "NEED_PERMISSION") {
                            result.success(status)
                        } else {
                            result.error("INSTALL_ERROR", status, null)
                        }
                    }

                    "openExternalUrl" -> {
                        val rawUrl = (call.argument<String>("url") ?: "").trim()
                        if (!rawUrl.startsWith("http://") && !rawUrl.startsWith("https://")) {
                            result.error("INVALID_URL", "仅支持打开 http/https 链接", null)
                        } else {
                            try {
                                val intent = Intent(Intent.ACTION_VIEW, Uri.parse(rawUrl)).apply {
                                    addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                                }
                                startActivity(intent)
                                result.success(true)
                            } catch (e: Exception) {
                                result.error("OPEN_URL_ERROR", "无法打开浏览器: ${e.message}", null)
                            }
                        }
                    }

                    "ensureRuleSets" -> worker.execute {
                        try {
                            ensureRuleSets()
                            runOnUiThread { result.success(true) }
                        } catch (e: Exception) {
                            runOnUiThread {
                                result.error("RULES_ERROR", e.message, null)
                            }
                        }
                    }

                    "getCoreVersion" -> worker.execute {
                        val version = queryCoreVersion()
                        runOnUiThread { result.success(version) }
                    }

                    "checkConfig" -> {
                        val configJson = call.argument<String>("configJson") ?: ""
                        worker.execute {
                            val err = checkConfig(configJson)
                            runOnUiThread { result.success(err) }
                        }
                    }

                    "startVpn" -> {
                        requestNotificationPermissionIfNeeded()
                        val sessionId = call.argument<Number>("sessionId")?.toLong()
                            ?: System.currentTimeMillis()
                        val args = mapOf(
                            "configJson" to call.argument<String>("configJson"),
                            "mixedPort" to call.argument<Int>("mixedPort"),
                            "nodeName" to call.argument<String>("nodeName"),
                            "routingLabel" to call.argument<String>("routingLabel"),
                            "sessionId" to sessionId
                        )
                        val prepareIntent = VpnService.prepare(this)
                        if (prepareIntent != null) {
                            replacePendingStartResult(result)
                            pendingStartArgs = args
                            try {
                                @Suppress("DEPRECATION")
                                startActivityForResult(prepareIntent, REQ_VPN_PERMISSION)
                            } catch (e: Exception) {
                                val res = pendingStartResult
                                pendingStartResult = null
                                pendingStartArgs = null
                                res?.error("VPN_PREPARE_ERROR", "拉起 VPN 授权界面失败: ${e.message}", null)
                            }
                        } else {
                            try {
                                launchVpnService(args)
                                result.success(null)
                            } catch (e: Exception) {
                                result.error("VPN_START_ERROR", "启动 VPN 服务失败: ${e.message}", null)
                            }
                        }
                    }

                    "stopVpn" -> {
                        try {
                            val intent = Intent(this, MhboxVpnService::class.java).apply {
                                action = MhboxVpnService.ACTION_STOP
                            }
                            startService(intent)
                        } catch (_: Exception) {
                        }
                        result.success(null)
                    }

                    "isVpnRunning" -> result.success(MhboxVpnService.isRunning)

                    "getVpnStatus" -> result.success(MhboxVpnService.getStatusMap())

                    "getLastError" -> result.success(MhboxVpnService.lastError)

                    "scanQrCode" -> {
                        replacePendingQrResult(result)
                        if (checkSelfPermission(Manifest.permission.CAMERA) ==
                            PackageManager.PERMISSION_GRANTED
                        ) {
                            launchQrScanner()
                        } else {
                            try {
                                requestPermissions(
                                    arrayOf(Manifest.permission.CAMERA),
                                    REQ_CAMERA_PERMISSION
                                )
                            } catch (e: Exception) {
                                val res = pendingQrResult
                                pendingQrResult = null
                                res?.error("CAMERA_ERROR", "申请相机权限失败: ${e.message}", null)
                            }
                        }
                    }

                    "scanQrFromGallery" -> {
                        replacePendingQrResult(result)
                        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                            addCategory(Intent.CATEGORY_OPENABLE)
                            type = "image/*"
                        }
                        try {
                            @Suppress("DEPRECATION")
                            startActivityForResult(intent, REQ_PICK_QR_IMAGE)
                        } catch (e: Exception) {
                            val res = pendingQrResult
                            pendingQrResult = null
                            res?.error("GALLERY_ERROR", "打开相册失败: ${e.message}", null)
                        }
                    }

                    else -> result.notImplemented()
                }
            }
    }

    private fun launchQrScanner() {
        val intent = Intent(this, CaptureActivity::class.java).apply {
            action = Intents.Scan.ACTION
            putExtra(Intents.Scan.FORMATS, "QR_CODE")
            putExtra(Intents.Scan.PROMPT_MESSAGE, "将节点或订阅二维码放入框内")
            putExtra(Intents.Scan.BEEP_ENABLED, false)
            putExtra(Intents.Scan.ORIENTATION_LOCKED, true)
            putExtra(Intents.Scan.BARCODE_IMAGE_ENABLED, false)
        }
        try {
            @Suppress("DEPRECATION")
            startActivityForResult(intent, REQ_SCAN_QR)
        } catch (e: Exception) {
            val res = pendingQrResult
            pendingQrResult = null
            res?.error("SCAN_ERROR", "打开扫码界面失败: ${e.message}", null)
        }
    }

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<out String>,
        grantResults: IntArray
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == REQ_CAMERA_PERMISSION) {
            if (grantResults.isNotEmpty() &&
                grantResults[0] == PackageManager.PERMISSION_GRANTED
            ) {
                launchQrScanner()
            } else {
                val res = pendingQrResult
                pendingQrResult = null
                res?.error("CAMERA_DENIED", "未授予相机权限，无法扫码", null)
            }
        }
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        when (requestCode) {
            REQ_VPN_PERMISSION -> {
                val res = pendingStartResult
                val args = pendingStartArgs
                pendingStartResult = null
                pendingStartArgs = null
                if (resultCode == Activity.RESULT_OK && args != null) {
                    try {
                        launchVpnService(args)
                        res?.success(null)
                    } catch (e: Exception) {
                        res?.error("VPN_START_ERROR", "启动 VPN 服务失败: ${e.message}", null)
                    }
                } else {
                    res?.error("VPN_DENIED", "用户取消了 VPN 授权", null)
                }
            }

            REQ_SCAN_QR -> {
                val res = pendingQrResult
                pendingQrResult = null
                if (resultCode == Activity.RESULT_OK && data != null) {
                    val text = data.getStringExtra(Intents.Scan.RESULT)
                    res?.success(text)
                } else {
                    res?.success(null)
                }
            }

            REQ_PICK_QR_IMAGE -> {
                val res = pendingQrResult
                pendingQrResult = null
                val uri = data?.data
                if (resultCode != Activity.RESULT_OK || uri == null) {
                    res?.success(null)
                    return
                }
                worker.execute {
                    try {
                        val decoded = decodeQrFromUri(uri)
                        runOnUiThread {
                            if (decoded != null && decoded.isNotEmpty()) {
                                res?.success(decoded)
                            } else {
                                res?.error("NO_QR", "图片中未识别到有效二维码", null)
                            }
                        }
                    } catch (e: Exception) {
                        runOnUiThread {
                            res?.error("QR_DECODE_ERROR", "识别图片失败: ${e.message}", null)
                        }
                    }
                }
            }
        }
    }

    private fun decodeQrFromUri(uri: Uri): String? {
        // 先读取图片尺寸计算采样率，避免大图解码 OOM
        val boundsOpts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        contentResolver.openInputStream(uri)?.use { stream ->
            BitmapFactory.decodeStream(stream, null, boundsOpts)
        }
        var sampleSize = 1
        val maxSide = max(boundsOpts.outWidth, boundsOpts.outHeight)
        while (maxSide / sampleSize > MAX_QR_IMAGE_DIM) {
            sampleSize *= 2
        }

        val decodeOpts = BitmapFactory.Options().apply {
            inSampleSize = sampleSize
            inPreferredConfig = Bitmap.Config.ARGB_8888
        }
        val bitmap = contentResolver.openInputStream(uri)?.use { stream ->
            BitmapFactory.decodeStream(stream, null, decodeOpts)
        } ?: return null

        try {
            val width = bitmap.width
            val height = bitmap.height
            val pixels = IntArray(width * height)
            bitmap.getPixels(pixels, 0, width, 0, 0, width, height)
            val source = RGBLuminanceSource(width, height, pixels)
            val hints = EnumMap<DecodeHintType, Any>(DecodeHintType::class.java).apply {
                put(DecodeHintType.TRY_HARDER, true)
                put(DecodeHintType.POSSIBLE_FORMATS, listOf(BarcodeFormat.QR_CODE))
            }
            val reader = MultiFormatReader().apply { setHints(hints) }

            return try {
                reader.decodeWithState(BinaryBitmap(HybridBinarizer(source))).text
            } catch (_: Exception) {
                reader.reset()
                try {
                    reader.decodeWithState(BinaryBitmap(GlobalHistogramBinarizer(source))).text
                } catch (_: Exception) {
                    null
                }
            } finally {
                reader.reset()
            }
        } finally {
            bitmap.recycle()
        }
    }

    private fun launchVpnService(args: Map<String, Any?>) {
        val intent = Intent(this, MhboxVpnService::class.java).apply {
            action = MhboxVpnService.ACTION_START
            putExtra(MhboxVpnService.EXTRA_CONFIG_JSON, args["configJson"] as? String ?: "")
            putExtra(MhboxVpnService.EXTRA_MIXED_PORT, args["mixedPort"] as? Int ?: 17780)
            putExtra(MhboxVpnService.EXTRA_NODE_NAME, args["nodeName"] as? String ?: "已连接")
            putExtra(MhboxVpnService.EXTRA_ROUTING_LABEL, args["routingLabel"] as? String ?: "配置")
            putExtra(
                MhboxVpnService.EXTRA_SESSION_ID,
                (args["sessionId"] as? Long) ?: System.currentTimeMillis()
            )
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            startForegroundService(intent)
        } else {
            startService(intent)
        }
    }

    private fun installApk(apkPath: String): String {
        val apkFile = File(apkPath)
        if (!apkFile.exists() || apkFile.length() < 1024L * 1024L) {
            return "安装包文件不存在或已损坏"
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O &&
            !packageManager.canRequestPackageInstalls()
        ) {
            return try {
                val settingsIntent = Intent(
                    Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:$packageName")
                ).apply {
                    addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                }
                startActivity(settingsIntent)
                "NEED_PERMISSION"
            } catch (e: Exception) {
                "无法打开安装权限设置: ${e.message}"
            }
        }
        return try {
            val uri = FileProvider.getUriForFile(
                this,
                "$packageName.fileprovider",
                apkFile
            )
            val intent = Intent(Intent.ACTION_VIEW).apply {
                setDataAndType(uri, "application/vnd.android.package-archive")
                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            }
            startActivity(intent)
            "OK"
        } catch (e: Exception) {
            "拉起系统安装器失败: ${e.message}"
        }
    }

    private fun ensureRuleSets() {
        val rulesDir = File(filesDir, "rules")
        if (!rulesDir.exists()) {
            rulesDir.mkdirs()
        }
        val names = listOf("geosite-private.srs", "geosite-cn.srs", "geoip-cn.srs")
        for (name in names) {
            val target = File(rulesDir, name)
            if (target.exists() && target.length() > 100) continue
            assets.open("rules/$name").use { input ->
                target.outputStream().use { output ->
                    input.copyTo(output)
                }
            }
        }
    }

    private fun queryCoreVersion(): String {
        val binary = File(applicationInfo.nativeLibraryDir, "lib_singbox.so")
        if (!binary.exists()) return "未找到 sing-box 内核"
        return try {
            val proc = ProcessBuilder(binary.absolutePath, "version")
                .redirectErrorStream(true)
                .start()
            val out = proc.inputStream.bufferedReader().readText()
            proc.waitFor()
            out.lineSequence().firstOrNull { it.isNotBlank() }?.trim() ?: "unknown"
        } catch (e: Exception) {
            "获取版本失败: ${e.message}"
        }
    }

    private fun checkConfig(configJson: String): String? {
        val binary = File(applicationInfo.nativeLibraryDir, "lib_singbox.so")
        if (!binary.exists()) return "未找到内置 sing-box 内核文件"
        val checkFile = File(cacheDir, "check_config.json")
        return try {
            checkFile.writeText(configJson, Charsets.UTF_8)
            val proc = ProcessBuilder(binary.absolutePath, "check", "-c", checkFile.absolutePath)
                .redirectErrorStream(true)
                .start()
            val out = proc.inputStream.bufferedReader().readText().trim()
            val code = proc.waitFor()
            if (code == 0) null else out.ifEmpty { "配置校验失败 (code=$code)" }
        } catch (e: Exception) {
            e.message ?: "配置校验异常"
        } finally {
            checkFile.delete()
        }
    }

    override fun onDestroy() {
        worker.shutdownNow()
        super.onDestroy()
    }
}
