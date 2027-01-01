import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:proxy_778/models/app_settings.dart';
import 'package:proxy_778/models/proxy_node.dart';
import 'package:proxy_778/models/routing_rule.dart';
import 'package:proxy_778/services/app_updater.dart';
import 'package:proxy_778/services/core_service.dart';
import 'package:proxy_778/services/rule_set_service.dart';
import 'package:proxy_778/services/singbox_config_builder.dart';
import 'package:proxy_778/services/uri_parser.dart';
import 'package:proxy_778/services/windows_startup.dart';

void main() {
  const vlessRealityUri =
      'vless://11111111-1111-1111-1111-111111111111@vless.example.com:443'
      '?encryption=none&flow=xtls-rprx-vision&security=reality'
      '&sni=www.microsoft.com&fp=chrome'
      '&pbk=AbCdEfGhIjKlMnOpQrStUvWxYz0123456789abcdef0&sid=01234567'
      '#HK-Reality';

  final vmessJson = jsonEncode({
    'v': '2',
    'ps': 'JP-VMess',
    'add': 'vmess.example.com',
    'port': '443',
    'id': '22222222-2222-2222-2222-222222222222',
    'aid': '0',
    'scy': 'auto',
    'net': 'ws',
    'type': 'none',
    'host': 'cdn.example.com',
    'path': '/ray',
    'tls': 'tls',
    'sni': 'cdn.example.com',
  });
  final vmessUri = 'vmess://${base64Encode(utf8.encode(vmessJson))}';

  const trojanUri =
      'trojan://secret-pass@trojan.example.com:443?sni=trojan.example.com#SG-Trojan';

  final ssUserB64 = base64Encode(utf8.encode('aes-256-gcm:ss-pass'));
  final ssSip002Uri = 'ss://$ssUserB64@ss.example.com:8388#US-SS';

  final ssLegacyB64 =
      base64Encode(utf8.encode('chacha20-ietf-poly1305:legacy-pass@ss2.example.com:9000'));
  final ssLegacyUri = 'ss://$ssLegacyB64#Legacy-SS';

  const hy2Uri =
      'hysteria2://hy2-pass@hy2.example.com:8443?sni=hy2.example.com&obfs=salamander&obfs-password=obfs-pass#KR-HY2';

  group('UriParser 协议解析', () {
    test('正确解析 VLESS Reality 链接', () {
      final node = UriParser.parseSingle(vlessRealityUri);
      expect(node, isNotNull);
      expect(node!.protocol, ProxyProtocol.vless);
      expect(node.name, 'HK-Reality');
      expect(node.server, 'vless.example.com');
      expect(node.port, 443);
      expect(node.params['security'], 'reality');
      expect(node.params['pbk'], 'AbCdEfGhIjKlMnOpQrStUvWxYz0123456789abcdef0');
      expect(node.params['sid'], '01234567');
      expect(node.params['flow'], 'xtls-rprx-vision');
    });

    test('正确解析 VMess WS+TLS 链接', () {
      final node = UriParser.parseSingle(vmessUri);
      expect(node, isNotNull);
      expect(node!.protocol, ProxyProtocol.vmess);
      expect(node.name, 'JP-VMess');
      expect(node.server, 'vmess.example.com');
      expect(node.params['net'], 'ws');
      expect(node.params['path'], '/ray');
      expect(node.params['tls'], 'tls');
    });

    test('正确解析 Trojan 链接', () {
      final node = UriParser.parseSingle(trojanUri);
      expect(node, isNotNull);
      expect(node!.protocol, ProxyProtocol.trojan);
      expect(node.name, 'SG-Trojan');
      expect(node.params['password'], 'secret-pass');
      expect(node.params['sni'], 'trojan.example.com');
    });

    test('正确解析 Shadowsocks SIP002 与旧版格式', () {
      final sip = UriParser.parseSingle(ssSip002Uri);
      expect(sip, isNotNull);
      expect(sip!.protocol, ProxyProtocol.shadowsocks);
      expect(sip.name, 'US-SS');
      expect(sip.params['method'], 'aes-256-gcm');
      expect(sip.params['password'], 'ss-pass');

      final legacy = UriParser.parseSingle(ssLegacyUri);
      expect(legacy, isNotNull);
      expect(legacy!.name, 'Legacy-SS');
      expect(legacy.server, 'ss2.example.com');
      expect(legacy.port, 9000);
      expect(legacy.params['method'], 'chacha20-ietf-poly1305');
    });

    test('正确解析 Hysteria2 链接', () {
      final node = UriParser.parseSingle(hy2Uri);
      expect(node, isNotNull);
      expect(node!.protocol, ProxyProtocol.hysteria2);
      expect(node.name, 'KR-HY2');
      expect(node.params['obfs'], 'salamander');
      expect(node.params['obfs-password'], 'obfs-pass');
    });

    test('正确解析 Base64 编码多行订阅', () {
      final plain = [
        vlessRealityUri,
        vmessUri,
        trojanUri,
        ssSip002Uri,
        hy2Uri,
      ].join('\n');
      final subBody = base64Encode(utf8.encode(plain));
      final nodes = UriParser.parseMany(subBody, group: '测试订阅');
      expect(nodes.length, 5);
      expect(nodes.every((n) => n.group == '测试订阅'), isTrue);
    });
  });

  group('SingBoxConfigBuilder 实测校验 (sing-box v1.14.13)', () {
    const coreExe = r'D:\dev\projects\778proxy\core\windows\sing-box.exe';

    Future<void> verifyWithCore(String json, String caseName) async {
      final file = File(coreExe);
      expect(
        file.existsSync(),
        isTrue,
        reason: '未找到 sing-box.exe: $coreExe',
      );
      final tmpDir = await Directory.systemTemp.createTemp('sb_check_778_');
      final cfgFile = File('${tmpDir.path}${Platform.pathSeparator}config.json');
      try {
        await cfgFile.writeAsString(json, flush: true);
        final res = await Process.run(coreExe, ['check', '-c', cfgFile.path]);
        expect(
          res.exitCode,
          0,
          reason: '$caseName 校验失败:\nstdout=${res.stdout}\nstderr=${res.stderr}',
        );
      } finally {
        await tmpDir.delete(recursive: true);
      }
    }

    test('5 种协议 outbound 与 3 种全局路由模式均通过 sing-box check', () async {
      final sampleNodes = [
        UriParser.parseSingle(vlessRealityUri)!,
        UriParser.parseSingle(vmessUri)!,
        UriParser.parseSingle(trojanUri)!,
        UriParser.parseSingle(ssSip002Uri)!,
        UriParser.parseSingle(hy2Uri)!,
      ];
      final rules = RoutingRule.defaultPreset();

      for (final node in sampleNodes) {
        for (final mode in GlobalRoutingMode.values) {
          final json = SingBoxConfigBuilder.buildJson(
            selectedNode: node,
            settings: AppSettings(routingMode: mode),
            rules: rules,
          );
          await verifyWithCore(json, '${node.protocol.shortLabel}-${mode.name}');
        }
      }
    });

    test('wintun.dll 就绪且 3 种 TUN 协议栈配置均通过 sing-box check', () async {
      const wintunDll = r'D:\dev\projects\778proxy\core\windows\wintun.dll';
      expect(
        File(wintunDll).existsSync(),
        isTrue,
        reason: '未找到 wintun.dll: $wintunDll',
      );

      final node = UriParser.parseSingle(vlessRealityUri)!;
      final rules = RoutingRule.defaultPreset();

      for (final stack in TunStack.values) {
        final cfg = SingBoxConfigBuilder.build(
          selectedNode: node,
          settings: AppSettings(
            routingMode: GlobalRoutingMode.config,
            tunMode: true,
            tunStack: stack,
          ),
          rules: rules,
        );
        final inbounds = cfg['inbounds'] as List;
        final tunInbound = inbounds.cast<Map<String, dynamic>>().firstWhere(
              (e) => e['tag'] == 'tun-in',
            );
        expect(tunInbound['type'], 'tun');
        expect(tunInbound['stack'], stack.name);
        expect(tunInbound['route_exclude_address'], isNotEmpty);

        final route = cfg['route'] as Map<String, dynamic>;
        expect(route['auto_detect_interface'], isTrue);
        final routeRules = (route['rules'] as List).cast<Map<String, dynamic>>();
        expect(
          routeRules.any((r) => r['protocol'] == 'dns' && r['action'] == 'hijack-dns'),
          isTrue,
        );

        final json = const JsonEncoder.withIndent('  ').convert(cfg);
        await verifyWithCore(json, 'TUN-${stack.name}');
      }
    });

    test('AppUpdater 版本号比较正确', () {
      expect(AppUpdater.isNewerVersion('v1.1.0', '1.0.0'), isTrue);
      expect(AppUpdater.isNewerVersion('v1.10.0', '1.2.9'), isTrue);
      expect(AppUpdater.isNewerVersion('v1.1.0', '1.1.0'), isFalse);
      expect(AppUpdater.isNewerVersion('v1.0.9', '1.1.0'), isFalse);
      expect(AppUpdater.isNewerVersion('v2.0.0-beta.1', '1.9.9'), isTrue);
    });

    test('findAvailablePort 在端口被占用时自动避让', () async {
      final blocker =
          await ServerSocket.bind(InternetAddress.loopbackIPv4, 0);
      try {
        final busyPort = blocker.port;
        final freePort = await findAvailablePort(
          busyPort,
          fallbackStart: busyPort + 1,
        );
        expect(freePort, isNot(equals(busyPort)));
        expect(freePort, greaterThanOrEqualTo(1024));
      } finally {
        await blocker.close();
      }
    });

    test('默认端口 17780/17781 在全部 3 种路由模式 × TUN 开关下均通过 sing-box check', () async {
      final node = UriParser.parseSingle(vlessRealityUri)!;
      final rules = RoutingRule.defaultPreset();
      for (final tun in [false, true]) {
        for (final mode in GlobalRoutingMode.values) {
          final settings = AppSettings(routingMode: mode, tunMode: tun);
          expect(settings.mixedPort, 17780);
          expect(settings.clashApiPort, 17781);
          final json = SingBoxConfigBuilder.buildJson(
            selectedNode: node,
            settings: settings,
            rules: rules,
          );
          await verifyWithCore(json, 'DEFAULT-${mode.name}-tun=$tun');
        }
      }
    });

    test('旧版 routingMode=tun 自动迁移为 config + tunMode=true', () {
      final migrated = AppSettings.fromJson({'routingMode': 'tun'});
      expect(migrated.routingMode, GlobalRoutingMode.config);
      expect(migrated.tunMode, isTrue);
    });

    test('Windows 桌面设置序列化与终端代理命令生成正确', () {
      const defaults = AppSettings();
      expect(defaults.minimizeToTray, isTrue);
      expect(defaults.lightweightMode, isTrue);
      expect(defaults.autoConnectOnStartup, isFalse);
      expect(defaults.launchAtStartup, isFalse);
      expect(defaults.verboseLog, isFalse);

      final parsed = AppSettings.fromJson(const AppSettings(
        minimizeToTray: false,
        lightweightMode: false,
        autoConnectOnStartup: true,
        launchAtStartup: true,
        verboseLog: true,
      ).toJson());
      expect(parsed.minimizeToTray, isFalse);
      expect(parsed.lightweightMode, isFalse);
      expect(parsed.autoConnectOnStartup, isTrue);
      expect(parsed.launchAtStartup, isTrue);
      expect(parsed.verboseLog, isTrue);

      final cmd = WindowsStartup.buildPowerShellProxyCommand(17780);
      expect(cmd, contains('127.0.0.1:17780'));
      expect(cmd, contains('HTTP_PROXY'));
      expect(cmd, contains('HTTPS_PROXY'));
    });

    test('带原生 log.output 文件路径的配置零警告通过 sing-box check', () async {
      final node = UriParser.parseSingle(vlessRealityUri)!;
      final tmpDir = await Directory.systemTemp.createTemp('sb_log_mhbox_');
      final logPath = '${tmpDir.path}${Platform.pathSeparator}sing-box.log';
      try {
        final cfg = SingBoxConfigBuilder.build(
          selectedNode: node,
          settings: const AppSettings(),
          rules: RoutingRule.defaultPreset(),
          logFilePath: logPath,
        );
        expect((cfg['log'] as Map)['output'], logPath.replaceAll('\\', '/'));
        final json = const JsonEncoder.withIndent('  ').convert(cfg);
        await verifyWithCore(json, 'LOG-OUTPUT');
      } finally {
        await tmpDir.delete(recursive: true);
      }
    });

    test('Android VPN 模式配置（不含 tun-in，保留 hijack-dns）零警告通过 sing-box check', () async {
      final node = UriParser.parseSingle(vlessRealityUri)!;
      const coreExe = r'D:\dev\projects\778proxy\core\windows\sing-box.exe';
      final rulePaths = await RuleSetService.resolvePaths(corePath: coreExe);
      for (final mode in GlobalRoutingMode.values) {
        final cfg = SingBoxConfigBuilder.build(
          selectedNode: node,
          settings: AppSettings(routingMode: mode, tunMode: true),
          rules: RoutingRule.defaultPreset(),
          ruleSetPaths: rulePaths,
          isAndroidVpn: true,
        );
        final inbounds = (cfg['inbounds'] as List).cast<Map<String, dynamic>>();
        expect(inbounds.any((i) => i['type'] == 'tun'), isFalse);
        final dns = cfg['dns'] as Map<String, dynamic>;
        expect(dns['strategy'], 'ipv4_only');
        final routeRules =
            ((cfg['route'] as Map)['rules'] as List).cast<Map<String, dynamic>>();
        expect(
          routeRules.any((r) => r['protocol'] == 'dns' && r['action'] == 'hijack-dns'),
          isTrue,
        );
        await verifyWithCore(
          const JsonEncoder.withIndent('  ').convert(cfg),
          'ANDROID-VPN-${mode.name}',
        );
      }
    });

    test('链式代理单跳与两跳 detour 生成及环路保护通过 sing-box check', () async {
      final hop0 = UriParser.parseSingle(vlessRealityUri)!.copyWith(
        id: 'hop0',
        name: 'IEPL中转',
      );
      final hop1 = UriParser.parseSingle(trojanUri)!.copyWith(
        id: 'hop1',
        name: '香港跳板',
        detourNodeId: 'hop0',
      );
      final landing = UriParser.parseSingle(hy2Uri)!.copyWith(
        id: 'landing',
        name: '美国落地',
        detourNodeId: 'hop1',
      );
      final allNodes = [hop0, hop1, landing];

      // 两跳链路：chain_0 (hop0) -> chain_1 (hop1) -> proxy (landing)
      final cfg = SingBoxConfigBuilder.build(
        selectedNode: landing,
        allNodes: allNodes,
        settings: const AppSettings(routingMode: GlobalRoutingMode.proxy),
        rules: const [],
      );
      final outbounds =
          (cfg['outbounds'] as List).cast<Map<String, dynamic>>();
      expect(outbounds.map((e) => e['tag']).toList(), [
        'chain_0',
        'chain_1',
        'proxy',
        'direct',
      ]);
      expect(outbounds[0].containsKey('detour'), isFalse);
      expect(outbounds[1]['detour'], 'chain_0');
      expect(outbounds[2]['detour'], 'chain_1');
      await verifyWithCore(
        const JsonEncoder.withIndent('  ').convert(cfg),
        'CHAIN-2-HOP',
      );

      // 环路保护：即使人为造出 A -> B -> A 也不得死循环
      final cycA = hop0.copyWith(detourNodeId: 'hop1');
      final cycCfg = SingBoxConfigBuilder.build(
        selectedNode: hop1,
        allNodes: [cycA, hop1],
        settings: const AppSettings(routingMode: GlobalRoutingMode.proxy),
        rules: const [],
      );
      await verifyWithCore(
        const JsonEncoder.withIndent('  ').convert(cycCfg),
        'CHAIN-CYCLE-SAFE',
      );

      // detourNodeId JSON 往返序列化
      final round = ProxyNode.fromJson(landing.toJson());
      expect(round.detourNodeId, 'hop1');
    });

    test('WS/HTTPUpgrade 强制 ALPN 为 http/1.1，gRPC 强制 h2，并通过 sing-box check', () async {
      const wsUri =
          'vless://11111111-1111-1111-1111-111111111111@ws.example.com:443'
          '?alpn=h2%2Chttp%2F1.1&encryption=none&fp=chrome&host=&path=%2F&security=tls&sni=&type=ws#WS-H2';
      final wsNode = UriParser.parseSingle(wsUri)!;
      final wsCfg = SingBoxConfigBuilder.build(
        selectedNode: wsNode,
        settings: const AppSettings(routingMode: GlobalRoutingMode.proxy),
        rules: const [],
      );
      final wsOut = (wsCfg['outbounds'] as List).first as Map<String, dynamic>;
      expect((wsOut['tls'] as Map)['alpn'], ['http/1.1']);
      expect((wsOut['tls'] as Map)['server_name'], 'ws.example.com');
      await verifyWithCore(
        const JsonEncoder.withIndent('  ').convert(wsCfg),
        'VLESS-WS-ALPN-HTTP11',
      );

      const grpcUri =
          'vless://11111111-1111-1111-1111-111111111111@grpc.example.com:443'
          '?alpn=http%2F1.1&encryption=none&fp=chrome&security=tls&serviceName=gun&type=grpc#GRPC';
      final grpcNode = UriParser.parseSingle(grpcUri)!;
      final grpcCfg = SingBoxConfigBuilder.build(
        selectedNode: grpcNode,
        settings: const AppSettings(routingMode: GlobalRoutingMode.proxy),
        rules: const [],
      );
      final grpcOut =
          (grpcCfg['outbounds'] as List).first as Map<String, dynamic>;
      expect((grpcOut['tls'] as Map)['alpn'], ['h2']);
      await verifyWithCore(
        const JsonEncoder.withIndent('  ').convert(grpcCfg),
        'VLESS-GRPC-ALPN-H2',
      );
    });

    test('VLESS Reality 缺省 fp 自动补全 chrome uTLS、去除 -udp443 并兼容 insecure=1', () async {
      const uri =
          'vless://11111111-1111-1111-1111-111111111111@vless-r.example.com:443'
          '?encryption=none&flow=xtls-rprx-vision-udp443&security=reality'
          '&sni=www.microsoft.com&pbk=AbCdEfGhIjKlMnOpQrStUvWxYz0123456789abcdef0'
          '&sid=01234567&insecure=1#RealityNoFp';
      final parsed = UriParser.parseSingle(uri);
      expect(parsed, isNotNull);
      expect(parsed!.params['flow'], 'xtls-rprx-vision');
      expect(parsed.params['allowInsecure'], isTrue);

      final cfg = SingBoxConfigBuilder.build(
        selectedNode: parsed,
        settings: const AppSettings(routingMode: GlobalRoutingMode.proxy),
        rules: const [],
        isAndroidVpn: true,
      );
      final out = (cfg['outbounds'] as List).first as Map<String, dynamic>;
      expect(out['flow'], 'xtls-rprx-vision');
      final tls = out['tls'] as Map<String, dynamic>;
      expect(tls['insecure'], isTrue);
      expect((tls['utls'] as Map)['enabled'], isTrue);
      expect((tls['utls'] as Map)['fingerprint'], 'chrome');

      await verifyWithCore(
        const JsonEncoder.withIndent('  ').convert(cfg),
        'VLESS-REALITY-NO-FP-ANDROID',
      );
    });

    test('UriParser 正确处理 IPv6 方括号、vmess host 回退与 hy2 peer 参数', () {
      const ipv6Vless =
          'vless://11111111-1111-1111-1111-111111111111@[2001:db8::1]:443?security=tls#IPv6';
      final v6 = UriParser.parseSingle(ipv6Vless);
      expect(v6, isNotNull);
      expect(v6!.server, '2001:db8::1');

      const hy2Peer = 'hy2://pass@hy2.example.com:8443?peer=alt.example.com#Peer';
      final h = UriParser.parseSingle(hy2Peer);
      expect(h, isNotNull);
      expect(h!.params['sni'], 'alt.example.com');

      final vmJsonNoSni = jsonEncode({
        'ps': 'VM-NoSNI',
        'add': 'vm.example.com',
        'port': '443',
        'id': '22222222-2222-2222-2222-222222222222',
        'net': 'ws',
        'host': 'ws.example.com',
        'path': '/ws',
        'tls': 'tls',
      });
      final vm = UriParser.parseSingle(
        'vmess://${base64Encode(utf8.encode(vmJsonNoSni))}',
      )!;
      final cfg = SingBoxConfigBuilder.build(
        selectedNode: vm,
        settings: const AppSettings(),
        rules: const [],
      );
      final out = (cfg['outbounds'] as List).first as Map<String, dynamic>;
      expect((out['tls'] as Map)['server_name'], 'ws.example.com');
    });

    test('国内规则集双分流与 TUN+全局代理 零警告零错误通过 sing-box check', () async {
      const coreExe = r'D:\dev\projects\778proxy\core\windows\sing-box.exe';
      final rulePaths = await RuleSetService.resolvePaths(corePath: coreExe);
      expect(rulePaths.isReady, isTrue, reason: '缺少内置 CN 二进制规则集 (.srs)');

      final node = UriParser.parseSingle(vlessRealityUri)!;
      final customRules = [
        const RoutingRule(
          id: 'u_proxy',
          type: RuleType.domainSuffix,
          value: 'openai.com',
          policy: RulePolicy.proxy,
        ),
        const RoutingRule(
          id: 'u_bare_ip',
          type: RuleType.ipCidr,
          value: '1.2.3.4',
          policy: RulePolicy.direct,
        ),
        const RoutingRule(
          id: 'u_reject',
          type: RuleType.domainSuffix,
          value: 'doubleclick.net',
          policy: RulePolicy.reject,
        ),
      ];

      // 1. TUN + 配置模式：包含 geosite-cn/geoip-cn 国内直连与国内 DNS 分流
      for (final tun in [false, true]) {
        final cfg = SingBoxConfigBuilder.build(
          selectedNode: node,
          settings: AppSettings(
            routingMode: GlobalRoutingMode.config,
            tunMode: tun,
            bypassCn: true,
          ),
          rules: customRules,
          ruleSetPaths: rulePaths,
        );

        final dns = cfg['dns'] as Map<String, dynamic>;
        expect(dns.containsKey('independent_cache'), isFalse);
        final dnsRules = (dns['rules'] as List).cast<Map<String, dynamic>>();
        expect(
          dnsRules.any((r) =>
              (r['rule_set'] as List?)?.contains('geosite-cn') == true &&
              r['server'] == 'dns_local'),
          isTrue,
        );

        final route = cfg['route'] as Map<String, dynamic>;
        final ruleSets = (route['rule_set'] as List).cast<Map<String, dynamic>>();
        expect(ruleSets.length, 3);
        final routeRules = (route['rules'] as List).cast<Map<String, dynamic>>();
        final userIdx = routeRules.indexWhere(
          (r) => (r['domain_suffix'] as List?)?.contains('openai.com') == true,
        );
        final bareIpIdx = routeRules.indexWhere(
          (r) => (r['ip_cidr'] as List?)?.contains('1.2.3.4/32') == true,
        );
        final cnIdx = routeRules.indexWhere(
          (r) => (r['rule_set'] as List?)?.contains('geoip-cn') == true,
        );
        expect(userIdx, greaterThanOrEqualTo(0));
        expect(bareIpIdx, greaterThanOrEqualTo(0));
        expect(cnIdx, greaterThan(userIdx));
        expect(cnIdx, greaterThan(bareIpIdx));

        final tmpDir = await Directory.systemTemp.createTemp('sb_cn_mhbox_');
        final cfgFile = File('${tmpDir.path}${Platform.pathSeparator}config.json');
        try {
          await cfgFile.writeAsString(
            const JsonEncoder.withIndent('  ').convert(cfg),
            flush: true,
          );
          final res = await Process.run(coreExe, ['check', '-c', cfgFile.path]);
          expect(res.exitCode, 0, reason: 'CN-tun=$tun 校验失败:\n${res.stderr}');
          expect(
            res.stderr.toString().toUpperCase(),
            isNot(contains('WARN')),
            reason: 'CN-tun=$tun 出现 WARN:\n${res.stderr}',
          );
        } finally {
          await tmpDir.delete(recursive: true);
        }
      }

      // 2. TUN + 代理模式：国内网站和 IP 也全部走代理（不含 rule_set，DNS 全走 dns_remote）
      final tunProxyCfg = SingBoxConfigBuilder.build(
        selectedNode: node,
        settings: const AppSettings(
          routingMode: GlobalRoutingMode.proxy,
          tunMode: true,
          bypassCn: true,
        ),
        rules: customRules,
        ruleSetPaths: rulePaths,
      );
      final tunProxyInbounds =
          (tunProxyCfg['inbounds'] as List).cast<Map<String, dynamic>>();
      expect(tunProxyInbounds.any((i) => i['type'] == 'tun'), isTrue);
      final tunProxyRoute = tunProxyCfg['route'] as Map<String, dynamic>;
      expect(tunProxyRoute.containsKey('rule_set'), isFalse);
      expect(tunProxyRoute['final'], 'proxy');
      final tunProxyDns = tunProxyCfg['dns'] as Map<String, dynamic>;
      expect(tunProxyDns['final'], 'dns_remote');
      expect(tunProxyDns.containsKey('rules'), isFalse);

      final tmpDir2 = await Directory.systemTemp.createTemp('sb_tunproxy_mhbox_');
      final cfgFile2 = File('${tmpDir2.path}${Platform.pathSeparator}config.json');
      try {
        await cfgFile2.writeAsString(
          const JsonEncoder.withIndent('  ').convert(tunProxyCfg),
          flush: true,
        );
        final res = await Process.run(coreExe, ['check', '-c', cfgFile2.path]);
        expect(res.exitCode, 0, reason: 'TUN-PROXY 校验失败:\n${res.stderr}');
        expect(
          res.stderr.toString().toUpperCase(),
          isNot(contains('WARN')),
          reason: 'TUN-PROXY 出现 WARN:\n${res.stderr}',
        );
      } finally {
        await tmpDir2.delete(recursive: true);
      }
    });

    test('SOCKS5 解析（含密码冒号与 URI）及 VLESS -> SOCKS5 链式配置通过 sing-box check', () async {
      final s5Line = UriParser.parseSocks5Line('1.2.3.4:1080:user01:pass:with:colon');
      expect(s5Line, isNotNull);
      expect(s5Line!.protocol, ProxyProtocol.socks5);
      expect(s5Line.server, '1.2.3.4');
      expect(s5Line.port, 1080);
      expect(s5Line.params['username'], 'user01');
      expect(s5Line.params['password'], 'pass:with:colon');

      final s5Uri = UriParser.parseSingle('socks5://u:p@5.6.7.8:1080#US-S5');
      expect(s5Uri, isNotNull);
      expect(s5Uri!.name, 'US-S5');
      expect(s5Uri.params['username'], 'u');
      expect(s5Uri.params['password'], 'p');

      final front = UriParser.parseSingle(
        'vless://11111111-1111-1111-1111-111111111111@front.example.com:443?encryption=none&security=tls#Front',
      )!;
      final landing = s5Line.copyWith(id: 'land_s5', detourNodeId: front.id);
      final cfg = SingBoxConfigBuilder.build(
        selectedNode: landing,
        allNodes: [front, landing],
        settings: const AppSettings(routingMode: GlobalRoutingMode.proxy),
        rules: const [],
      );
      final outbounds = (cfg['outbounds'] as List).cast<Map<String, dynamic>>();
      expect(outbounds[0]['tag'], 'chain_0');
      expect(outbounds[1]['type'], 'socks');
      expect(outbounds[1]['version'], '5');
      expect(outbounds[1]['detour'], 'chain_0');

      final coreExe = '${Directory.current.path}${Platform.pathSeparator}core${Platform.pathSeparator}windows${Platform.pathSeparator}sing-box.exe';
      final tmpDir = await Directory.systemTemp.createTemp('sb_s5_mhbox_');
      final cfgFile = File('${tmpDir.path}${Platform.pathSeparator}config.json');
      try {
        await cfgFile.writeAsString(
          const JsonEncoder.withIndent('  ').convert(cfg),
          flush: true,
        );
        final res = await Process.run(coreExe, ['check', '-c', cfgFile.path]);
        expect(res.exitCode, 0, reason: 'VLESS->SOCKS5 校验失败:\n${res.stderr}');
      } finally {
        await tmpDir.delete(recursive: true);
      }
    });
  });
}
