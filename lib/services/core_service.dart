import 'dart:async';
import 'dart:convert';
import 'dart:io';

import '../models/app_settings.dart';
import 'android_vpn_service.dart';
import 'windows_privilege.dart';
import 'windows_sysproxy.dart';

/// 检测本地回环端口是否可用；若被占用则从 [fallbackStart] 开始寻找可用端口。
Future<int> findAvailablePort(
  int preferredPort, {
  int fallbackStart = 17780,
  Set<int> exclude = const {},
}) async {
  Future<bool> isFree(int port) async {
    if (port < 1024 || port > 65535 || exclude.contains(port)) return false;
    ServerSocket? socket;
    try {
      socket = await ServerSocket.bind(InternetAddress.loopbackIPv4, port);
      return true;
    } catch (_) {
      return false;
    } finally {
      await socket?.close();
    }
  }

  if (await isFree(preferredPort)) {
    return preferredPort;
  }
  for (var i = 0; i < 100; i++) {
    final candidate = fallbackStart + i;
    if (await isFree(candidate)) {
      return candidate;
    }
  }
  throw StateError('无法找到可用的本地端口（起始端口 $fallbackStart）');
}

/// 跨平台代理内核服务抽象接口（Windows 使用 sing-box.exe，后续 Android 可实现 libbox）。
abstract class CoreService {
  bool get isRunning;
  String? get corePath;
  bool get hasWintunDriver;
  Stream<String> get logStream;
  Stream<String> get unexpectedExitStream;

  Future<bool> isAdministrator();
  Future<String> getCoreVersion();
  Future<String> getLogFilePath();
  Future<List<String>> readRecentLogLines({int maxLines = 200});
  Future<String?> checkConfig(String configJson);
  Future<void> validateStartPrerequisites(AppSettings settings);
  Future<bool> cleanupOrphans();
  Future<bool> attachIfRunning(AppSettings settings);
  Future<bool> checkRunningNow();
  Future<({int txBytes, int rxBytes})?> getTunnelTrafficTotals() async => null;
  Future<void> start(
    String configJson,
    AppSettings settings, {
    String? nodeName,
  });
  Future<void> stop({Set<int> managedPorts = const {}});
  Future<void> dispose();
}

/// Windows 平台 sing-box 独立子进程实现。
/// 采用 detached + 原生 log.output 文件模式，使 Flutter Engine 销毁进入轻量托盘模式时
/// sing-box 仍可稳定持续运行（且继承主进程 Win32 Job Object，主进程退出时内核由系统回收）。
class WindowsSingBoxService implements CoreService {
  WindowsSingBoxService();

  static const int _maxLogFileBytes = 1024 * 1024;

  final StreamController<String> _logController =
      StreamController<String>.broadcast();
  final StreamController<String> _unexpectedExitController =
      StreamController<String>.broadcast();
  final List<String> _recentLines = [];

  Timer? _monitorTimer;
  int? _pid;
  int _logReadOffset = 0;
  bool _running = false;
  bool _stopping = false;
  bool _hasConfirmedStart = false;
  bool _sysProxyApplied = false;
  bool _monitorBusy = false;
  String? _cachedCorePath;

  @override
  bool get isRunning => _running;

  @override
  Stream<String> get logStream => _logController.stream;

  @override
  Stream<String> get unexpectedExitStream => _unexpectedExitController.stream;

  @override
  String? get corePath {
    _cachedCorePath ??= _resolveCorePath();
    return _cachedCorePath;
  }

  @override
  bool get hasWintunDriver {
    final path = corePath;
    if (path == null) return false;
    final dllPath =
        '${File(path).parent.path}${Platform.pathSeparator}wintun.dll';
    return File(dllPath).existsSync();
  }

  @override
  Future<bool> isAdministrator() => WindowsPrivilege.isAdministrator();

  /// 获取跨平台数据与运行时目录（Android 用 filesDir，Windows 优先应用目录下 data）。
  static Future<Directory> resolveDataDir() async {
    if (Platform.isAndroid) {
      return AndroidSingBoxService.resolveAndroidDataDir();
    }
    final exeDir = File(Platform.resolvedExecutable).parent;
    final candidate = Directory('${exeDir.path}${Platform.pathSeparator}data');
    try {
      if (!await candidate.exists()) {
        await candidate.create(recursive: true);
      }
      final probe = File('${candidate.path}${Platform.pathSeparator}.probe');
      await probe.writeAsString('ok');
      await probe.delete();
      return candidate;
    } catch (_) {
      final fallback =
          Directory('${Directory.systemTemp.path}${Platform.pathSeparator}MHBOX');
      if (!await fallback.exists()) {
        await fallback.create(recursive: true);
      }
      return fallback;
    }
  }

  @override
  Future<String> getLogFilePath() async {
    final dataDir = await resolveDataDir();
    return '${dataDir.path}${Platform.pathSeparator}sing-box.log';
  }

  String? _resolveCorePath() {
    final sep = Platform.pathSeparator;
    final exeDir = File(Platform.resolvedExecutable).parent.path;
    final candidates = [
      '$exeDir${sep}core${sep}sing-box.exe',
      r'D:\dev\projects\778proxy\core\windows\sing-box.exe',
      '${Directory.current.path}${sep}core${sep}windows${sep}sing-box.exe',
    ];
    for (final path in candidates) {
      if (File(path).existsSync()) {
        return path;
      }
    }
    return null;
  }

  void _emit(String line) {
    _recentLines.add(line);
    if (_recentLines.length > 30) {
      _recentLines.removeAt(0);
    }
    if (!_logController.isClosed) {
      _logController.add(line);
    }
  }

  String _extractFatalReason() {
    for (var i = _recentLines.length - 1; i >= 0; i--) {
      final line = _recentLines[i];
      if (line.contains('FATAL') || line.contains('ERROR')) {
        return line.trim();
      }
    }
    return _recentLines.isNotEmpty ? _recentLines.last.trim() : '进程异常退出';
  }

  @override
  Future<String> getCoreVersion() async {
    final path = corePath;
    if (path == null) return '未找到 sing-box.exe';
    try {
      final result = await Process.run(path, ['version']);
      if (result.exitCode != 0) {
        return '获取版本失败';
      }
      final firstLine = result.stdout
          .toString()
          .split(RegExp(r'[\r\n]+'))
          .firstWhere((e) => e.trim().isNotEmpty, orElse: () => 'unknown');
      return firstLine.trim();
    } catch (e) {
      return '无法执行内核: $e';
    }
  }

  @override
  Future<List<String>> readRecentLogLines({int maxLines = 200}) async {
    try {
      final logPath = await getLogFilePath();
      final f = File(logPath);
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
      final logPath = await getLogFilePath();
      final f = File(logPath);
      if (!await f.exists()) return;
      final len = await f.length();
      if (len < _logReadOffset) {
        _logReadOffset = 0;
      }
      if (len == _logReadOffset) return;

      final raf = await f.open(mode: FileMode.read);
      try {
        await raf.setPosition(_logReadOffset);
        final bytes = await raf.read(len - _logReadOffset);
        _logReadOffset = len;
        final text = utf8.decode(bytes, allowMalformed: true);
        for (final line in const LineSplitter().convert(text)) {
          if (line.trim().isNotEmpty) {
            _emit(line);
          }
        }
      } finally {
        await raf.close();
      }
    } catch (_) {
      // 忽略单次日志读取异常
    }
  }

  Future<bool> _isPidAlive(int pid) async {
    if (!Platform.isWindows || pid <= 0) return false;
    try {
      final res = await Process.run(
        'tasklist.exe',
        ['/FI', 'PID eq $pid', '/FI', 'IMAGENAME eq sing-box.exe', '/NH'],
      );
      return res.stdout.toString().contains('$pid');
    } catch (_) {
      return false;
    }
  }

  void _startMonitorLoop() {
    _monitorTimer?.cancel();
    _monitorTimer = Timer.periodic(const Duration(milliseconds: 1500), (_) async {
      if (_monitorBusy || !_running || _stopping) return;
      _monitorBusy = true;
      try {
        await _readNewLogLines();
        final pid = _pid;
        if (pid != null && !await _isPidAlive(pid)) {
          final wasStopping = _stopping;
          _monitorTimer?.cancel();
          _monitorTimer = null;
          _pid = null;
          _running = false;
          await _deletePidFile();
          _emit('[MHBOX] sing-box 进程已退出 (pid=$pid)');
          if (_sysProxyApplied) {
            _sysProxyApplied = false;
            await WindowsSysProxy.disable().catchError((_) {});
          }
          if (!wasStopping &&
              _hasConfirmedStart &&
              !_unexpectedExitController.isClosed) {
            _unexpectedExitController.add('内核意外退出：${_extractFatalReason()}');
          }
        }
      } finally {
        _monitorBusy = false;
      }
    });
  }

  @override
  Future<String?> checkConfig(String configJson) async {
    final path = corePath;
    if (path == null) {
      return '未找到 sing-box.exe，请确认内核已放置在 core 目录。';
    }
    final dataDir = await resolveDataDir();
    final checkFile =
        File('${dataDir.path}${Platform.pathSeparator}check_config.json');
    await checkFile.writeAsString(configJson, flush: true);
    try {
      final result = await Process.run(path, ['check', '-c', checkFile.path]);
      if (result.exitCode != 0) {
        final err = result.stderr.toString().trim();
        final out = result.stdout.toString().trim();
        return err.isNotEmpty ? err : out;
      }
      return null;
    } finally {
      if (await checkFile.exists()) {
        await checkFile.delete().catchError((_) => checkFile);
      }
    }
  }

  Future<File> _pidFile() async {
    final dataDir = await resolveDataDir();
    return File('${dataDir.path}${Platform.pathSeparator}sing-box.pid');
  }

  Future<void> _writePid(int pid) async {
    try {
      final f = await _pidFile();
      await f.writeAsString('$pid', flush: true);
    } catch (_) {
      // 忽略 PID 写入失败
    }
  }

  Future<int?> _readPid() async {
    try {
      final f = await _pidFile();
      if (!await f.exists()) return null;
      return int.tryParse((await f.readAsString()).trim());
    } catch (_) {
      return null;
    }
  }

  Future<void> _deletePidFile() async {
    try {
      final f = await _pidFile();
      if (await f.exists()) {
        await f.delete();
      }
    } catch (_) {
      // 忽略 PID 删除失败
    }
  }

  @override
  Future<bool> attachIfRunning(AppSettings settings) async {
    final pid = await _readPid();
    if (pid == null || pid <= 0) return false;
    final alive = await _isPidAlive(pid);
    if (!alive) {
      await _deletePidFile();
      return false;
    }
    _pid = pid;
    _running = true;
    _stopping = false;
    _hasConfirmedStart = true;
    _sysProxyApplied = !settings.tunMode && settings.autoSystemProxy;

    final logFile = File(await getLogFilePath());
    if (await logFile.exists()) {
      _logReadOffset = await logFile.length();
    } else {
      _logReadOffset = 0;
    }
    _startMonitorLoop();
    _emit('[MHBOX] 已重新接管后台运行中的 sing-box 内核 (pid=$pid)');
    return true;
  }

  @override
  Future<void> validateStartPrerequisites(AppSettings settings) async {
    if (corePath == null) {
      const msg = '启动失败：未找到 sing-box.exe 内核文件';
      _emit('[MHBOX] $msg');
      throw StateError(msg);
    }
    if (settings.tunMode) {
      if (!hasWintunDriver) {
        const msg = '缺少 wintun.dll 驱动文件，无法开启虚拟网卡模式';
        _emit('[MHBOX] $msg');
        throw StateError(msg);
      }
      if (!await isAdministrator()) {
        const msg = '虚拟网卡模式需要管理员权限创建 WinTUN 网卡';
        _emit('[MHBOX] $msg');
        throw const PrivilegeRequiredException(msg);
      }
    }
  }

  @override
  Future<bool> cleanupOrphans() async {
    if (!Platform.isWindows) return true;
    var hasResidual = false;

    // 1. 优先清理 PID 文件记录的旧进程，并验证其是否真的已退出
    try {
      final pid = await _readPid();
      var stillAlive = false;
      if (pid != null && pid > 0) {
        await Process.run('taskkill.exe', ['/F', '/T', '/PID', '$pid']);
        if (await _isPidAlive(pid)) {
          stillAlive = true;
          hasResidual = true;
        }
      }
      if (!stillAlive) {
        await _deletePidFile();
      }
    } catch (_) {
      // 忽略 PID 文件处理异常
    }

    // 2. 精准查找路径匹配 MHBOX/778proxy 的 sing-box.exe，同时兜底检测残留网卡
    final targetPath = corePath;
    if (targetPath != null) {
      final escapedPath = targetPath.replaceAll("'", "''");
      final script = "\$target = '$escapedPath'\n"
          r'''
$procs = Get-CimInstance Win32_Process | Where-Object {
  $_.Name -eq 'sing-box.exe' -and $_.ExecutablePath -and ($_.ExecutablePath -ieq $target -or $_.ExecutablePath -like '*MHBOX*' -or $_.ExecutablePath -like '*778proxy*')
}
$failed = $false
foreach ($p in $procs) {
  try {
    Stop-Process -Id $p.ProcessId -Force -ErrorAction Stop
  } catch {
    $failed = $true
  }
}
$tunUp = Get-NetAdapter -Name 'MHBOX-tun','778proxy-tun' -ErrorAction SilentlyContinue
if ($tunUp) {
  $sbProcs = Get-Process -Name 'sing-box' -ErrorAction SilentlyContinue
  if ($sbProcs) {
    $failed = $true
  }
}
if ($failed) { Write-Output 'RESIDUAL=1' } else { Write-Output 'RESIDUAL=0' }
''';
      try {
        final res = await Process.run(
          'powershell.exe',
          ['-NoProfile', '-NonInteractive', '-Command', script],
        );
        if (res.stdout.toString().contains('RESIDUAL=1')) {
          hasResidual = true;
          _emit('[MHBOX] 警告：检测到残留的管理员权限 sing-box.exe 无法终止');
        }
      } catch (_) {
        // 忽略清理脚本异常
      }
    }

    return !hasResidual;
  }

  @override
  Future<bool> checkRunningNow() async => _running;

  @override
  Future<({int txBytes, int rxBytes})?> getTunnelTrafficTotals() async => null;

  @override
  Future<void> start(
    String configJson,
    AppSettings settings, {
    String? nodeName,
  }) async {
    // 先校验权限与驱动，再停止旧进程，避免提权取消时误断原连接
    await validateStartPrerequisites(settings);
    if (_running) {
      await stop(managedPorts: {settings.mixedPort});
    }
    await cleanupOrphans();
    final path = corePath!;

    final isTun = settings.tunMode;
    if (isTun) {
      await WindowsSysProxy.disable().catchError((_) {});
      _sysProxyApplied = false;
    }

    final checkError = await checkConfig(configJson);
    if (checkError != null) {
      _emit('[MHBOX] 配置校验失败: $checkError');
      throw StateError('配置校验失败：$checkError');
    }

    final dataDir = await resolveDataDir();
    final configFile =
        File('${dataDir.path}${Platform.pathSeparator}config.json');
    await configFile.writeAsString(configJson, flush: true);

    // 每次启动前若日志文件超过 1MB 则轮转清空，防止长期占用磁盘
    final logFile = File(await getLogFilePath());
    if (await logFile.exists() && await logFile.length() > _maxLogFileBytes) {
      await logFile.writeAsString('', flush: true);
    }
    _logReadOffset = await logFile.exists() ? await logFile.length() : 0;

    _recentLines.clear();
    _stopping = false;
    _hasConfirmedStart = false;
    _emit('[MHBOX] 正在启动 sing-box 内核...');

    final coreDir = File(path).parent.path;
    final proc = await Process.start(
      path,
      ['run', '-c', configFile.path],
      workingDirectory: coreDir,
      mode: ProcessStartMode.detached,
      environment: const {
        'GOMEMLIMIT': '32MiB',
        'GOGC': '30',
      },
    );
    _pid = proc.pid;
    _running = true;
    await _writePid(proc.pid);

    // 等待 700ms 确认内核没有因为端口占用或网卡权限失败而秒退
    await Future<void>.delayed(const Duration(milliseconds: 700));
    await _readNewLogLines();
    if (!await _isPidAlive(proc.pid)) {
      final reason = _extractFatalReason();
      await _deletePidFile();
      _pid = null;
      _running = false;
      throw StateError('内核启动失败：$reason');
    }

    _hasConfirmedStart = true;
    _startMonitorLoop();

    if (isTun) {
      _emit(
        '[MHBOX] 已开启虚拟网卡模式 (WinTUN / stack=${settings.tunStack.name} / 路由=${settings.routingMode.label})',
      );
    } else if (settings.autoSystemProxy) {
      await WindowsSysProxy.enable('127.0.0.1', settings.mixedPort);
      _sysProxyApplied = true;
      _emit('[MHBOX] 已开启 Windows 系统代理: 127.0.0.1:${settings.mixedPort}');
    } else {
      _emit('[MHBOX] 已启动本地混合代理端口: 127.0.0.1:${settings.mixedPort}');
    }
  }

  @override
  Future<void> stop({Set<int> managedPorts = const {}}) async {
    _stopping = true;
    _hasConfirmedStart = false;
    _monitorTimer?.cancel();
    _monitorTimer = null;

    if (_sysProxyApplied) {
      _sysProxyApplied = false;
      await WindowsSysProxy.disable().catchError((_) {});
      _emit('[MHBOX] 已关闭 Windows 系统代理');
    } else {
      await WindowsSysProxy.disableIfManaged(managedPorts);
    }

    final pid = _pid ?? await _readPid();
    _pid = null;
    _running = false;
    if (pid != null && pid > 0) {
      await Process.run('taskkill.exe', ['/F', '/T', '/PID', '$pid']);
      _emit('[MHBOX] 已停止 sing-box 内核');
    }
    await _deletePidFile();
    await cleanupOrphans();
    _stopping = false;
  }

  @override
  Future<void> dispose() async {
    // 注意：轻量托盘模式销毁 Flutter Engine 时也会调用 dispose()，
    // 这里绝不能调用 stop()，否则会把正在后台代理的 sing-box 杀掉。
    _monitorTimer?.cancel();
    _monitorTimer = null;
    await _unexpectedExitController.close();
    await _logController.close();
  }
}
