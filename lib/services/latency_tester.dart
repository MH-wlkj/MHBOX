import 'dart:async';
import 'dart:io';

import '../models/proxy_node.dart';

/// 节点连通性与真连接延迟测试工具。
class LatencyTester {
  /// 通过 TCP 握手测量节点延迟（毫秒），失败或超时返回 -1。
  static Future<int> tcpPing(
    String host,
    int port, {
    Duration timeout = const Duration(seconds: 3),
  }) async {
    final sw = Stopwatch()..start();
    Socket? socket;
    try {
      socket = await Socket.connect(host, port, timeout: timeout);
      sw.stop();
      return sw.elapsedMilliseconds;
    } catch (_) {
      return -1;
    } finally {
      socket?.destroy();
    }
  }

  /// 并发限流批量测速，每完成一个节点回调更新 UI。
  static Future<void> testAllNodes(
    List<ProxyNode> nodes, {
    int concurrency = 8,
    Duration timeout = const Duration(seconds: 3),
    required void Function(String nodeId, int latencyMs) onResult,
  }) async {
    if (nodes.isEmpty) return;
    var index = 0;

    Future<void> worker() async {
      while (index < nodes.length) {
        final current = nodes[index];
        index += 1;
        final ms = await tcpPing(current.server, current.port, timeout: timeout);
        onResult(current.id, ms);
      }
    }

    final workerCount =
        nodes.length < concurrency ? nodes.length : concurrency;
    await Future.wait(List.generate(workerCount, (_) => worker()));
  }

  /// 通过本地 HTTP 代理端口测量真实连接延迟（毫秒），失败返回 -1。
  static Future<int> testRealProxyDelay(
    int mixedPort,
    String testUrl, {
    Duration timeout = const Duration(seconds: 5),
  }) async {
    final client = HttpClient()
      ..connectionTimeout = timeout
      ..findProxy = (uri) => 'PROXY 127.0.0.1:$mixedPort';
    final sw = Stopwatch()..start();
    try {
      final request = await client.getUrl(Uri.parse(testUrl)).timeout(timeout);
      final response = await request.close().timeout(timeout);
      await response.drain<void>().timeout(timeout);
      sw.stop();
      if (response.statusCode >= 200 && response.statusCode < 400) {
        return sw.elapsedMilliseconds;
      }
      return -1;
    } catch (_) {
      return -1;
    } finally {
      client.close(force: true);
    }
  }
}
