import 'package:material_ui/material_ui.dart';

/// 支持的代理协议类型。
enum ProxyProtocol {
  vless,
  vmess,
  trojan,
  shadowsocks,
  hysteria2;

  /// 用于列表胶囊显示的简短标签。
  String get shortLabel {
    switch (this) {
      case ProxyProtocol.vless:
        return 'VLESS';
      case ProxyProtocol.vmess:
        return 'VMESS';
      case ProxyProtocol.trojan:
        return 'TROJAN';
      case ProxyProtocol.shadowsocks:
        return 'SS';
      case ProxyProtocol.hysteria2:
        return 'HY2';
    }
  }

  /// 协议对应的视觉区分色。
  Color get badgeColor {
    switch (this) {
      case ProxyProtocol.vless:
        return const Color(0xFF007AFF);
      case ProxyProtocol.vmess:
        return const Color(0xFF5856D6);
      case ProxyProtocol.trojan:
        return const Color(0xFF34C759);
      case ProxyProtocol.shadowsocks:
        return const Color(0xFFFF9500);
      case ProxyProtocol.hysteria2:
        return const Color(0xFFFF2D55);
    }
  }

  static ProxyProtocol fromName(String value) {
    final lower = value.toLowerCase();
    for (final p in ProxyProtocol.values) {
      if (p.name == lower) return p;
    }
    if (lower == 'ss') return ProxyProtocol.shadowsocks;
    if (lower == 'hy2') return ProxyProtocol.hysteria2;
    return ProxyProtocol.vless;
  }
}

/// 单个代理节点模型。
class ProxyNode {
  const ProxyNode({
    required this.id,
    required this.name,
    required this.protocol,
    required this.server,
    required this.port,
    this.group = '本地节点',
    this.rawUri = '',
    this.params = const {},
    this.latencyMs,
    required this.createdAt,
  });

  final String id;
  final String name;
  final ProxyProtocol protocol;
  final String server;
  final int port;
  final String group;
  final String rawUri;
  final Map<String, dynamic> params;

  /// 延迟（毫秒）：null 表示未测，-1 表示超时/失败，>=0 表示可用。
  final int? latencyMs;
  final DateTime createdAt;

  ProxyNode copyWith({
    String? id,
    String? name,
    ProxyProtocol? protocol,
    String? server,
    int? port,
    String? group,
    String? rawUri,
    Map<String, dynamic>? params,
    int? latencyMs,
    bool clearLatency = false,
    DateTime? createdAt,
  }) {
    return ProxyNode(
      id: id ?? this.id,
      name: name ?? this.name,
      protocol: protocol ?? this.protocol,
      server: server ?? this.server,
      port: port ?? this.port,
      group: group ?? this.group,
      rawUri: rawUri ?? this.rawUri,
      params: params ?? this.params,
      latencyMs: clearLatency ? null : (latencyMs ?? this.latencyMs),
      createdAt: createdAt ?? this.createdAt,
    );
  }

  Map<String, dynamic> toJson() {
    return {
      'id': id,
      'name': name,
      'protocol': protocol.name,
      'server': server,
      'port': port,
      'group': group,
      'rawUri': rawUri,
      'params': params,
      'latencyMs': latencyMs,
      'createdAt': createdAt.toIso8601String(),
    };
  }

  factory ProxyNode.fromJson(Map<String, dynamic> json) {
    return ProxyNode(
      id: json['id'] as String? ?? '',
      name: json['name'] as String? ?? '未命名节点',
      protocol: ProxyProtocol.fromName(json['protocol'] as String? ?? 'vless'),
      server: json['server'] as String? ?? '',
      port: (json['port'] as num?)?.toInt() ?? 443,
      group: json['group'] as String? ?? '本地节点',
      rawUri: json['rawUri'] as String? ?? '',
      params: Map<String, dynamic>.from(json['params'] as Map? ?? const {}),
      latencyMs: (json['latencyMs'] as num?)?.toInt(),
      createdAt: DateTime.tryParse(json['createdAt'] as String? ?? '') ??
          DateTime.now(),
    );
  }
}
