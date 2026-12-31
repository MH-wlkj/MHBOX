import 'dart:convert';
import 'dart:io';

/// GitHub Release 更新信息。
class UpdateReleaseInfo {
  const UpdateReleaseInfo({
    required this.tagName,
    required this.version,
    required this.notes,
    required this.downloadUrl,
    required this.assetSize,
  });

  final String tagName;
  final String version;
  final String notes;
  final String downloadUrl;
  final int assetSize;
}

/// 跨平台 GitHub Releases 应用内检查更新与流式下载工具。
class AppUpdater {
  static const String latestReleaseApi =
      'https://api.github.com/repos/MH-wlkj/MHBOX/releases/latest';

  static List<int> _parseParts(String raw) {
    var s = raw.trim();
    if (s.startsWith('v') || s.startsWith('V')) {
      s = s.substring(1);
    }
    final cut = s.indexOf(RegExp(r'[-+]'));
    if (cut != -1) {
      s = s.substring(0, cut);
    }
    final parts = s
        .split('.')
        .map((e) => int.tryParse(e.trim()) ?? 0)
        .toList();
    while (parts.length < 3) {
      parts.add(0);
    }
    return parts;
  }

  /// 语义化版本号比较：远端 tag 是否严格高于当前版本。
  static bool isNewerVersion(String remoteTag, String currentVersion) {
    final r = _parseParts(remoteTag);
    final c = _parseParts(currentVersion);
    final len = r.length > c.length ? r.length : c.length;
    for (var i = 0; i < len; i++) {
      final rv = i < r.length ? r[i] : 0;
      final cv = i < c.length ? c[i] : 0;
      if (rv != cv) return rv > cv;
    }
    return false;
  }

  static Future<String> _fetchJson(String url, {int? proxyPort}) async {
    Future<String> request(int? port) async {
      final client = HttpClient()
        ..connectionTimeout = const Duration(seconds: 12);
      if (port != null && port > 0) {
        client.findProxy = (_) => 'PROXY 127.0.0.1:$port';
      }
      try {
        final req = await client
            .getUrl(Uri.parse(url))
            .timeout(const Duration(seconds: 12));
        req.headers.set('User-Agent', 'MHBOX/1.1');
        req.headers.set('Accept', 'application/vnd.github+json');
        final resp = await req.close().timeout(const Duration(seconds: 12));
        if (resp.statusCode < 200 || resp.statusCode >= 300) {
          throw StateError('HTTP ${resp.statusCode}');
        }
        return await resp
            .transform(utf8.decoder)
            .join()
            .timeout(const Duration(seconds: 12));
      } finally {
        client.close(force: true);
      }
    }

    if (proxyPort != null && proxyPort > 0) {
      try {
        return await request(proxyPort);
      } catch (_) {
        // 代理请求失败时自动回退直连
      }
    }
    return request(null);
  }

  /// 查询 GitHub Releases 最新版本并返回 Android APK 更新信息（无新版本返回 null）。
  static Future<UpdateReleaseInfo?> checkLatestApkRelease({
    required String currentVersion,
    int? proxyPort,
  }) async {
    final raw = await _fetchJson(latestReleaseApi, proxyPort: proxyPort);
    final decoded = jsonDecode(raw);
    if (decoded is! Map<String, dynamic>) {
      throw StateError('更新响应格式异常');
    }
    final tag = (decoded['tag_name'] ?? '').toString().trim();
    if (tag.isEmpty) return null;
    if (!isNewerVersion(tag, currentVersion)) return null;

    final assets = decoded['assets'];
    String? apkUrl;
    var apkSize = 0;
    if (assets is List) {
      for (final item in assets) {
        if (item is! Map) continue;
        final name = (item['name'] ?? '').toString().toLowerCase();
        final url = (item['browser_download_url'] ?? '').toString().trim();
        if (name.endsWith('.apk') && url.isNotEmpty) {
          apkUrl = url;
          apkSize = (item['size'] as num?)?.toInt() ?? 0;
          if (name.contains('arm64')) break;
        }
      }
    }
    if (apkUrl == null) return null;

    final version =
        (tag.startsWith('v') || tag.startsWith('V')) ? tag.substring(1) : tag;
    return UpdateReleaseInfo(
      tagName: tag,
      version: version,
      notes: (decoded['body'] ?? '').toString().trim(),
      downloadUrl: apkUrl,
      assetSize: apkSize,
    );
  }

  /// 流式下载 APK 至 [savePath]（自动原子替换并回调下载进度）。
  static Future<void> downloadApk({
    required String url,
    required String savePath,
    int? proxyPort,
    required void Function(int received, int total) onProgress,
  }) async {
    final targetFile = File(savePath);
    if (!await targetFile.parent.exists()) {
      await targetFile.parent.create(recursive: true);
    }
    final tmpFile = File('$savePath.tmp');

    Future<void> downloadOnce(int? port) async {
      final client = HttpClient()
        ..connectionTimeout = const Duration(seconds: 15);
      if (port != null && port > 0) {
        client.findProxy = (_) => 'PROXY 127.0.0.1:$port';
      }
      IOSink? sink;
      try {
        final req = await client
            .getUrl(Uri.parse(url))
            .timeout(const Duration(seconds: 20));
        req.followRedirects = true;
        req.maxRedirects = 8;
        req.headers.set('User-Agent', 'MHBOX/1.1');
        final resp = await req.close().timeout(const Duration(seconds: 30));
        if (resp.statusCode < 200 || resp.statusCode >= 300) {
          throw StateError('下载返回异常状态码 HTTP ${resp.statusCode}');
        }
        final total = resp.contentLength;
        sink = tmpFile.openWrite();
        var received = 0;
        var lastEmitBytes = 0;
        await for (final chunk in resp.timeout(const Duration(seconds: 60))) {
          sink.add(chunk);
          received += chunk.length;
          if (received - lastEmitBytes >= 128 * 1024 ||
              (total > 0 && received == total)) {
            lastEmitBytes = received;
            onProgress(received, total);
          }
        }
        await sink.flush();
        await sink.close();
        sink = null;
        if (received < 1024 * 1024) {
          throw StateError('下载的安装包过小，可能已损坏');
        }
      } catch (e) {
        await sink?.close().catchError((_) {});
        if (await tmpFile.exists()) {
          await tmpFile.delete().catchError((_) => tmpFile);
        }
        rethrow;
      } finally {
        client.close(force: true);
      }
    }

    if (proxyPort != null && proxyPort > 0) {
      try {
        await downloadOnce(proxyPort);
      } catch (_) {
        await downloadOnce(null);
      }
    } else {
      await downloadOnce(null);
    }

    if (await targetFile.exists()) {
      await targetFile.delete();
    }
    await tmpFile.rename(targetFile.path);
  }
}
