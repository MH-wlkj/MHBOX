import 'dart:io';
import 'dart:typed_data';

import 'package:http/http.dart' as http;

import 'android_vpn_service.dart';
import 'core_service.dart';

/// 本地中国大陆规则集（.srs 二进制格式）路径集合。
class RuleSetPaths {
  const RuleSetPaths({
    this.geositePrivate,
    this.geositeCn,
    this.geoipCn,
  });

  final String? geositePrivate;
  final String? geositeCn;
  final String? geoipCn;

  bool get isReady =>
      geositePrivate != null && geositeCn != null && geoipCn != null;

  static const RuleSetPaths empty = RuleSetPaths();
}

/// sing-box 官方二进制规则集解析与在线更新服务。
class RuleSetService {
  static const String filePrivate = 'geosite-private.srs';
  static const String fileCnSite = 'geosite-cn.srs';
  static const String fileCnIp = 'geoip-cn.srs';

  static const Map<String, String> remoteUrls = {
    filePrivate:
        'https://raw.githubusercontent.com/SagerNet/sing-geosite/rule-set/geosite-private.srs',
    fileCnSite:
        'https://raw.githubusercontent.com/SagerNet/sing-geosite/rule-set/geosite-cn.srs',
    fileCnIp:
        'https://raw.githubusercontent.com/SagerNet/sing-geoip/rule-set/geoip-cn.srs',
  };

  /// 按优先级定位规则集文件：用户更新目录 > 内置 core/rules > 开发目录回退。
  static Future<RuleSetPaths> resolvePaths({String? corePath}) async {
    if (Platform.isAndroid) {
      await AndroidSingBoxService.ensureBundledRuleSets();
    }
    final sep = Platform.pathSeparator;
    final dataDir = await WindowsSingBoxService.resolveDataDir();
    final candidateDirs = Platform.isAndroid
        ? <String>['${dataDir.path}${sep}rules']
        : <String>[
            '${dataDir.path}${sep}rules',
            if (corePath != null) '${File(corePath).parent.path}${sep}rules',
            '${File(Platform.resolvedExecutable).parent.path}${sep}core${sep}rules',
            r'D:\dev\projects\778proxy\core\windows\rules',
            '${Directory.current.path}${sep}core${sep}windows${sep}rules',
          ];

    String? findFile(String fileName) {
      for (final dir in candidateDirs) {
        final f = File('$dir$sep$fileName');
        if (f.existsSync() && f.lengthSync() > 100) {
          return f.path;
        }
      }
      return null;
    }

    return RuleSetPaths(
      geositePrivate: findFile(filePrivate),
      geositeCn: findFile(fileCnSite),
      geoipCn: findFile(fileCnIp),
    );
  }

  /// 获取当前生效规则集（以 geosite-cn.srs 为准）的最后修改时间。
  static Future<DateTime?> getLastUpdatedTime({String? corePath}) async {
    final paths = await resolvePaths(corePath: corePath);
    final target = paths.geositeCn;
    if (target == null) return null;
    try {
      return await File(target).lastModified();
    } catch (_) {
      return null;
    }
  }

  static Future<Uint8List> _downloadBytes(
    String url, {
    int? proxyPort,
  }) async {
    Future<Uint8List> viaProxy(int port) async {
      final client = HttpClient()
        ..connectionTimeout = const Duration(seconds: 15)
        ..findProxy = (_) => 'PROXY 127.0.0.1:$port';
      try {
        final req = await client
            .getUrl(Uri.parse(url))
            .timeout(const Duration(seconds: 20));
        req.headers.set('User-Agent', 'MHBOX/1.0');
        final resp = await req.close().timeout(const Duration(seconds: 20));
        if (resp.statusCode < 200 || resp.statusCode >= 300) {
          throw StateError('HTTP ${resp.statusCode}');
        }
        final builder = BytesBuilder(copy: false);
        await for (final chunk in resp.timeout(const Duration(seconds: 20))) {
          builder.add(chunk);
        }
        return builder.takeBytes();
      } finally {
        client.close(force: true);
      }
    }

    if (proxyPort != null) {
      try {
        return await viaProxy(proxyPort);
      } catch (_) {
        // 代理下载失败时自动回退直连
      }
    }

    final resp = await http
        .get(Uri.parse(url), headers: {'User-Agent': 'MHBOX/1.0'})
        .timeout(const Duration(seconds: 20));
    if (resp.statusCode < 200 || resp.statusCode >= 300) {
      throw StateError('HTTP ${resp.statusCode}');
    }
    return resp.bodyBytes;
  }

  /// 从官方 GitHub 仓库下载最新规则集并原子替换到用户数据目录。
  /// 若传入 [proxyPort] 则优先经由本地代理下载，失败自动回退直连。
  static Future<RuleSetPaths> updateFromRemote({int? proxyPort}) async {
    final sep = Platform.pathSeparator;
    final dataDir = await WindowsSingBoxService.resolveDataDir();
    final rulesDir = Directory('${dataDir.path}${sep}rules');
    if (!await rulesDir.exists()) {
      await rulesDir.create(recursive: true);
    }

    final downloaded = <String, String>{};
    for (final entry in remoteUrls.entries) {
      final fileName = entry.key;
      final url = entry.value;
      final bytes = await _downloadBytes(url, proxyPort: proxyPort).catchError(
        (Object e) {
          final msg = e is StateError ? e.message : '$e';
          throw StateError('下载 $fileName 失败：$msg');
        },
      );
      if (bytes.length <= 100) {
        throw StateError('下载的 $fileName 文件异常（过小）');
      }
      final tmpFile = File('${rulesDir.path}$sep$fileName.tmp');
      final finalFile = File('${rulesDir.path}$sep$fileName');
      await tmpFile.writeAsBytes(bytes, flush: true);
      if (await finalFile.exists()) {
        await finalFile.delete();
      }
      await tmpFile.rename(finalFile.path);
      downloaded[fileName] = finalFile.path;
    }

    return RuleSetPaths(
      geositePrivate: downloaded[filePrivate],
      geositeCn: downloaded[fileCnSite],
      geoipCn: downloaded[fileCnIp],
    );
  }
}
