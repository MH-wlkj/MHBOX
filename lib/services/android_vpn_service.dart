import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'package:flutter/services.dart';

import '../models/app_settings.dart';
import 'core_service.dart';

class _VpnStatus {
  const _VpnStatus({
    required this.running,
    required this.starting,
    required this.sessionId,
    required this.userStopped,
    this.lastError,
    this.txBytes = 0,
    this.rxBytes = 0,
  });

  final bool running;
  final bool starting;
  final int sessionId;
  final bool userStopped;
  final String? lastError;
  final int txBytes;
  final int rxBytes;

  factory _VpnStatus.fromMap(Map<dynamic, dynamic>? map) {
    if (map == null) {
      return const _VpnStatus(
        running: false,
        starting: false,
        sessionId: 0,
        userStopped: false,
      );
    }
    final err = map['lastError']?.toString().trim();
    return _VpnStatus(
      running: map['running'] == true,
      starting: map['starting'] == true,
      sessionId: (map['sessionId'] as num?)?.toInt() ?? 0,
      userStopped: map['userStopped'] == true,
      lastError: (err != null && err.isNotEmpty) ? err : null,
      txBytes: (map['txBytes'] as num?)?.toInt() ?? 0,
      rxBytes: (map['rxBytes'] as num?)?.toInt() ?? 0,
    );
  }
}

/// Android 平台代理内核实现：通过 MethodChannel 驱动 Kotlin MhboxVpnService
/// （内置 sing-box + hev-socks5-tunnel）。
class AndroidSingBoxService implements CoreService {
  static const MethodChannel _channel = MethodChannel('mhbox/android_vpn');
  static String? _cachedDataDir;

  /// 在系统默认浏览器中打开外部链接（仅支持 http/https）。
  static Future<bool> openExternalUrl(String url) async {
    final trimmed = url.trim();
    if (!trimmed.startsWith('http://') && !trimmed.startsWith('https://')) {
      return false;
    }
    if (Platform.isAndroid) {
      try {
        final ok = await _channel.invokeMethod<bool>(
          'openExternalUrl',
          {'url': trimmed},
        );
        return ok == true;
      } catch (_) {
        return false;
      }
    }
    if (Platform.isWindows) {
      try {
        await Process.run('cmd', ['/c', 'start', '', trimmed]);
        return true;
      } catch (_) {
        return false;
      }
    }
    return false;
  }

  final StreamController<String> _logController =
      StreamController<String>.broadcast();
  final StreamController<String> _unexpectedExitController =
      StreamController<String>.broadcast();

  Timer? _monitorTimer;
  int _logReadOffset = 0;
  int _sessionCounter = 0;
  bool _running = false;
  bool _stopping = false;
  bool _monitorBusy = false;

  @override
  bool get isRunning => _running;

  @override
  String? get corePath => '内置 lib_singbox.so (arm64-v8a)';

  @override
  bool get hasWintunDriver => true;

  @override
  Stream<String> get logStream => _logController.stream;

  @override
  Stream<String> get unexpectedExitStream => _unexpectedExitController.stream;

  /// 获取并缓存 Android 应用私有持久化目录 (`filesDir`)。
  static Future<Directory> resolveAndroidDataDir() async {
    if (_cachedDataDir != null) {
      return Directory(_cachedDataDir!);
    }
    final path = await _channel.invokeMethod<String>('getDataDir');
    if (path != null && path.isNotEmpty) {
      _cachedDataDir = path;
      return Directory(path);
    }
    return Directory.systemTemp;
  }

  /// 将 APK assets/rules/*.srs 释放到应用私有目录 `filesDir/rules/`。
  static Future<void> ensureBundledRuleSets() async {
    if (!Platform.isAndroid) return;
    await _channel.invokeMethod<bool>('ensureRuleSets');
  }

  /// 调起原生离线 ZXing 相机扫码，取消时返回 null。
  static Future<String?> scanQrCode() async {
    if (!Platform.isAndroid) return null;
    return _channel.invokeMethod<String>('scanQrCode');
  }

  /// 从系统相册/文件选择图片并离线识别二维码，取消时返回 null。
  static Future<String?> scanQrFromGallery() async {
    if (!Platform.isAndroid) return null;
    return _channel.invokeMethod<String>('scanQrFromGallery');
  }

  /// 获取 Android 安装包当前版本号 (`versionName`)。
  static Future<String> getAppVersion() async {
    if (!Platform.isAndroid) return '1.1.0';
    return (await _channel.invokeMethod<String>('getAppVersion')) ?? '1.1.0';
  }

  /// 获取 Android 应用私有缓存目录 (`cacheDir`)。
  static Future<String> getCacheDir() async {
    if (!Platform.isAndroid) return Directory.systemTemp.path;
    final path = await _channel.invokeMethod<String>('getCacheDir');
    return (path != null && path.isNotEmpty) ? path : Directory.systemTemp.path;
  }

  /// 调起 Android 系统安装器安装 APK；返回 `'OK'` 或 `'NEED_PERMISSION'`。
  static Future<String> installApk(String apkPath) async {
    if (!Platform.isAndroid) return 'UNSUPPORTED';
    final res = await _channel.invokeMethod<String>(
      'installApk',
      {'apkPath': apkPath},
    );
    return res ?? 'ERROR';
  }

  void _emit(String line) {
    if (!_logController.isClosed) {
      _logController.add(line);
    }
  }

  Future<_VpnStatus> _getVpnStatus() async {
    try {
      final raw = await _channel.invokeMethod<Map<dynamic, dynamic>>(
        'getVpnStatus',
      );
      return _VpnStatus.fromMap(raw);
    } catch (_) {
      return const _VpnStatus(
        running: false,
        starting: false,
        sessionId: 0,
        userStopped: false,
      );
    }
  }

  @override
  Future<bool> isAdministrator() async => true;

  @override
  Future<String> getCoreVersion() async {
    try {
      final v = await _channel.invokeMethod<String>('getCoreVersion');
      return v ?? 'unknown';
    } catch (e) {
      return '无法获取内核版本: $e';
    }
  }

  @override
  Future<String> getLogFilePath() async {
    final dir = await resolveAndroidDataDir();
    return '${dir.path}${Platform.pathSeparator}sing-box.log';
  }

  @override
  Future<List<String>> readRecentLogLines({int maxLines = 200}) async {
    try {
      final f = File(await getLogFilePath());
      if (!await f.exists()) return const [];
      final content = await f.readAsString(encoding: utf8);
      final lines = const LineSplitter()
          .convert(content)
          .where((l) => l.trim().isNotEmpty)
          .toList();
      if (lines.length <= maxLines) return lines;
      return lines.sublist(lines.length - maxLines);
    } catch (_) {
      return const [];
    }
  }

  Future<void> _readNewLogLines() async {
    try {
      final f = File(await getLogFilePath());
      if (!await f.exists()) return;
      final len = await f.length();
      if (len < _logReadOffset) _logReadOffset = 0;
      if (len == _logReadOffset) return;

      final raf = await f.open(mode: FileMode.read);
      try {
        await raf.setPosition(_logReadOffset);
        final bytes = await raf.read(len - _logReadOffset);
        _logReadOffset = len;
        for (final line in const LineSplitter()
            .convert(utf8.decode(bytes, allowMalformed: true))) {
          if (line.trim().isNotEmpty) _emit(line);
        }
      } finally {
        await raf.close();
      }
    } catch (_) {}
  }

  void _handleStoppedStatus(_VpnStatus status) {
    _monitorTimer?.cancel();
    _monitorTimer = null;
    _running = false;
    if (status.userStopped) {
      _emit('[MHBOX] 已从通知栏断开 VPN 服务');
      if (!_unexpectedExitController.isClosed) {
        // 空字符串约定为外部主动断开，UI 静默切回未连接状态不弹红框报错
        _unexpectedExitController.add('');
      }
      return;
    }
    final reason = status.lastError ?? 'VPN 服务已停止';
    _emit('[MHBOX] $reason');
    if (!_unexpectedExitController.isClosed) {
      _unexpectedExitController.add(reason);
    }
  }

  void _startMonitorLoop() {
    _monitorTimer?.cancel();
    _monitorTimer =
        Timer.periodic(const Duration(milliseconds: 1500), (_) async {
      if (_monitorBusy || !_running || _stopping) return;
      _monitorBusy = true;
      try {
        await _readNewLogLines();
        final status = await _getVpnStatus();
        if (!status.running && !status.starting && !_stopping) {
          _handleStoppedStatus(status);
        }
      } finally {
        _monitorBusy = false;
      }
    });
  }

  @override
  Future<bool> checkRunningNow() async {
    if (_stopping) return false;
    final status = await _getVpnStatus();
    if (!status.running && !status.starting) {
      if (_running) {
        _handleStoppedStatus(status);
      }
      return false;
    }
    return true;
  }

  @override
  Future<({int txBytes, int rxBytes})?> getTunnelTrafficTotals() async {
    final status = await _getVpnStatus();
    if (!status.running && status.txBytes == 0 && status.rxBytes == 0) {
      return null;
    }
    return (txBytes: status.txBytes, rxBytes: status.rxBytes);
  }

  @override
  Future<String?> checkConfig(String configJson) async {
    try {
      return await _channel.invokeMethod<String>(
        'checkConfig',
        {'configJson': configJson},
      );
    } catch (e) {
      return '配置校验失败: $e';
    }
  }

  @override
  Future<void> validateStartPrerequisites(AppSettings settings) async {
    await ensureBundledRuleSets();
  }

  @override
  Future<bool> cleanupOrphans() async => true;

  @override
  Future<bool> attachIfRunning(AppSettings settings) async {
    try {
      final status = await _getVpnStatus();
      if (!status.running) return false;
      _running = true;
      final logFile = File(await getLogFilePath());
      _logReadOffset = await logFile.exists() ? await logFile.length() : 0;
      _startMonitorLoop();
      _emit('[MHBOX] 已重新连接后台运行的 Android VPN 服务');
      return true;
    } catch (_) {
      return false;
    }
  }

  @override
  Future<void> start(
    String configJson,
    AppSettings settings, {
    String? nodeName,
  }) async {
    await ensureBundledRuleSets();
    final err = await checkConfig(configJson);
    if (err != null) {
      _emit('[MHBOX] 配置校验失败: $err');
      throw StateError('配置校验失败：$err');
    }

    final logFile = File(await getLogFilePath());
    _logReadOffset = await logFile.exists() ? await logFile.length() : 0;
    _stopping = false;
    final mySessionId =
        DateTime.now().microsecondsSinceEpoch + (++_sessionCounter);
    final effectiveNodeName =
        (nodeName != null && nodeName.trim().isNotEmpty)
            ? nodeName.trim()
            : 'MHBOX';
    _emit('[MHBOX] 正在启动 Android VPN 服务...');

    try {
      await _channel.invokeMethod<void>('startVpn', {
        'configJson': configJson,
        'mixedPort': settings.mixedPort,
        'nodeName': effectiveNodeName,
        'routingLabel': settings.routingMode.label,
        'sessionId': mySessionId,
      });
    } on PlatformException catch (e) {
      final msg = e.message ?? '启动 VPN 失败';
      _emit('[MHBOX] $msg');
      throw StateError(msg);
    }

    // 最多等待 6 秒，并严格校验 sessionId 防止把旧会话状态误判为本次启动成功
    for (var i = 0; i < 24; i++) {
      await Future<void>.delayed(const Duration(milliseconds: 250));
      final status = await _getVpnStatus();
      if (status.sessionId == mySessionId && status.running) {
        _running = true;
        _startMonitorLoop();
        _emit('[MHBOX] Android VPN 已连接（路由=${settings.routingMode.label}）');
        return;
      }
      if (!status.starting && status.lastError != null) {
        _emit('[MHBOX] ${status.lastError}');
        throw StateError(status.lastError!);
      }
    }

    final finalStatus = await _getVpnStatus();
    if (finalStatus.lastError != null) {
      _emit('[MHBOX] ${finalStatus.lastError}');
      throw StateError(finalStatus.lastError!);
    }
    throw StateError('VPN 服务启动超时，请检查权限或重试');
  }

  @override
  Future<void> stop({Set<int> managedPorts = const {}}) async {
    _stopping = true;
    _monitorTimer?.cancel();
    _monitorTimer = null;
    _running = false;
    try {
      await _channel.invokeMethod<void>('stopVpn');
      // 等待旧 sing-box 进程真正退出并释放本地端口，避免热切换节点时端口号不断自增
      for (var i = 0; i < 12; i++) {
        await Future<void>.delayed(const Duration(milliseconds: 200));
        final status = await _getVpnStatus();
        if (!status.running && !status.starting) {
          break;
        }
      }
      _emit('[MHBOX] 已断开 Android VPN 服务');
    } catch (_) {}
    _stopping = false;
  }

  @override
  Future<void> dispose() async {
    _monitorTimer?.cancel();
    _monitorTimer = null;
    await _unexpectedExitController.close();
    await _logController.close();
  }
}
