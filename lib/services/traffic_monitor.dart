import 'dart:async';
import 'dart:convert';
import 'dart:io';

/// 实时流量快照。
class TrafficSnapshot {
  const TrafficSnapshot({
    this.upBytesPerSec = 0,
    this.downBytesPerSec = 0,
    this.totalUpBytes = 0,
    this.totalDownBytes = 0,
  });

  final int upBytesPerSec;
  final int downBytesPerSec;
  final int totalUpBytes;
  final int totalDownBytes;
}

/// 通过 sing-box Clash API WebSocket 订阅实时速率与累计流量。
class TrafficMonitor {
  final StreamController<TrafficSnapshot> _controller =
      StreamController<TrafficSnapshot>.broadcast();

  Stream<TrafficSnapshot> get stream => _controller.stream;

  WebSocket? _socket;
  Timer? _reconnectTimer;
  bool _active = false;
  int _port = 17781;
  int _totalUp = 0;
  int _totalDown = 0;
  int _retryCount = 0;

  void start(int clashApiPort, {bool resetTotals = true}) {
    _stopConnection();
    _port = clashApiPort;
    _active = true;
    if (resetTotals) {
      _totalUp = 0;
      _totalDown = 0;
    }
    _retryCount = 0;
    _connect();
  }

  /// 仅暂停 WebSocket 监听与瞬时速率显示，保留累计上传/下载流量不清零。
  void pause() {
    _stopConnection();
    if (!_controller.isClosed) {
      _controller.add(TrafficSnapshot(
        upBytesPerSec: 0,
        downBytesPerSec: 0,
        totalUpBytes: _totalUp,
        totalDownBytes: _totalDown,
      ));
    }
  }

  /// 与底层 VPN 隧道统计对齐累计字节数（补齐退后台期间产生的流量）。
  void syncExternalTotals({
    required int totalUpBytes,
    required int totalDownBytes,
  }) {
    var changed = false;
    if (totalUpBytes > _totalUp) {
      _totalUp = totalUpBytes;
      changed = true;
    }
    if (totalDownBytes > _totalDown) {
      _totalDown = totalDownBytes;
      changed = true;
    }
    if (changed && !_controller.isClosed) {
      _controller.add(TrafficSnapshot(
        upBytesPerSec: 0,
        downBytesPerSec: 0,
        totalUpBytes: _totalUp,
        totalDownBytes: _totalDown,
      ));
    }
  }

  Future<void> _connect() async {
    if (!_active) return;
    try {
      final ws = await WebSocket.connect('ws://127.0.0.1:$_port/traffic')
          .timeout(const Duration(seconds: 3));
      if (!_active) {
        await ws.close();
        return;
      }
      _socket = ws;
      _retryCount = 0;
      ws.listen(
        (data) {
          try {
            final map = jsonDecode(data.toString());
            if (map is Map) {
              final up = (map['up'] as num?)?.toInt() ?? 0;
              final down = (map['down'] as num?)?.toInt() ?? 0;
              _totalUp += up;
              _totalDown += down;
              if (!_controller.isClosed) {
                _controller.add(TrafficSnapshot(
                  upBytesPerSec: up,
                  downBytesPerSec: down,
                  totalUpBytes: _totalUp,
                  totalDownBytes: _totalDown,
                ));
              }
            }
          } catch (_) {
            // 忽略单帧解析异常
          }
        },
        onDone: _scheduleReconnect,
        onError: (_) => _scheduleReconnect(),
        cancelOnError: true,
      );
    } catch (_) {
      _scheduleReconnect();
    }
  }

  void _scheduleReconnect() {
    _socket = null;
    if (!_active) return;
    _reconnectTimer?.cancel();
    // 首次失败快速重试一次，让刚启动内核时的速率条更快刷新
    final delay = _retryCount == 0
        ? const Duration(milliseconds: 400)
        : const Duration(seconds: 2);
    _retryCount += 1;
    _reconnectTimer = Timer(delay, _connect);
  }

  void _stopConnection() {
    _active = false;
    _reconnectTimer?.cancel();
    _reconnectTimer = null;
    _socket?.close();
    _socket = null;
  }

  void stop() {
    _stopConnection();
    _totalUp = 0;
    _totalDown = 0;
    if (!_controller.isClosed) {
      _controller.add(const TrafficSnapshot());
    }
  }

  void dispose() {
    stop();
    _controller.close();
  }

  /// 将字节数格式化为易读字符串（速率或总量）。
  static String formatBytes(int bytes) {
    if (bytes < 1024) return '$bytes B';
    if (bytes < 1024 * 1024) return '${(bytes / 1024).toStringAsFixed(1)} KB';
    if (bytes < 1024 * 1024 * 1024) {
      return '${(bytes / (1024 * 1024)).toStringAsFixed(2)} MB';
    }
    return '${(bytes / (1024 * 1024 * 1024)).toStringAsFixed(2)} GB';
  }
}
