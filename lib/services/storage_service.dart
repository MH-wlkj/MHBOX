import 'dart:convert';
import 'dart:io';

import '../models/app_settings.dart';
import '../models/proxy_node.dart';
import '../models/routing_rule.dart';
import '../models/subscription.dart';
import 'core_service.dart';

/// 本地持久化状态快照。
class StoredState {
  const StoredState({
    required this.nodes,
    required this.subscriptions,
    required this.rules,
    required this.settings,
    this.selectedNodeId,
  });

  final List<ProxyNode> nodes;
  final List<Subscription> subscriptions;
  final List<RoutingRule> rules;
  final AppSettings settings;
  final String? selectedNodeId;
}

/// 基于本地 JSON 文件（`<dataDir>/state.json`）的轻量持久化服务。
class StorageService {
  Future<File> _stateFile() async {
    final dir = await WindowsSingBoxService.resolveDataDir();
    return File('${dir.path}${Platform.pathSeparator}state.json');
  }

  Future<StoredState> load() async {
    try {
      final file = await _stateFile();
      if (!await file.exists()) {
        return StoredState(
          nodes: const [],
          subscriptions: const [],
          rules: RoutingRule.defaultPreset(),
          settings: const AppSettings(),
        );
      }
      final raw = await file.readAsString();
      final map = jsonDecode(raw) as Map<String, dynamic>;

      final nodes = (map['nodes'] as List? ?? const [])
          .whereType<Map>()
          .map((e) => ProxyNode.fromJson(Map<String, dynamic>.from(e)))
          .toList();

      final subscriptions = (map['subscriptions'] as List? ?? const [])
          .whereType<Map>()
          .map((e) => Subscription.fromJson(Map<String, dynamic>.from(e)))
          .toList();

      final rulesRaw = map['rules'] as List?;
      final rules = rulesRaw == null
          ? RoutingRule.defaultPreset()
          : rulesRaw
              .whereType<Map>()
              .map((e) => RoutingRule.fromJson(Map<String, dynamic>.from(e)))
              .toList();

      final settings = map['settings'] is Map
          ? AppSettings.fromJson(
              Map<String, dynamic>.from(map['settings'] as Map),
            )
          : const AppSettings();

      return StoredState(
        nodes: nodes,
        subscriptions: subscriptions,
        rules: rules,
        settings: settings,
        selectedNodeId: map['selectedNodeId'] as String?,
      );
    } catch (_) {
      return StoredState(
        nodes: const [],
        subscriptions: const [],
        rules: RoutingRule.defaultPreset(),
        settings: const AppSettings(),
      );
    }
  }

  Future<void> save(StoredState state) async {
    final file = await _stateFile();
    final jsonMap = {
      'selectedNodeId': state.selectedNodeId,
      'settings': state.settings.toJson(),
      'nodes': state.nodes.map((e) => e.toJson()).toList(),
      'subscriptions': state.subscriptions.map((e) => e.toJson()).toList(),
      'rules': state.rules.map((e) => e.toJson()).toList(),
    };
    await file.writeAsString(
      const JsonEncoder.withIndent('  ').convert(jsonMap),
      flush: true,
    );
  }
}
