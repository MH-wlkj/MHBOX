/// 路由规则匹配类型。
enum RuleType {
  domain,
  domainSuffix,
  domainKeyword,
  ipCidr;

  /// 类 Shadowrocket 的规则类型文本。
  String get label {
    switch (this) {
      case RuleType.domain:
        return 'DOMAIN';
      case RuleType.domainSuffix:
        return 'DOMAIN-SUFFIX';
      case RuleType.domainKeyword:
        return 'DOMAIN-KEYWORD';
      case RuleType.ipCidr:
        return 'IP-CIDR';
    }
  }

  /// 对应的 sing-box route rule 字段名。
  String get singBoxField {
    switch (this) {
      case RuleType.domain:
        return 'domain';
      case RuleType.domainSuffix:
        return 'domain_suffix';
      case RuleType.domainKeyword:
        return 'domain_keyword';
      case RuleType.ipCidr:
        return 'ip_cidr';
    }
  }

  static RuleType fromName(String value) {
    for (final t in RuleType.values) {
      if (t.name == value || t.label == value.toUpperCase()) return t;
    }
    return RuleType.domainSuffix;
  }
}

/// 规则命中的处理策略。
enum RulePolicy {
  proxy,
  direct,
  reject;

  String get label {
    switch (this) {
      case RulePolicy.proxy:
        return '代理';
      case RulePolicy.direct:
        return '直连';
      case RulePolicy.reject:
        return '拒绝';
    }
  }

  static RulePolicy fromName(String value) {
    for (final p in RulePolicy.values) {
      if (p.name == value) return p;
    }
    return RulePolicy.direct;
  }
}

/// 单条分流规则模型。
class RoutingRule {
  const RoutingRule({
    required this.id,
    required this.type,
    required this.value,
    required this.policy,
    this.enabled = true,
  });

  final String id;
  final RuleType type;
  final String value;
  final RulePolicy policy;
  final bool enabled;

  RoutingRule copyWith({
    String? id,
    RuleType? type,
    String? value,
    RulePolicy? policy,
    bool? enabled,
  }) {
    return RoutingRule(
      id: id ?? this.id,
      type: type ?? this.type,
      value: value ?? this.value,
      policy: policy ?? this.policy,
      enabled: enabled ?? this.enabled,
    );
  }

  Map<String, dynamic> toJson() {
    return {
      'id': id,
      'type': type.name,
      'value': value,
      'policy': policy.name,
      'enabled': enabled,
    };
  }

  factory RoutingRule.fromJson(Map<String, dynamic> json) {
    return RoutingRule(
      id: json['id'] as String? ?? '',
      type: RuleType.fromName(json['type'] as String? ?? 'domainSuffix'),
      value: json['value'] as String? ?? '',
      policy: RulePolicy.fromName(json['policy'] as String? ?? 'direct'),
      enabled: json['enabled'] as bool? ?? true,
    );
  }

  /// 规整规则值：IP 无掩码时自动补全 /32（IPv4）或 /128（IPv6），域名转小写。
  static String normalizeValue(RuleType type, String raw) {
    final trimmed = raw.trim();
    if (trimmed.isEmpty) return '';
    if (type == RuleType.ipCidr) {
      if (trimmed.contains('/')) return trimmed;
      return trimmed.contains(':') ? '$trimmed/128' : '$trimmed/32';
    }
    return trimmed.toLowerCase();
  }

  /// 默认自定义规则预设（国内域名/IP 已由内置 geosite-cn + geoip-cn 规则集完整覆盖）。
  static List<RoutingRule> defaultPreset() {
    return const [
      RoutingRule(
        id: 'preset_ad_sample',
        type: RuleType.domainSuffix,
        value: 'doubleclick.net',
        policy: RulePolicy.reject,
      ),
    ];
  }
}
