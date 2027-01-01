import 'dart:convert';

import '../models/proxy_node.dart';

/// 节点分享链接与订阅文本解析器。
/// 支持 VLESS、VMess、Trojan、Shadowsocks、Hysteria2 及 Base64 编码订阅。
class UriParser {
  static int _idCounter = 0;

  static String _nextId() {
    _idCounter += 1;
    return 'node_${DateTime.now().microsecondsSinceEpoch}_$_idCounter';
  }

  /// 批量解析剪贴板或订阅文本中的多个节点。
  static List<ProxyNode> parseMany(
    String rawText, {
    String group = '本地节点',
  }) {
    final trimmed = rawText.trim();
    if (trimmed.isEmpty) return const [];

    String content = trimmed;
    // 若整体不含协议头，则尝试按 Base64 解码为多行 URI
    if (!content.contains('://')) {
      final decoded = _tryDecodeBase64(content);
      if (decoded != null && decoded.contains('://')) {
        content = decoded;
      }
    }

    final lines = content
        .split(RegExp(r'[\r\n]+'))
        .map((e) => e.trim())
        .where((e) => e.isNotEmpty);

    final nodes = <ProxyNode>[];
    for (final line in lines) {
      final node = parseSingle(line, group: group);
      if (node != null) {
        nodes.add(node);
      }
    }
    return nodes;
  }

  /// 解析单条代理分享链接或 SOCKS5 IP:端口:用户名:密码。
  static ProxyNode? parseSingle(
    String rawUri, {
    String group = '本地节点',
  }) {
    final uri = rawUri.trim();
    final lower = uri.toLowerCase();
    try {
      if (lower.startsWith('vless://')) {
        return _parseVless(uri, group);
      } else if (lower.startsWith('vmess://')) {
        return _parseVmess(uri, group);
      } else if (lower.startsWith('trojan://')) {
        return _parseTrojan(uri, group);
      } else if (lower.startsWith('ss://')) {
        return _parseShadowsocks(uri, group);
      } else if (lower.startsWith('hysteria2://') || lower.startsWith('hy2://')) {
        return _parseHysteria2(uri, group);
      } else {
        return parseSocks5Line(uri, group: group);
      }
    } catch (_) {
      return null;
    }
  }

  /// 解析 IP:端口:用户名:密码、IP:端口 或 socks5://... 格式，返回字段映射。
  static Map<String, dynamic>? parseSocks5Spec(String raw) {
    final t = raw.trim();
    if (t.isEmpty) return null;
    final lower = t.toLowerCase();
    if (lower.startsWith('socks5://') || lower.startsWith('socks://')) {
      try {
        final u = Uri.parse(t);
        final host = _cleanHost(u.host);
        final port = u.hasPort ? u.port : 1080;
        if (host.isEmpty || port < 1 || port > 65535) return null;
        var username = '';
        var password = '';
        if (u.userInfo.isNotEmpty) {
          var cred = Uri.decodeComponent(u.userInfo);
          var colon = cred.indexOf(':');
          if (colon < 0) {
            final dec = _tryDecodeBase64(cred);
            if (dec != null && dec.contains(':')) {
              cred = dec;
              colon = cred.indexOf(':');
            }
          }
          if (colon >= 0) {
            username = cred.substring(0, colon);
            password = cred.substring(colon + 1);
          } else {
            username = cred;
          }
        }
        return {
          'host': host,
          'port': port,
          'username': username,
          'password': password,
          'remark': _decodeFragment(u.fragment, ''),
        };
      } catch (_) {
        return null;
      }
    }

    if (t.contains('://')) return null;

    String host;
    String rest;
    if (t.startsWith('[')) {
      final close = t.indexOf(']');
      if (close < 0 || close + 1 >= t.length || t[close + 1] != ':') {
        return null;
      }
      host = t.substring(1, close).trim();
      rest = t.substring(close + 2);
    } else {
      final firstColon = t.indexOf(':');
      if (firstColon < 0) return null;
      host = t.substring(0, firstColon).trim();
      rest = t.substring(firstColon + 1);
    }
    if (host.isEmpty || RegExp(r'\s').hasMatch(host)) return null;

    final secondColon = rest.indexOf(':');
    final portStr = (secondColon < 0 ? rest : rest.substring(0, secondColon)).trim();
    if (!RegExp(r'^\d+$').hasMatch(portStr)) return null;
    final port = int.tryParse(portStr) ?? 0;
    if (port < 1 || port > 65535) return null;

    var username = '';
    var password = '';
    if (secondColon >= 0) {
      final auth = rest.substring(secondColon + 1);
      final thirdColon = auth.indexOf(':');
      if (thirdColon >= 0) {
        username = auth.substring(0, thirdColon);
        password = auth.substring(thirdColon + 1);
      } else {
        username = auth.trim();
      }
    }
    return {
      'host': host,
      'port': port,
      'username': username,
      'password': password,
      'remark': '',
    };
  }

  /// 将 SOCKS5 文本解析为 ProxyNode。
  static ProxyNode? parseSocks5Line(
    String rawLine, {
    String group = '本地节点',
  }) {
    final sp = parseSocks5Spec(rawLine);
    if (sp == null) return null;
    final host = sp['host'] as String;
    final port = sp['port'] as int;
    final username = sp['username'] as String;
    final password = sp['password'] as String;
    final remark = sp['remark'] as String;
    final formattedHost = host.contains(':') ? '[$host]' : host;
    final canonical = (username.isNotEmpty || password.isNotEmpty)
        ? '$formattedHost:$port:$username:$password'
        : '$formattedHost:$port';
    return ProxyNode(
      id: _nextId(),
      name: remark.isNotEmpty ? remark : 'SOCKS5 · $host:$port',
      protocol: ProxyProtocol.socks5,
      server: host,
      port: port,
      group: group,
      rawUri: canonical,
      params: {
        'username': username,
        'password': password,
      },
      createdAt: DateTime.now(),
    );
  }

  static ProxyNode? _parseVless(String rawUri, String group) {
    final parsed = Uri.parse(rawUri);
    final server = _cleanHost(parsed.host);
    final port = parsed.hasPort ? parsed.port : 443;
    final uuid = Uri.decodeComponent(parsed.userInfo);
    if (server.isEmpty || uuid.isEmpty) return null;

    final q = parsed.queryParameters;
    final name = _decodeFragment(parsed.fragment, '$server:$port');

    return ProxyNode(
      id: _nextId(),
      name: name,
      protocol: ProxyProtocol.vless,
      server: server,
      port: port,
      group: group,
      rawUri: rawUri,
      params: {
        'uuid': uuid,
        'security': (q['security'] ?? '').toLowerCase(),
        'sni': (q['sni']?.isNotEmpty == true) ? q['sni']! : (q['peer'] ?? ''),
        'fp': q['fp'] ?? '',
        'pbk': q['pbk'] ?? '',
        'sid': q['sid'] ?? '',
        'flow': _normalizeVlessFlow(q['flow'] ?? ''),
        'type': (q['type'] ?? 'tcp').toLowerCase(),
        'path': q['path'] ?? '',
        'host': q['host'] ?? '',
        'serviceName': q['serviceName'] ?? '',
        'alpn': q['alpn'] ?? '',
        'allowInsecure': _isTruthyParam(q['allowInsecure']) ||
            _isTruthyParam(q['insecure']),
      },
      createdAt: DateTime.now(),
    );
  }

  static ProxyNode? _parseVmess(String rawUri, String group) {
    final body = rawUri.substring('vmess://'.length).trim();
    final decoded = _tryDecodeBase64(body);
    if (decoded == null) return null;

    final map = jsonDecode(decoded);
    if (map is! Map) return null;

    final server = _cleanHost((map['add'] ?? '').toString().trim());
    final port = int.tryParse((map['port'] ?? '').toString()) ?? 443;
    final uuid = (map['id'] ?? '').toString().trim();
    if (server.isEmpty || uuid.isEmpty) return null;

    final ps = (map['ps'] ?? '').toString().trim();
    final name = ps.isNotEmpty ? ps : '$server:$port';
    final rawTls = (map['tls'] ?? '').toString().trim().toLowerCase();
    final normalizedTls =
        (rawTls == 'tls' || rawTls == '1' || rawTls == 'true') ? 'tls' : '';
    final insecureRaw = map['allowInsecure'] ?? map['skip-cert-verify'];
    final allowInsecure = insecureRaw == true ||
        insecureRaw?.toString() == '1' ||
        insecureRaw?.toString().toLowerCase() == 'true';

    return ProxyNode(
      id: _nextId(),
      name: name,
      protocol: ProxyProtocol.vmess,
      server: server,
      port: port,
      group: group,
      rawUri: rawUri,
      params: {
        'uuid': uuid,
        'alterId': int.tryParse((map['aid'] ?? '0').toString()) ?? 0,
        'security': (map['scy'] ?? 'auto').toString(),
        'net': (map['net'] ?? 'tcp').toString().toLowerCase(),
        'type': (map['type'] ?? 'none').toString(),
        'host': (map['host'] ?? '').toString(),
        'path': (map['path'] ?? '').toString(),
        'tls': normalizedTls,
        'sni': (map['sni'] ?? '').toString(),
        'alpn': (map['alpn'] ?? '').toString(),
        'fp': (map['fp'] ?? '').toString(),
        'allowInsecure': allowInsecure,
      },
      createdAt: DateTime.now(),
    );
  }

  static ProxyNode? _parseTrojan(String rawUri, String group) {
    final parsed = Uri.parse(rawUri);
    final server = _cleanHost(parsed.host);
    final port = parsed.hasPort ? parsed.port : 443;
    final password = Uri.decodeComponent(parsed.userInfo);
    if (server.isEmpty || password.isEmpty) return null;

    final q = parsed.queryParameters;
    final name = _decodeFragment(parsed.fragment, '$server:$port');

    return ProxyNode(
      id: _nextId(),
      name: name,
      protocol: ProxyProtocol.trojan,
      server: server,
      port: port,
      group: group,
      rawUri: rawUri,
      params: {
        'password': password,
        'security': (q['security'] ?? 'tls').toLowerCase(),
        'sni': (q['sni']?.isNotEmpty == true) ? q['sni']! : (q['peer'] ?? ''),
        'alpn': q['alpn'] ?? '',
        'fp': q['fp'] ?? '',
        'type': (q['type'] ?? 'tcp').toLowerCase(),
        'path': q['path'] ?? '',
        'host': q['host'] ?? '',
        'serviceName': q['serviceName'] ?? '',
        'allowInsecure': _isTruthyParam(q['allowInsecure']) ||
            _isTruthyParam(q['insecure']),
      },
      createdAt: DateTime.now(),
    );
  }

  static ProxyNode? _parseShadowsocks(String rawUri, String group) {
    String rest = rawUri.substring('ss://'.length);
    String fragment = '';
    final hashIndex = rest.indexOf('#');
    if (hashIndex != -1) {
      fragment = rest.substring(hashIndex + 1);
      rest = rest.substring(0, hashIndex);
    }

    // 去除可能存在的查询参数（例如 SIP002 plugin 参数）
    final queryIndex = rest.indexOf('?');
    if (queryIndex != -1) {
      rest = rest.substring(0, queryIndex);
    }

    String method;
    String password;
    String server;
    int port;

    if (rest.contains('@')) {
      // SIP002 格式：base64(method:password)@host:port 或 明文 method:password@host:port
      final atIndex = rest.lastIndexOf('@');
      final userPart = rest.substring(0, atIndex);
      final hostPart = rest.substring(atIndex + 1);

      final decodedUser = _tryDecodeBase64(Uri.decodeComponent(userPart)) ??
          Uri.decodeComponent(userPart);
      final colonUser = decodedUser.indexOf(':');
      if (colonUser == -1) return null;
      method = decodedUser.substring(0, colonUser);
      password = decodedUser.substring(colonUser + 1);

      final hostUri = Uri.parse('http://$hostPart');
      server = _cleanHost(hostUri.host);
      port = hostUri.hasPort ? hostUri.port : 8388;
    } else {
      // 旧版格式：base64(method:password@host:port)
      final decoded = _tryDecodeBase64(rest);
      if (decoded == null || !decoded.contains('@')) return null;
      final atIndex = decoded.lastIndexOf('@');
      final userPart = decoded.substring(0, atIndex);
      final hostPart = decoded.substring(atIndex + 1);

      final colonUser = userPart.indexOf(':');
      if (colonUser == -1) return null;
      method = userPart.substring(0, colonUser);
      password = userPart.substring(colonUser + 1);

      final hostUri = Uri.parse('http://$hostPart');
      server = _cleanHost(hostUri.host);
      port = hostUri.hasPort ? hostUri.port : 8388;
    }

    if (server.isEmpty || method.isEmpty) return null;
    final name = _decodeFragment(fragment, '$server:$port');

    return ProxyNode(
      id: _nextId(),
      name: name,
      protocol: ProxyProtocol.shadowsocks,
      server: server,
      port: port,
      group: group,
      rawUri: rawUri,
      params: {
        'method': method,
        'password': password,
      },
      createdAt: DateTime.now(),
    );
  }

  static ProxyNode? _parseHysteria2(String rawUri, String group) {
    final normalized = rawUri.toLowerCase().startsWith('hy2://')
        ? 'hysteria2://${rawUri.substring('hy2://'.length)}'
        : rawUri;
    final parsed = Uri.parse(normalized);
    final server = _cleanHost(parsed.host);
    final port = parsed.hasPort ? parsed.port : 443;
    final q = parsed.queryParameters;
    final password = parsed.userInfo.isNotEmpty
        ? Uri.decodeComponent(parsed.userInfo)
        : (q['auth'] ?? '');
    if (server.isEmpty || password.isEmpty) return null;

    final name = _decodeFragment(parsed.fragment, '$server:$port');

    return ProxyNode(
      id: _nextId(),
      name: name,
      protocol: ProxyProtocol.hysteria2,
      server: server,
      port: port,
      group: group,
      rawUri: rawUri,
      params: {
        'password': password,
        'sni': (q['sni']?.isNotEmpty == true) ? q['sni']! : (q['peer'] ?? ''),
        'insecure': _isTruthyParam(q['insecure']) ||
            _isTruthyParam(q['allowInsecure']),
        'obfs': q['obfs'] ?? '',
        'obfs-password': q['obfs-password'] ?? '',
        'alpn': q['alpn'] ?? '',
      },
      createdAt: DateTime.now(),
    );
  }

  static bool _isTruthyParam(String? raw) {
    if (raw == null) return false;
    final v = raw.trim().toLowerCase();
    return v == '1' || v == 'true';
  }

  /// sing-box 仅接受 xtls-rprx-vision，去除 Xray 专用的 -udp443 后缀。
  static String _normalizeVlessFlow(String raw) {
    final trimmed = raw.trim();
    if (trimmed.endsWith('-udp443')) {
      return trimmed.substring(0, trimmed.length - '-udp443'.length);
    }
    return trimmed;
  }

  /// 剥离 IPv6 地址首尾可能携带的方括号，防止 sing-box / Socket.connect 失败。
  static String _cleanHost(String host) {
    final trimmed = host.trim();
    if (trimmed.startsWith('[') && trimmed.endsWith(']') && trimmed.length > 2) {
      return trimmed.substring(1, trimmed.length - 1);
    }
    return trimmed;
  }

  static String _decodeFragment(String fragment, String fallback) {
    if (fragment.isEmpty) return fallback;
    try {
      final decoded = Uri.decodeComponent(fragment).trim();
      return decoded.isNotEmpty ? decoded : fallback;
    } catch (_) {
      return fragment.trim().isNotEmpty ? fragment.trim() : fallback;
    }
  }

  /// 兼容 URL-safe 和缺失 padding 的 Base64 解码。
  static String? _tryDecodeBase64(String input) {
    try {
      var normalized = input.replaceAll(RegExp(r'\s+'), '');
      normalized = normalized.replaceAll('-', '+').replaceAll('_', '/');
      final remainder = normalized.length % 4;
      if (remainder != 0) {
        normalized = normalized.padRight(normalized.length + (4 - remainder), '=');
      }
      final bytes = base64Decode(normalized);
      return utf8.decode(bytes);
    } catch (_) {
      return null;
    }
  }
}
