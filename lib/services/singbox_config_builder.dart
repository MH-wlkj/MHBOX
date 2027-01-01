import 'dart:convert';

import '../models/app_settings.dart';
import '../models/proxy_node.dart';
import '../models/routing_rule.dart';
import 'rule_set_service.dart';

/// sing-box v1.14+ 配置文件生成器。
/// 严格采用模块化 DNS server 格式与 route action（sniff/reject/hijack-dns）及本地 .srs 规则集。
class SingBoxConfigBuilder {
  /// 生成 sing-box 配置对象。
  static Map<String, dynamic> build({
    ProxyNode? selectedNode,
    List<ProxyNode> allNodes = const [],
    required AppSettings settings,
    required List<RoutingRule> rules,
    RuleSetPaths? ruleSetPaths,
    String? logFilePath,
    bool isAndroidVpn = false,
  }) {
    final isTun = !isAndroidVpn && settings.tunMode;
    final enableRuleRouting = settings.routingMode == GlobalRoutingMode.config;
    final useProxyOutbound =
        selectedNode != null && settings.routingMode != GlobalRoutingMode.direct;
    final useCnRuleSets = enableRuleRouting &&
        settings.bypassCn &&
        useProxyOutbound &&
        (ruleSetPaths?.isReady ?? false);

    final dnsServers = <Map<String, dynamic>>[
      {
        'tag': 'dns_local',
        'type': 'udp',
        'server': '223.5.5.5',
      },
    ];
    if (useProxyOutbound) {
      dnsServers.add({
        'tag': 'dns_remote',
        'type': 'https',
        'server': '1.1.1.1',
        'detour': 'proxy',
      });
    }

    final dnsRules = <Map<String, dynamic>>[];
    if (enableRuleRouting && useProxyOutbound) {
      _appendUserDnsRules(dnsRules, rules);
      if (useCnRuleSets) {
        dnsRules.add({
          'rule_set': ['geosite-private', 'geosite-cn'],
          'server': 'dns_local',
        });
      }
    }

    final inbounds = <Map<String, dynamic>>[
      {
        'type': 'mixed',
        'tag': 'mixed-in',
        'listen': '127.0.0.1',
        'listen_port': settings.mixedPort,
      },
    ];
    if (isTun) {
      inbounds.add({
        'type': 'tun',
        'tag': 'tun-in',
        'interface_name': 'MHBOX-tun',
        'address': ['172.19.0.1/30'],
        'mtu': settings.tunMtu,
        'auto_route': true,
        'strict_route': settings.tunStrictRoute,
        'stack': settings.tunStack.name,
        'route_exclude_address': [
          '127.0.0.0/8',
          '10.0.0.0/8',
          '172.16.0.0/12',
          '192.168.0.0/16',
        ],
      });
    }

    final outbounds = <Map<String, dynamic>>[];
    if (useProxyOutbound) {
      final chain = _resolveDetourChain(selectedNode, allNodes);
      // 先输出各跳前置代理 outbound（chain_0 -> chain_1 -> ...），最后输出落地节点 proxy
      for (var i = 0; i < chain.length - 1; i++) {
        final detourTag = i > 0 ? 'chain_${i - 1}' : null;
        outbounds.add(
          _buildProxyOutbound(
            chain[i],
            tag: 'chain_$i',
            detourTag: detourTag,
          ),
        );
      }
      final lastDetour = chain.length > 1 ? 'chain_${chain.length - 2}' : null;
      outbounds.add(
        _buildProxyOutbound(
          selectedNode,
          tag: 'proxy',
          detourTag: lastDetour,
        ),
      );
    }
    outbounds.add({
      'type': 'direct',
      'tag': 'direct',
    });

    final routeRules = <Map<String, dynamic>>[
      {'action': 'sniff'},
      if (isTun || isAndroidVpn) {'protocol': 'dns', 'action': 'hijack-dns'},
    ];

    // 规则优先级：用户自定义规则 > 私有 IP > 内置中国大陆规则集 > 代理兜底
    if (enableRuleRouting) {
      _appendUserRules(routeRules, rules, hasProxy: useProxyOutbound);
    }

    routeRules.add({
      'ip_is_private': true,
      'outbound': 'direct',
    });

    final routeRuleSets = <Map<String, dynamic>>[];
    if (useCnRuleSets && ruleSetPaths != null) {
      routeRuleSets.addAll([
        {
          'tag': 'geosite-private',
          'type': 'local',
          'format': 'binary',
          'path': ruleSetPaths.geositePrivate!.replaceAll('\\', '/'),
        },
        {
          'tag': 'geosite-cn',
          'type': 'local',
          'format': 'binary',
          'path': ruleSetPaths.geositeCn!.replaceAll('\\', '/'),
        },
        {
          'tag': 'geoip-cn',
          'type': 'local',
          'format': 'binary',
          'path': ruleSetPaths.geoipCn!.replaceAll('\\', '/'),
        },
      ]);
      routeRules.add({
        'rule_set': ['geosite-private', 'geosite-cn', 'geoip-cn'],
        'outbound': 'direct',
      });
    }

    final finalOutbound = useProxyOutbound ? 'proxy' : 'direct';

    final route = <String, dynamic>{
      if (isTun) 'auto_detect_interface': true,
      'default_domain_resolver': 'dns_local',
      if (routeRuleSets.isNotEmpty) 'rule_set': routeRuleSets,
      'rules': routeRules,
      'final': finalOutbound,
    };

    final dns = <String, dynamic>{
      'servers': dnsServers,
      if (dnsRules.isNotEmpty) 'rules': dnsRules,
      'final': useProxyOutbound ? 'dns_remote' : 'dns_local',
      if (isAndroidVpn) 'strategy': 'ipv4_only',
    };

    return {
      'log': {
        'level': settings.verboseLog ? 'info' : 'warn',
        if (logFilePath != null && logFilePath.trim().isNotEmpty)
          'output': logFilePath.replaceAll('\\', '/'),
        'timestamp': true,
      },
      'dns': dns,
      'inbounds': inbounds,
      'outbounds': outbounds,
      'route': route,
      'experimental': {
        'clash_api': {
          'external_controller': '127.0.0.1:${settings.clashApiPort}',
        },
      },
    };
  }

  /// 生成格式化后的 JSON 字符串。
  static String buildJson({
    ProxyNode? selectedNode,
    List<ProxyNode> allNodes = const [],
    required AppSettings settings,
    required List<RoutingRule> rules,
    RuleSetPaths? ruleSetPaths,
    String? logFilePath,
    bool isAndroidVpn = false,
  }) {
    final map = build(
      selectedNode: selectedNode,
      allNodes: allNodes,
      settings: settings,
      rules: rules,
      ruleSetPaths: ruleSetPaths,
      logFilePath: logFilePath,
      isAndroidVpn: isAndroidVpn,
    );
    return const JsonEncoder.withIndent('  ').convert(map);
  }

  /// 沿 detourNodeId 反向追溯整条链式代理链路（最多 4 跳前置，防环路）。
  /// 返回有序列表 [第一跳前置, ..., 最终落地节点]。
  static List<ProxyNode> _resolveDetourChain(
    ProxyNode selected,
    List<ProxyNode> allNodes,
  ) {
    final chain = <ProxyNode>[selected];
    final visited = <String>{selected.id};
    String? currentDetourId = selected.detourNodeId;
    while (currentDetourId != null &&
        currentDetourId.isNotEmpty &&
        chain.length < 5) {
      if (visited.contains(currentDetourId)) break;
      ProxyNode? prev;
      for (final n in allNodes) {
        if (n.id == currentDetourId) {
          prev = n;
          break;
        }
      }
      if (prev == null) break;
      visited.add(prev.id);
      chain.insert(0, prev);
      currentDetourId = prev.detourNodeId;
    }
    return chain;
  }

  /// 将用户自定义域名规则同步映射为 DNS 分流规则，防止国内外 DNS 污染。
  static void _appendUserDnsRules(
    List<Map<String, dynamic>> target,
    List<RoutingRule> rules,
  ) {
    for (final rule in rules) {
      if (!rule.enabled || rule.type == RuleType.ipCidr) continue;
      final value = RoutingRule.normalizeValue(rule.type, rule.value);
      if (value.isEmpty) continue;
      if (rule.policy == RulePolicy.direct) {
        target.add({
          rule.type.singBoxField: [value],
          'server': 'dns_local',
        });
      } else if (rule.policy == RulePolicy.proxy) {
        target.add({
          rule.type.singBoxField: [value],
          'server': 'dns_remote',
        });
      }
    }
  }

  /// 添加用户自定义路由规则（优先级高于内置规则集）。
  static void _appendUserRules(
    List<Map<String, dynamic>> target,
    List<RoutingRule> rules, {
    required bool hasProxy,
  }) {
    for (final rule in rules) {
      if (!rule.enabled) continue;
      final value = RoutingRule.normalizeValue(rule.type, rule.value);
      if (value.isEmpty) continue;
      if (rule.policy == RulePolicy.proxy && !hasProxy) continue;

      final entry = <String, dynamic>{
        rule.type.singBoxField: [value],
      };

      switch (rule.policy) {
        case RulePolicy.reject:
          entry['action'] = 'reject';
        case RulePolicy.direct:
          entry['outbound'] = 'direct';
        case RulePolicy.proxy:
          entry['outbound'] = 'proxy';
      }
      target.add(entry);
    }
  }

  /// 将 ProxyNode 转换为对应的 sing-box outbound 对象（支持链式 detour）。
  static Map<String, dynamic> _buildProxyOutbound(
    ProxyNode node, {
    String tag = 'proxy',
    String? detourTag,
  }) {
    final p = node.params;
    final hasDetour = detourTag != null && detourTag.isNotEmpty;
    switch (node.protocol) {
      case ProxyProtocol.vless:
        final out = <String, dynamic>{
          'type': 'vless',
          'tag': tag,
          'server': node.server,
          'server_port': node.port,
          'uuid': (p['uuid'] ?? '').toString(),
          if (hasDetour) 'detour': detourTag,
        };
        var flow = (p['flow'] ?? '').toString().trim();
        if (flow.endsWith('-udp443')) {
          flow = flow.substring(0, flow.length - '-udp443'.length);
        }
        if (flow.isNotEmpty) {
          out['flow'] = flow;
        }
        final tls = _buildTls(node, forceEnable: p['security'] == 'tls' || p['security'] == 'reality');
        if (tls != null) out['tls'] = tls;
        final transport = _buildTransport(p);
        if (transport != null) out['transport'] = transport;
        return out;

      case ProxyProtocol.vmess:
        final out = <String, dynamic>{
          'type': 'vmess',
          'tag': tag,
          'server': node.server,
          'server_port': node.port,
          'uuid': (p['uuid'] ?? '').toString(),
          'security': ((p['security'] ?? '').toString().isNotEmpty)
              ? p['security'].toString()
              : 'auto',
          'alter_id': (p['alterId'] as num?)?.toInt() ?? 0,
          if (hasDetour) 'detour': detourTag,
        };
        final tls = _buildTls(node, forceEnable: p['tls'] == 'tls');
        if (tls != null) out['tls'] = tls;
        final net = (p['net'] ?? 'tcp').toString();
        final transport = _buildTransport({...p, 'type': net});
        if (transport != null) out['transport'] = transport;
        return out;

      case ProxyProtocol.trojan:
        final out = <String, dynamic>{
          'type': 'trojan',
          'tag': tag,
          'server': node.server,
          'server_port': node.port,
          'password': (p['password'] ?? '').toString(),
          if (hasDetour) 'detour': detourTag,
        };
        final tls = _buildTls(node, forceEnable: true);
        if (tls != null) out['tls'] = tls;
        final transport = _buildTransport(p);
        if (transport != null) out['transport'] = transport;
        return out;

      case ProxyProtocol.shadowsocks:
        return {
          'type': 'shadowsocks',
          'tag': tag,
          'server': node.server,
          'server_port': node.port,
          'method': (p['method'] ?? 'aes-256-gcm').toString(),
          'password': (p['password'] ?? '').toString(),
          if (hasDetour) 'detour': detourTag,
        };

      case ProxyProtocol.hysteria2:
        final out = <String, dynamic>{
          'type': 'hysteria2',
          'tag': tag,
          'server': node.server,
          'server_port': node.port,
          'password': (p['password'] ?? '').toString(),
          if (hasDetour) 'detour': detourTag,
          'tls': {
            'enabled': true,
            if ((p['sni'] ?? '').toString().isNotEmpty)
              'server_name': p['sni'].toString()
            else
              'server_name': node.server,
            if (p['insecure'] == true) 'insecure': true,
            if ((p['alpn'] ?? '').toString().isNotEmpty)
              'alpn': p['alpn']
                  .toString()
                  .split(',')
                  .map((e) => e.trim())
                  .where((e) => e.isNotEmpty)
                  .toList(),
          },
        };
        final obfs = (p['obfs'] ?? '').toString();
        final obfsPassword = (p['obfs-password'] ?? '').toString();
        if (obfs.isNotEmpty && obfsPassword.isNotEmpty) {
          out['obfs'] = {
            'type': obfs,
            'password': obfsPassword,
          };
        }
        return out;

      case ProxyProtocol.socks5:
        final username = (p['username'] ?? '').toString();
        final password = (p['password'] ?? '').toString();
        return {
          'type': 'socks',
          'version': '5',
          'tag': tag,
          'server': node.server,
          'server_port': node.port,
          if (username.isNotEmpty) 'username': username,
          if (password.isNotEmpty) 'password': password,
          if (hasDetour) 'detour': detourTag,
        };
    }
  }

  static Map<String, dynamic>? _buildTls(
    ProxyNode node, {
    required bool forceEnable,
  }) {
    final p = node.params;
    final security = (p['security'] ?? '').toString().toLowerCase();
    final isReality = security == 'reality';
    if (!forceEnable && !isReality) return null;

    final sni = (p['sni'] ?? '').toString();
    final rawTransport = node.protocol == ProxyProtocol.vmess
        ? (p['net'] ?? 'tcp')
        : (p['type'] ?? 'tcp');
    final transportType = rawTransport.toString().toLowerCase();
    final wsHost = (p['host'] ?? '').toString();
    final effectiveSni = sni.isNotEmpty
        ? sni
        : ((transportType == 'ws' ||
                    transportType == 'grpc' ||
                    transportType == 'httpupgrade') &&
                wsHost.isNotEmpty
            ? wsHost
            : node.server);
    final tls = <String, dynamic>{
      'enabled': true,
      'server_name': effectiveSni,
    };

    if (p['allowInsecure'] == true) {
      tls['insecure'] = true;
    }

    if (transportType == 'ws' || transportType == 'httpupgrade') {
      // WebSocket/HTTPUpgrade 必须使用 HTTP/1.1，若携带 h2 或走 uTLS 默认 h2 会导致服务端断开 EOF
      tls['alpn'] = ['http/1.1'];
    } else if (transportType == 'grpc') {
      // gRPC 必须使用 HTTP/2
      tls['alpn'] = ['h2'];
    } else {
      final alpn = (p['alpn'] ?? '').toString();
      if (alpn.isNotEmpty) {
        tls['alpn'] = alpn
            .split(',')
            .map((e) => e.trim())
            .where((e) => e.isNotEmpty)
            .toList();
      }
    }

    final fp = (p['fp'] ?? '').toString().trim();
    if (fp.isNotEmpty) {
      tls['utls'] = {
        'enabled': true,
        'fingerprint': fp,
      };
    } else if (isReality) {
      // sing-box 要求启用 Reality 时必须开启 uTLS
      tls['utls'] = {
        'enabled': true,
        'fingerprint': 'chrome',
      };
    }

    if (isReality) {
      final pbk = (p['pbk'] ?? '').toString();
      final sid = (p['sid'] ?? '').toString();
      if (pbk.isNotEmpty) {
        tls['reality'] = {
          'enabled': true,
          'public_key': pbk,
          if (sid.isNotEmpty) 'short_id': sid,
        };
      }
    }

    return tls;
  }

  static Map<String, dynamic>? _buildTransport(Map<String, dynamic> p) {
    final type = (p['type'] ?? 'tcp').toString().toLowerCase();
    final path = (p['path'] ?? '').toString();
    final host = (p['host'] ?? '').toString();

    if (type == 'ws') {
      final ws = <String, dynamic>{
        'type': 'ws',
        'path': path.isNotEmpty ? path : '/',
      };
      if (host.isNotEmpty) {
        ws['headers'] = {'Host': host};
      }
      return ws;
    }

    if (type == 'grpc') {
      final serviceName = (p['serviceName'] ?? path).toString();
      return {
        'type': 'grpc',
        'service_name': serviceName,
      };
    }

    if (type == 'httpupgrade') {
      final out = <String, dynamic>{
        'type': 'httpupgrade',
        'path': path.isNotEmpty ? path : '/',
      };
      if (host.isNotEmpty) {
        out['host'] = host;
      }
      return out;
    }

    return null;
  }
}
