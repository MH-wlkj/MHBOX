import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:ui' show AppLifecycleState;

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:http/http.dart' as http;

import '../models/app_settings.dart';
import '../models/proxy_node.dart';
import '../models/routing_rule.dart';
import '../models/subscription.dart';
import '../services/android_vpn_service.dart';
import '../services/app_updater.dart';
import '../services/core_service.dart';
import '../services/desktop_bridge.dart';
import '../services/latency_tester.dart';
import '../services/rule_set_service.dart';
import '../services/singbox_config_builder.dart';
import '../services/storage_service.dart';
import '../services/traffic_monitor.dart';
import '../services/uri_parser.dart';
import '../services/windows_privilege.dart';
import '../services/windows_startup.dart';
import '../services/windows_sysproxy.dart';

/// 应用全局状态控制器：管理节点、订阅、规则、内核启停、测速、流量与日志。
class AppController extends ChangeNotifier {
  AppController({
    CoreService? coreService,
    StorageService? storageService,
    TrafficMonitor? trafficMonitor,
  })  : _core = coreService ??
            (Platform.isAndroid
                ? AndroidSingBoxService()
                : WindowsSingBoxService()),
        _storage = storageService ?? StorageService(),
        _traffic = trafficMonitor ?? TrafficMonitor();

  static const int _maxLogs = 300;

  final CoreService _core;
  final StorageService _storage;
  final TrafficMonitor _traffic;

  /// 独立轻量通知器，避免高频流量/日志或单次主题切换触发整棵应用树重建。
  final ValueNotifier<AppThemeMode> themeModeNotifier =
      ValueNotifier<AppThemeMode>(AppThemeMode.light);
  final ValueNotifier<TrafficSnapshot> trafficNotifier =
      ValueNotifier<TrafficSnapshot>(const TrafficSnapshot());
  final ValueNotifier<int> logVersionNotifier = ValueNotifier<int>(0);

  StreamSubscription<String>? _logSub;
  StreamSubscription<String>? _exitSub;
  StreamSubscription<TrafficSnapshot>? _trafficSub;
  Timer? _logThrottleTimer;

  List<ProxyNode> _nodes = [];
  List<Subscription> _subscriptions = [];
  List<RoutingRule> _rules = RoutingRule.defaultPreset();
  AppSettings _settings = const AppSettings();
  String? _selectedNodeId;

  bool _initialized = false;
  bool _isConnected = false;
  bool _isBusy = false;
  bool _isTestingAll = false;
  final Set<String> _testingNodeIds = {};
  int? _realDelayMs;
  bool _isTestingRealDelay = false;
  bool _isAdministrator = false;
  bool _needsAdminElevation = false;
  bool _hasResidualOrphan = false;
  bool _isUpdatingRuleSets = false;
  bool _windowVisible = true;
  bool _backgroundOnly = false;
  String? _logFilePath;
  RuleSetPaths _ruleSetPaths = RuleSetPaths.empty;
  DateTime? _ruleSetUpdatedAt;
  String? _lastError;
  String _coreVersion = '检测中...';
  String _appVersion = '1.1.0';
  UpdateReleaseInfo? _availableUpdate;
  bool _isCheckingUpdate = false;
  bool _isDownloadingUpdate = false;
  double _updateProgress = 0.0;
  TrafficSnapshot _snapshot = const TrafficSnapshot();
  final List<String> _logs = [];

  List<ProxyNode> get nodes => List.unmodifiable(_nodes);
  List<Subscription> get subscriptions => List.unmodifiable(_subscriptions);
  List<RoutingRule> get rules => List.unmodifiable(_rules);
  AppSettings get settings => _settings;
  String? get selectedNodeId => _selectedNodeId;
  bool get initialized => _initialized;
  bool get isConnected => _isConnected;
  bool get isBusy => _isBusy;
  bool get isTestingAll => _isTestingAll;
  Set<String> get testingNodeIds => Set.unmodifiable(_testingNodeIds);
  int? get realDelayMs => _realDelayMs;
  bool get isTestingRealDelay => _isTestingRealDelay;
  bool get isAdministrator => _isAdministrator;
  bool get hasWintunDriver => _core.hasWintunDriver;
  bool get needsAdminElevation => _needsAdminElevation;
  bool get hasResidualOrphan => _hasResidualOrphan;
  bool get isUpdatingRuleSets => _isUpdatingRuleSets;
  RuleSetPaths get ruleSetPaths => _ruleSetPaths;
  DateTime? get ruleSetUpdatedAt => _ruleSetUpdatedAt;
  String? get lastError => _lastError;
  String get coreVersion => _coreVersion;
  String get appVersion => _appVersion;
  UpdateReleaseInfo? get availableUpdate => _availableUpdate;
  bool get isCheckingUpdate => _isCheckingUpdate;
  bool get isDownloadingUpdate => _isDownloadingUpdate;
  double get updateProgress => _updateProgress;
  String? get corePath => _core.corePath;
  TrafficSnapshot get traffic => _snapshot;
  List<String> get logs => List.unmodifiable(_logs);

  ProxyNode? get selectedNode {
    if (_nodes.isEmpty) return null;
    for (final node in _nodes) {
      if (node.id == _selectedNodeId) return node;
    }
    return _nodes.first;
  }

  /// 按分组返回节点列表。
  Map<String, List<ProxyNode>> get groupedNodes {
    final map = <String, List<ProxyNode>>{};
    for (final node in _nodes) {
      map.putIfAbsent(node.group, () => []).add(node);
    }
    return map;
  }

  Future<void> init({
    bool autoConnect = false,
    bool startMinimized = false,
    bool isReattach = false,
    bool backgroundOnly = false,
  }) async {
    _windowVisible = !startMinimized && !backgroundOnly;
    _backgroundOnly = backgroundOnly;
    DesktopBridge.init(
      onTrayAction: _handleTrayAction,
      onWindowVisibilityChanged: _handleWindowVisibilityChanged,
    );
    _logSub = _core.logStream.listen(_appendLog);
    _exitSub = _core.unexpectedExitStream.listen((reason) {
      _isConnected = false;
      _traffic.stop();
      if (reason.isEmpty) {
        // 空字符串代表用户在通知栏主动断开，静默同步回未连接状态不弹红框报错
        _lastError = null;
      } else {
        _lastError = reason;
        _appendLog('[MHBOX] $reason');
      }
      _syncTrayState();
      notifyListeners();
    });
    _trafficSub = _traffic.stream.listen((snap) {
      _snapshot = snap;
      // 仅更新流量通知器，避免每秒触发全局 notifyListeners()
      trafficNotifier.value = snap;
    });

    final loaded = await _storage.load();
    _nodes = loaded.nodes;
    _subscriptions = loaded.subscriptions;
    _rules = loaded.rules;
    _settings = loaded.settings;
    themeModeNotifier.value = _settings.themeMode;
    _selectedNodeId = loaded.selectedNodeId;
    if (_selectedNodeId == null && _nodes.isNotEmpty) {
      _selectedNodeId = _nodes.first.id;
    }

    _isAdministrator = await _core.isAdministrator();
    _logFilePath = await _core.getLogFilePath();
    if (Platform.isWindows) {
      final startupEnabled = await WindowsStartup.isLaunchAtStartupEnabled();
      if (startupEnabled != _settings.launchAtStartup) {
        _settings = _settings.copyWith(launchAtStartup: startupEnabled);
      }
    }

    if (isReattach || Platform.isAndroid) {
      // 轻量托盘模式重建 UI 或 Android 重开页面时严禁清理正在运行的内核，改为无断网接管
      final attached = await _core.attachIfRunning(_settings);
      _isConnected = attached;
      if (attached) {
        final recent = await _core.readRecentLogLines(maxLines: 200);
        _logs
          ..clear()
          ..addAll(recent);
        logVersionNotifier.value += 1;
        if (_windowVisible) {
          _traffic.start(_settings.clashApiPort);
        }
      }
    } else {
      final clean = await _core.cleanupOrphans();
      _hasResidualOrphan = !clean;
      await WindowsSysProxy.disableIfManaged({_settings.mixedPort});
      if (!clean) {
        _lastError =
            '检测到上次遗留的管理员权限 sing-box 进程仍在运行，请以管理员身份运行 MHBOX 自动清理';
      }
    }

    _ruleSetPaths = await RuleSetService.resolvePaths(corePath: _core.corePath);
    _ruleSetUpdatedAt =
        await RuleSetService.getLastUpdatedTime(corePath: _core.corePath);
    _coreVersion = await _core.getCoreVersion();
    if (Platform.isAndroid) {
      _appVersion = await AndroidSingBoxService.getAppVersion();
    }
    _appendLog('[MHBOX] 内核状态: $_coreVersion');
    if (Platform.isAndroid) {
      _appendLog(
        '[MHBOX] 运行环境: Android VPN 就绪 | '
        'CN规则集: ${_ruleSetPaths.isReady ? "就绪" : "缺失"}',
      );
    } else {
      _appendLog(
        '[MHBOX] 运行权限: ${_isAdministrator ? "管理员" : "普通用户"} | '
        'WinTUN: ${_core.hasWintunDriver ? "就绪" : "缺失"} | '
        'CN规则集: ${_ruleSetPaths.isReady ? "就绪" : "缺失"}',
      );
    }
    _initialized = true;
    _syncTrayState();
    notifyListeners();

    if (!isReattach) {
      final shouldAutoConnect = (autoConnect && _isAdministrator) ||
          (_settings.autoConnectOnStartup &&
              (!_settings.tunMode || _isAdministrator));
      if (shouldAutoConnect) {
        await connect();
      }
    }

    await DesktopBridge.notifyReady();

    if (Platform.isAndroid) {
      // 启动 2 秒后在后台静默检查一次 GitHub 新版本
      unawaited(Future<void>.delayed(
        const Duration(seconds: 2),
        () => checkForUpdates(silent: true),
      ));
    }
  }

  /// 检查 GitHub Releases 是否有新版本 APK。
  Future<String?> checkForUpdates({bool silent = false}) async {
    if (!Platform.isAndroid || _isCheckingUpdate || _isDownloadingUpdate) {
      return null;
    }
    _isCheckingUpdate = true;
    if (!silent) notifyListeners();
    try {
      final info = await AppUpdater.checkLatestApkRelease(
        currentVersion: _appVersion,
        proxyPort: _isConnected ? _settings.mixedPort : null,
      );
      _availableUpdate = info;
      if (info != null) {
        return '发现新版本 v${info.version}';
      }
      return silent ? null : '当前已是最新版本 v$_appVersion';
    } catch (e) {
      if (!silent) {
        return '检查更新失败：$e';
      }
      return null;
    } finally {
      _isCheckingUpdate = false;
      notifyListeners();
    }
  }

  /// 在应用内下载最新 APK 并调起系统安装器完成原地覆盖升级。
  Future<String> downloadAndInstallUpdate() async {
    final info = _availableUpdate;
    if (info == null) return '暂无可用更新';
    if (_isDownloadingUpdate) return '正在下载中...';

    _isDownloadingUpdate = true;
    _updateProgress = 0.0;
    notifyListeners();
    try {
      final cacheDir = await AndroidSingBoxService.getCacheDir();
      final apkPath =
          '$cacheDir${Platform.pathSeparator}updates${Platform.pathSeparator}MHBOX-v${info.version}.apk';
      final cachedFile = File(apkPath);

      // 若已完整下载过同一版本 APK（如上次授权未知来源后返回），直接复用秒装
      final alreadyDownloaded = await cachedFile.exists() &&
          info.assetSize > 0 &&
          await cachedFile.length() == info.assetSize;
      if (!alreadyDownloaded) {
        await AppUpdater.downloadApk(
          url: info.downloadUrl,
          savePath: apkPath,
          proxyPort: _isConnected ? _settings.mixedPort : null,
          onProgress: (received, total) {
            if (total > 0) {
              _updateProgress = (received / total).clamp(0.0, 1.0);
              notifyListeners();
            }
          },
        );
      }

      _updateProgress = 1.0;
      notifyListeners();
      final status = await AndroidSingBoxService.installApk(apkPath);
      if (status == 'NEED_PERMISSION') {
        return '请先开启「允许安装未知应用」权限，返回后再次点击立即更新即可安装';
      }
      return '已下载完成，正在拉起系统安装界面';
    } on PlatformException catch (e) {
      return e.message ?? '拉起安装器失败';
    } on StateError catch (e) {
      return e.message;
    } catch (e) {
      return '更新失败：$e';
    } finally {
      _isDownloadingUpdate = false;
      notifyListeners();
    }
  }

  void _syncTrayState() {
    final status = _isConnected ? '已连接' : '未连接';
    final nodeName = _settings.routingMode == GlobalRoutingMode.direct
        ? '直连'
        : (selectedNode?.name ?? '无节点');
    final tunTag = _settings.tunMode ? ' [TUN]' : '';
    DesktopBridge.updateTrayState(
      isConnected: _isConnected,
      routingMode: _settings.routingMode.name,
      tunMode: _settings.tunMode,
      tooltip: 'MHBOX - $status$tunTag ($nodeName)',
      minimizeToTray: _settings.minimizeToTray,
      lightweightMode: _settings.lightweightMode,
      mixedPort: _settings.mixedPort,
    );
  }

  void _handleWindowVisibilityChanged(bool visible) {
    _windowVisible = visible;
    if (visible) {
      _backgroundOnly = false;
      if (_isConnected) {
        _traffic.start(_settings.clashApiPort, resetTotals: false);
      }
    } else {
      // 窗口隐藏到托盘时暂停流量 WebSocket 监听，但保留累计流量
      _traffic.pause();
    }
  }

  /// 响应 Android 应用前后台切换，切回前台时立即校验 VPN 存活并同步真实累计流量。
  Future<void> onAppLifecycleChanged(AppLifecycleState state) async {
    if (!Platform.isAndroid) return;
    if (state == AppLifecycleState.paused ||
        state == AppLifecycleState.hidden) {
      _windowVisible = false;
      _traffic.pause();
    } else if (state == AppLifecycleState.resumed) {
      _windowVisible = true;
      if (_isConnected) {
        final alive = await _core.checkRunningNow();
        if (alive && _isConnected) {
          final totals = await _core.getTunnelTrafficTotals();
          if (totals != null) {
            _traffic.syncExternalTotals(
              totalUpBytes: totals.txBytes,
              totalDownBytes: totals.rxBytes,
            );
          }
          _traffic.start(_settings.clashApiPort, resetTotals: false);
        }
      }
    }
  }

  Future<void> _handleTrayAction(String action, String? value) async {
    var needShowWindow = false;
    switch (action) {
      case 'toggleConnect':
        await toggleConnection();
        if (_needsAdminElevation) {
          needShowWindow = true;
          await DesktopBridge.showWindow();
        }
      case 'setRoutingMode':
        if (value != null) {
          await setRoutingMode(GlobalRoutingMode.fromName(value));
        }
      case 'toggleTun':
        final ok = await setTunMode(!_settings.tunMode);
        if (!ok && _needsAdminElevation) {
          needShowWindow = true;
          await DesktopBridge.showWindow();
        }
      case 'quit':
        await shutdown();
        await DesktopBridge.confirmExit();
        return;
    }
    if (_backgroundOnly && !needShowWindow) {
      await DesktopBridge.finishBackgroundAction();
    }
  }

  /// 设置 Windows 开机自启（静默启动到系统托盘）。
  Future<bool> setLaunchAtStartup(bool enabled) async {
    final ok = await WindowsStartup.setLaunchAtStartup(enabled);
    if (ok) {
      _settings = _settings.copyWith(launchAtStartup: enabled);
      notifyListeners();
      await _persist();
    }
    return ok;
  }

  /// 创建桌面快捷方式 MHBOX.lnk。
  Future<String> createDesktopShortcut() {
    return WindowsStartup.createDesktopShortcut();
  }

  void _appendLog(String line) {
    _logs.add(line);
    if (_logs.length > _maxLogs) {
      _logs.removeRange(0, _logs.length - _maxLogs);
    }
    // 250ms 批处理节流，仅通知日志终端局部刷新
    _logThrottleTimer ??= Timer(const Duration(milliseconds: 250), () {
      _logThrottleTimer = null;
      logVersionNotifier.value += 1;
    });
  }

  void clearLogs() {
    _logs.clear();
    _logThrottleTimer?.cancel();
    _logThrottleTimer = null;
    logVersionNotifier.value += 1;
  }

  void clearError() {
    _lastError = null;
    notifyListeners();
  }

  void clearAdminElevationPrompt() {
    _needsAdminElevation = false;
    notifyListeners();
  }

  Future<void> _persist() async {
    await _storage.save(StoredState(
      nodes: _nodes,
      subscriptions: _subscriptions,
      rules: _rules,
      settings: _settings,
      selectedNodeId: _selectedNodeId,
    ));
  }

  /// 生成当前生效的 sing-box 配置 JSON 字符串。
  String buildCurrentConfigJson() {
    return SingBoxConfigBuilder.buildJson(
      selectedNode: selectedNode,
      allNodes: _nodes,
      settings: _settings,
      rules: _rules,
      ruleSetPaths: _ruleSetPaths,
      logFilePath: _logFilePath,
      isAndroidVpn: Platform.isAndroid,
    );
  }

  /// 按 ID 查找节点。
  ProxyNode? findNodeById(String? id) {
    if (id == null || id.isEmpty) return null;
    for (final n in _nodes) {
      if (n.id == id) return n;
    }
    return null;
  }

  /// 检查为 [nodeId] 设置前置代理 [candidateDetourId] 是否会产生环路或超过 4 跳。
  bool wouldCreateDetourCycle(String nodeId, String? candidateDetourId) {
    if (candidateDetourId == null || candidateDetourId.isEmpty) return false;
    if (candidateDetourId == nodeId) return true;
    final visited = <String>{nodeId};
    String? cur = candidateDetourId;
    var hops = 0;
    while (cur != null && cur.isNotEmpty) {
      if (visited.contains(cur)) return true;
      hops += 1;
      if (hops > 4) return true;
      visited.add(cur);
      cur = findNodeById(cur)?.detourNodeId;
    }
    return false;
  }

  /// 返回节点链式路径展示文案（如 `中转节点 → 落地节点`）。
  String formatNodeChainLabel(ProxyNode node) {
    final names = <String>[node.name];
    final visited = <String>{node.id};
    String? cur = node.detourNodeId;
    while (cur != null && cur.isNotEmpty && names.length < 5) {
      if (visited.contains(cur)) break;
      final prev = findNodeById(cur);
      if (prev == null) break;
      visited.add(prev.id);
      names.insert(0, prev.name);
      cur = prev.detourNodeId;
    }
    return names.join(' → ');
  }

  /// 为指定节点设置或清除链式前置代理。
  Future<bool> setNodeDetour(String nodeId, String? detourNodeId) async {
    final normalized =
        (detourNodeId != null && detourNodeId.trim().isNotEmpty)
            ? detourNodeId.trim()
            : null;
    if (wouldCreateDetourCycle(nodeId, normalized)) {
      return false;
    }
    final idx = _nodes.indexWhere((n) => n.id == nodeId);
    if (idx == -1) return false;
    final old = _nodes[idx];
    if (old.detourNodeId == normalized) return true;

    _nodes = [
      for (final n in _nodes)
        if (n.id == nodeId)
          (normalized == null
              ? n.copyWith(clearDetour: true)
              : n.copyWith(detourNodeId: normalized))
        else
          n,
    ];
    _syncTrayState();
    notifyListeners();
    await _persist();
    if (_isConnected && _isNodeInSelectedChain(nodeId)) {
      await connect();
    }
    return true;
  }

  bool _isNodeInSelectedChain(String nodeId) {
    var cur = selectedNode;
    final visited = <String>{};
    while (cur != null && !visited.contains(cur.id)) {
      if (cur.id == nodeId) return true;
      visited.add(cur.id);
      cur = findNodeById(cur.detourNodeId);
    }
    return false;
  }

  void _clearDanglingDetours(Set<String> removedIds) {
    if (removedIds.isEmpty) return;
    _nodes = [
      for (final n in _nodes)
        if (n.detourNodeId != null && removedIds.contains(n.detourNodeId))
          n.copyWith(clearDetour: true)
        else
          n,
    ];
  }

  /// 在线更新中国大陆官方规则集 (.srs)。
  Future<String> updateRuleSets() async {
    if (_isUpdatingRuleSets) return '正在更新中...';
    _isUpdatingRuleSets = true;
    notifyListeners();
    try {
      _appendLog('[MHBOX] 正在更新中国大陆规则集 (.srs)...');
      final updated = await RuleSetService.updateFromRemote(
        proxyPort: _isConnected ? _settings.mixedPort : null,
      );
      _ruleSetPaths = updated;
      _ruleSetUpdatedAt = DateTime.now();
      _appendLog('[MHBOX] 规则集更新成功');
      notifyListeners();
      if (_isConnected && _settings.routingMode == GlobalRoutingMode.config) {
        await connect();
      }
      return '规则集更新成功';
    } on StateError catch (e) {
      final msg = '规则集更新失败：${e.message}';
      _appendLog('[MHBOX] $msg');
      return msg;
    } catch (e) {
      final msg = '规则集更新失败：$e';
      _appendLog('[MHBOX] $msg');
      return msg;
    } finally {
      _isUpdatingRuleSets = false;
      notifyListeners();
    }
  }

  /// 切换连接开关。
  Future<bool> toggleConnection() async {
    if (_isConnected) {
      await disconnect();
      return false;
    } else {
      return connect();
    }
  }

  /// 启动 sing-box 并开启代理。
  Future<bool> connect() async {
    if (_isBusy) return _isConnected;
    if (_settings.routingMode != GlobalRoutingMode.direct &&
        selectedNode == null) {
      _lastError = '请先添加并选择一个节点，或将全局路由切换为「直连」';
      notifyListeners();
      return false;
    }

    _isBusy = true;
    _lastError = null;
    _realDelayMs = null;
    notifyListeners();
    try {
      // 必须先校验内核/驱动/权限，再停止旧进程，防止提权取消时误断原连接
      await _core.validateStartPrerequisites(_settings);

      // 重连前先停掉旧内核释放自身端口，避免端口探测误判为外部占用
      if (_isConnected || _core.isRunning) {
        _traffic.stop();
        await _core.stop(managedPorts: {_settings.mixedPort});
      }
      final oldMixed = _settings.mixedPort;
      final oldApi = _settings.clashApiPort;
      final newMixed = await findAvailablePort(
        oldMixed,
        fallbackStart: 17780,
      );
      final newApi = await findAvailablePort(
        oldApi,
        fallbackStart: 17781,
        exclude: {newMixed},
      );
      if (newMixed != oldMixed || newApi != oldApi) {
        _settings = _settings.copyWith(
          mixedPort: newMixed,
          clashApiPort: newApi,
        );
        await _persist();
        _appendLog(
          '[MHBOX] 检测到端口冲突，已自动调整端口：'
          '代理 $oldMixed -> $newMixed，API $oldApi -> $newApi',
        );
      }

      if (!_ruleSetPaths.isReady) {
        _ruleSetPaths =
            await RuleSetService.resolvePaths(corePath: _core.corePath);
      }

      final configJson = buildCurrentConfigJson();
      final activeName = _settings.routingMode == GlobalRoutingMode.direct
          ? '直连模式'
          : (selectedNode?.name ?? 'MHBOX');
      await _core.start(configJson, _settings, nodeName: activeName);
      _isConnected = true;
      _hasResidualOrphan = false;
      _lastError = null;
      if (_windowVisible) {
        _traffic.start(_settings.clashApiPort);
      }
      _syncTrayState();
      return true;
    } on PrivilegeRequiredException catch (e) {
      _needsAdminElevation = true;
      _lastError = e.message;
      // 若原连接仍在运行，保持原状态不断开
      if (!_core.isRunning) {
        _isConnected = false;
        _traffic.stop();
      }
      _syncTrayState();
      return false;
    } on StateError catch (e) {
      _lastError = e.message;
      _isConnected = false;
      _traffic.stop();
      _syncTrayState();
      return false;
    } catch (e) {
      _lastError = e.toString();
      _isConnected = false;
      _traffic.stop();
      _syncTrayState();
      return false;
    } finally {
      _isBusy = false;
      notifyListeners();
    }
  }

  /// 停止 sing-box 并恢复系统代理。
  Future<void> disconnect() async {
    _isBusy = true;
    _realDelayMs = null;
    notifyListeners();
    try {
      _traffic.stop();
      await _core.stop(managedPorts: {_settings.mixedPort});
      final clean = await _core.cleanupOrphans();
      _hasResidualOrphan = !clean;
      _isConnected = false;
      if (!clean) {
        _lastError =
            '检测到后台仍残留高权限 sing-box.exe 进程未能关闭，请以管理员身份重新打开或结束该进程';
      } else {
        _lastError = null;
      }
    } finally {
      _isBusy = false;
      _syncTrayState();
      notifyListeners();
    }
  }

  /// 若当前已连接，平滑重启内核使新配置生效。
  Future<void> _restartIfConnected() async {
    if (!_isConnected) return;
    await connect();
  }

  /// 选择节点；若已连接则自动重连生效。
  Future<void> selectNode(String nodeId) async {
    if (_selectedNodeId == nodeId) return;
    _selectedNodeId = nodeId;
    _realDelayMs = null;
    _syncTrayState();
    notifyListeners();
    await _persist();
    await _restartIfConnected();
  }

  /// 切换全局路由模式（配置/代理/直连）。
  Future<void> setRoutingMode(GlobalRoutingMode mode) async {
    if (_settings.routingMode == mode) return;
    _settings = _settings.copyWith(routingMode: mode);
    _syncTrayState();
    notifyListeners();
    await _persist();
    await _restartIfConnected();
  }

  /// 独立开关虚拟网卡 (TUN) 模式，可与任意全局路由模式自由组合。
  Future<bool> setTunMode(bool enabled) async {
    if (!Platform.isWindows) return true;
    if (_settings.tunMode == enabled) return true;
    if (enabled && !_isAdministrator) {
      _needsAdminElevation = true;
      _lastError = '虚拟网卡模式需要管理员权限创建 WinTUN 网卡';
      notifyListeners();
      return false;
    }
    _settings = _settings.copyWith(tunMode: enabled);
    _lastError = null;
    _syncTrayState();
    notifyListeners();
    await _persist();
    await _restartIfConnected();
    return true;
  }

  /// 按延迟升序排列各分组内节点（可用低延迟在前，未测次之，超时靠后）。
  Future<void> sortNodesByLatency() async {
    if (_nodes.length <= 1) return;
    int score(ProxyNode n) {
      final ms = n.latencyMs;
      if (ms == null) return 999998;
      if (ms < 0) return 999999;
      return ms;
    }

    final grouped = <String, List<ProxyNode>>{};
    for (final n in _nodes) {
      grouped.putIfAbsent(n.group, () => []).add(n);
    }
    final sorted = <ProxyNode>[];
    for (final list in grouped.values) {
      list.sort((a, b) => score(a).compareTo(score(b)));
      sorted.addAll(list);
    }
    _nodes = sorted;
    notifyListeners();
    await _persist();
  }

  /// 以管理员权限重新启动应用（可选自动开启虚拟网卡模式，保留当前全局路由模式）。
  Future<bool> relaunchAsAdminAndConnect({bool enableTun = true}) async {
    if (enableTun && !_settings.tunMode) {
      _settings = _settings.copyWith(tunMode: true);
    }
    await _persist();
    await shutdown();
    return WindowsPrivilege.relaunchAsAdmin(autoConnect: true);
  }

  /// 更新偏好设置。
  Future<void> updateSettings(AppSettings next) async {
    final tunChanged = next.tunMode != _settings.tunMode ||
        next.tunStack != _settings.tunStack ||
        next.tunStrictRoute != _settings.tunStrictRoute ||
        next.tunMtu != _settings.tunMtu;
    final bypassChanged = next.bypassCn != _settings.bypassCn;
    final logChanged = next.verboseLog != _settings.verboseLog;
    final themeChanged = next.themeMode != _settings.themeMode;
    final needRestart = _isConnected &&
        (next.mixedPort != _settings.mixedPort ||
            next.clashApiPort != _settings.clashApiPort ||
            next.autoSystemProxy != _settings.autoSystemProxy ||
            logChanged ||
            ((_settings.tunMode || next.tunMode) && tunChanged) ||
            (_settings.routingMode == GlobalRoutingMode.config && bypassChanged));
    _settings = next;
    if (themeChanged) {
      themeModeNotifier.value = next.themeMode;
    }
    _syncTrayState();
    notifyListeners();
    await _persist();
    if (needRestart) {
      await _restartIfConnected();
    }
  }

  /// 智能识别文本（订阅 URL 或多行节点链接 / Base64 内容）并导入。
  Future<String> importSmartText(String rawText) async {
    final text = rawText.trim();
    if (text.isEmpty) {
      return '内容为空';
    }
    if (text.startsWith('http://') || text.startsWith('https://')) {
      final count = await addSubscription(name: '', url: text);
      return count >= 0 ? '已添加订阅并导入 $count 个节点' : '订阅拉取失败，请检查链接';
    }
    final count = await importNodesText(text);
    return count > 0 ? '成功导入 $count 个节点' : '未识别到有效的节点链接';
  }

  /// 从剪贴板导入节点链接或订阅。
  Future<String> importFromClipboard() async {
    final data = await Clipboard.getData(Clipboard.kTextPlain);
    final text = data?.text?.trim() ?? '';
    if (text.isEmpty) {
      return '剪贴板为空';
    }
    return importSmartText(text);
  }

  /// 通过相机扫码或相册二维码图片导入节点/订阅（取消时返回 null）。
  Future<String?> importFromQrScan({bool fromGallery = false}) async {
    try {
      final scanned = fromGallery
          ? await AndroidSingBoxService.scanQrFromGallery()
          : await AndroidSingBoxService.scanQrCode();
      if (scanned == null) return null;
      return await importSmartText(scanned);
    } on PlatformException catch (e) {
      return e.message ?? '扫码识别失败';
    } catch (e) {
      return '扫码识别失败：$e';
    }
  }

  /// 从文本批量导入节点（支持多行 URI 与 Base64 订阅内容）。
  Future<int> importNodesText(String rawText, {String group = '本地节点'}) async {
    final parsed = UriParser.parseMany(rawText, group: group);
    if (parsed.isEmpty) return 0;
    _nodes = [..._nodes, ...parsed];
    _selectedNodeId ??= parsed.first.id;
    notifyListeners();
    await _persist();
    return parsed.length;
  }

  /// 添加单节点（手动表单创建）。
  Future<void> addManualNode(ProxyNode node) async {
    _nodes = [..._nodes, node];
    _selectedNodeId ??= node.id;
    notifyListeners();
    await _persist();
  }

  /// 更新节点信息（如修改备注名）。
  Future<void> updateNode(ProxyNode updated) async {
    _nodes = [
      for (final n in _nodes)
        if (n.id == updated.id) updated else n,
    ];
    notifyListeners();
    await _persist();
    if (_selectedNodeId == updated.id) {
      await _restartIfConnected();
    }
  }

  /// 删除指定节点（同步清理指向该节点的链式引用）。
  Future<void> deleteNode(String nodeId) async {
    final wasSelected = _selectedNodeId == nodeId;
    final affectedChain = _isNodeInSelectedChain(nodeId);
    _nodes = _nodes.where((n) => n.id != nodeId).toList();
    _clearDanglingDetours({nodeId});
    if (wasSelected) {
      _selectedNodeId = _nodes.isNotEmpty ? _nodes.first.id : null;
    }
    notifyListeners();
    await _persist();
    if ((wasSelected || affectedChain) && _isConnected) {
      if (_selectedNodeId == null &&
          _settings.routingMode != GlobalRoutingMode.direct) {
        await disconnect();
      } else {
        await connect();
      }
    }
  }

  /// 添加一条订阅并立即拉取节点（自动避免重名覆盖其他订阅节点）。
  Future<int> addSubscription({
    required String name,
    required String url,
  }) async {
    final trimmedUrl = url.trim();
    final baseName =
        name.trim().isNotEmpty ? name.trim() : _guessSubName(trimmedUrl);
    final existingNames = _subscriptions.map((s) => s.name).toSet();
    var uniqueName = baseName;
    var suffix = 2;
    while (existingNames.contains(uniqueName)) {
      uniqueName = '$baseName ($suffix)';
      suffix += 1;
    }
    final sub = Subscription(
      id: 'sub_${DateTime.now().microsecondsSinceEpoch}',
      name: uniqueName,
      url: trimmedUrl,
    );
    _subscriptions = [..._subscriptions, sub];
    notifyListeners();
    await _persist();
    return refreshSubscription(sub.id);
  }

  Future<String> _fetchSubscriptionBody(String url) async {
    Future<String> viaLocalProxy(int port) async {
      final client = HttpClient()
        ..connectionTimeout = const Duration(seconds: 12)
        ..findProxy = (_) => 'PROXY 127.0.0.1:$port';
      try {
        final req = await client
            .getUrl(Uri.parse(url))
            .timeout(const Duration(seconds: 15));
        req.headers.set('User-Agent', 'MHBOX/1.0');
        final resp = await req.close().timeout(const Duration(seconds: 15));
        if (resp.statusCode < 200 || resp.statusCode >= 300) {
          throw StateError('订阅返回异常状态码: ${resp.statusCode}');
        }
        return await resp
            .transform(utf8.decoder)
            .join()
            .timeout(const Duration(seconds: 15));
      } finally {
        client.close(force: true);
      }
    }

    if (_isConnected) {
      try {
        return await viaLocalProxy(_settings.mixedPort);
      } catch (_) {
        // 代理拉取失败时自动回退直连
      }
    }

    final resp = await http
        .get(Uri.parse(url), headers: {'User-Agent': 'MHBOX/1.0'})
        .timeout(const Duration(seconds: 15));
    if (resp.statusCode < 200 || resp.statusCode >= 300) {
      throw StateError('订阅返回异常状态码: ${resp.statusCode}');
    }
    return resp.body;
  }

  /// 刷新指定订阅的节点列表。
  Future<int> refreshSubscription(String subscriptionId) async {
    final index = _subscriptions.indexWhere((s) => s.id == subscriptionId);
    if (index == -1) return -1;
    final sub = _subscriptions[index];
    final affectedSelected = selectedNode?.group == sub.name;
    try {
      _appendLog('[MHBOX] 正在拉取订阅: ${sub.name}');
      final body = await _fetchSubscriptionBody(sub.url);
      final parsed = UriParser.parseMany(body, group: sub.name);
      _nodes = [
        ..._nodes.where((n) => n.group != sub.name),
        ...parsed,
      ];
      _subscriptions[index] = sub.copyWith(
        updatedAt: DateTime.now(),
        nodeCount: parsed.length,
      );
      if (_selectedNodeId == null ||
          !_nodes.any((n) => n.id == _selectedNodeId)) {
        _selectedNodeId = _nodes.isNotEmpty ? _nodes.first.id : null;
      }
      _appendLog('[MHBOX] 订阅 ${sub.name} 更新成功，共 ${parsed.length} 个节点');
      notifyListeners();
      await _persist();
      if (affectedSelected && _isConnected) {
        if (_selectedNodeId == null &&
            _settings.routingMode != GlobalRoutingMode.direct) {
          await disconnect();
        } else {
          await connect();
        }
      }
      return parsed.length;
    } on StateError catch (e) {
      _lastError = e.message;
      _appendLog('[MHBOX] $_lastError');
      notifyListeners();
      return -1;
    } catch (e) {
      _lastError = '订阅拉取失败: $e';
      _appendLog('[MHBOX] $_lastError');
      notifyListeners();
      return -1;
    }
  }

  /// 刷新某个分组对应的订阅（若存在）。
  Future<int?> refreshGroup(String groupName) async {
    for (final sub in _subscriptions) {
      if (sub.name == groupName) {
        return refreshSubscription(sub.id);
      }
    }
    return null;
  }

  /// 删除订阅及其所有节点（同步清理悬空链式引用）。
  Future<void> deleteSubscription(String subscriptionId) async {
    final index = _subscriptions.indexWhere((s) => s.id == subscriptionId);
    if (index == -1) return;
    final sub = _subscriptions[index];
    final removedIds =
        _nodes.where((n) => n.group == sub.name).map((n) => n.id).toSet();
    final affectedSelected = removedIds.any(_isNodeInSelectedChain);
    _subscriptions =
        _subscriptions.where((s) => s.id != subscriptionId).toList();
    _nodes = _nodes.where((n) => n.group != sub.name).toList();
    _clearDanglingDetours(removedIds);
    if (_selectedNodeId != null &&
        !_nodes.any((n) => n.id == _selectedNodeId)) {
      _selectedNodeId = _nodes.isNotEmpty ? _nodes.first.id : null;
    }
    notifyListeners();
    await _persist();
    if (affectedSelected && _isConnected) {
      if (_selectedNodeId == null &&
          _settings.routingMode != GlobalRoutingMode.direct) {
        await disconnect();
      } else {
        await connect();
      }
    }
  }

  /// 单独测速指定节点并原地刷新延迟。
  Future<int> testSingleNode(String nodeId) async {
    final node = findNodeById(nodeId);
    if (node == null || _testingNodeIds.contains(nodeId)) return -1;
    _testingNodeIds.add(nodeId);
    notifyListeners();
    try {
      final ms = await LatencyTester.tcpPing(node.server, node.port);
      final idx = _nodes.indexWhere((n) => n.id == nodeId);
      if (idx != -1) {
        _nodes[idx] = _nodes[idx].copyWith(latencyMs: ms);
        await _persist();
      }
      return ms;
    } finally {
      _testingNodeIds.remove(nodeId);
      notifyListeners();
    }
  }

  /// 并发测试所有节点的 TCP 连通性延迟。
  Future<void> testAllNodes() async {
    if (_isTestingAll || _nodes.isEmpty) return;
    _isTestingAll = true;
    notifyListeners();
    try {
      await LatencyTester.testAllNodes(
        List<ProxyNode>.from(_nodes),
        onResult: (nodeId, latencyMs) {
          final idx = _nodes.indexWhere((n) => n.id == nodeId);
          if (idx != -1) {
            _nodes[idx] = _nodes[idx].copyWith(latencyMs: latencyMs);
            notifyListeners();
          }
        },
      );
      await _persist();
    } finally {
      _isTestingAll = false;
      notifyListeners();
    }
  }

  /// 连接状态下测试通过本地代理的真连接延迟。
  Future<void> testRealDelay() async {
    if (!_isConnected || _isTestingRealDelay) return;
    _isTestingRealDelay = true;
    notifyListeners();
    try {
      _realDelayMs = await LatencyTester.testRealProxyDelay(
        _settings.mixedPort,
        _settings.testUrl,
      );
    } finally {
      _isTestingRealDelay = false;
      notifyListeners();
    }
  }

  /// 添加分流规则。
  Future<void> addRule(RoutingRule rule) async {
    _rules = [..._rules, rule];
    notifyListeners();
    await _persist();
    await _restartIfConnected();
  }

  /// 切换单条规则启用状态。
  Future<void> toggleRule(String ruleId, bool enabled) async {
    _rules = [
      for (final r in _rules)
        if (r.id == ruleId) r.copyWith(enabled: enabled) else r,
    ];
    notifyListeners();
    await _persist();
    await _restartIfConnected();
  }

  /// 删除分流规则。
  Future<void> deleteRule(String ruleId) async {
    _rules = _rules.where((r) => r.id != ruleId).toList();
    notifyListeners();
    await _persist();
    await _restartIfConnected();
  }

  /// 恢复默认分流规则预设。
  Future<void> resetRulesToPreset() async {
    _rules = RoutingRule.defaultPreset();
    notifyListeners();
    await _persist();
    await _restartIfConnected();
  }

  /// 添加一条演示用示例节点，便于快速预览界面效果。
  Future<void> addSampleNodes() async {
    const samples = '''
vless://11111111-1111-1111-1111-111111111111@demo-hk.example.com:443?encryption=none&security=tls&sni=demo-hk.example.com&type=ws&path=%2Fws#香港-演示节点-01
trojan://demo-pass@demo-jp.example.com:443?sni=demo-jp.example.com#日本-演示节点-02
hysteria2://demo-pass@demo-sg.example.com:443?sni=demo-sg.example.com#新加坡-演示节点-03
''';
    await importNodesText(samples, group: '示例分组');
  }

  String _guessSubName(String url) {
    try {
      final uri = Uri.parse(url);
      return uri.host.isNotEmpty ? uri.host : '未命名订阅';
    } catch (_) {
      return '未命名订阅';
    }
  }

  /// 应用退出前安全清理内核进程与系统代理。
  Future<void> shutdown() async {
    _traffic.stop();
    await _core.stop(managedPorts: {_settings.mixedPort});
    _isConnected = false;
  }

  @override
  void dispose() {
    _logThrottleTimer?.cancel();
    _logSub?.cancel();
    _exitSub?.cancel();
    _trafficSub?.cancel();
    themeModeNotifier.dispose();
    trafficNotifier.dispose();
    logVersionNotifier.dispose();
    _traffic.dispose();
    _core.dispose();
    super.dispose();
  }
}
