import 'dart:io';

import 'package:cupertino_ui/cupertino_ui.dart';
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';

import '../../models/app_settings.dart';
import '../../models/routing_rule.dart';
import '../../state/app_controller.dart';
import '../widgets/ios_icon_badge.dart';

/// 配置页：管理分流规则并预览生成的 sing-box JSON。
class ConfigTab extends StatelessWidget {
  const ConfigTab({super.key, required this.controller});

  final AppController controller;

  void _showSnack(BuildContext context, String text) {
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(
        content: Text(text),
        behavior: SnackBarBehavior.floating,
        duration: const Duration(seconds: 2),
      ),
    );
  }

  Future<void> _showAddRuleDialog(BuildContext context) async {
    var ruleType = RuleType.domainSuffix;
    var policy = RulePolicy.direct;
    final valueCtrl = TextEditingController();

    final created = await showDialog<RoutingRule>(
      context: context,
      builder: (ctx) => StatefulBuilder(
        builder: (ctx, setModalState) => AlertDialog(
          title: const Text('添加分流规则'),
          content: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              DropdownButtonFormField<RuleType>(
                initialValue: ruleType,
                decoration: const InputDecoration(
                  labelText: '匹配类型',
                  isDense: true,
                  border: OutlineInputBorder(),
                ),
                items: RuleType.values
                    .map((t) => DropdownMenuItem(
                          value: t,
                          child: Text(t.label),
                        ))
                    .toList(),
                onChanged: (v) {
                  if (v != null) setModalState(() => ruleType = v);
                },
              ),
              const SizedBox(height: 10),
              TextField(
                controller: valueCtrl,
                decoration: InputDecoration(
                  labelText: '匹配值',
                  hintText: ruleType == RuleType.ipCidr
                      ? '例如 1.2.3.4 或 192.168.0.0/16'
                      : '例如 google.com',
                  isDense: true,
                  border: const OutlineInputBorder(),
                ),
              ),
              const SizedBox(height: 10),
              DropdownButtonFormField<RulePolicy>(
                initialValue: policy,
                decoration: const InputDecoration(
                  labelText: '命中策略',
                  isDense: true,
                  border: OutlineInputBorder(),
                ),
                items: RulePolicy.values
                    .map((p) => DropdownMenuItem(
                          value: p,
                          child: Text(p.label),
                        ))
                    .toList(),
                onChanged: (v) {
                  if (v != null) setModalState(() => policy = v);
                },
              ),
            ],
          ),
          actions: [
            TextButton(
              onPressed: () => Navigator.pop(ctx),
              child: const Text('取消'),
            ),
            FilledButton(
              onPressed: () {
                final v = RoutingRule.normalizeValue(ruleType, valueCtrl.text);
                if (v.isEmpty) return;
                Navigator.pop(
                  ctx,
                  RoutingRule(
                    id: 'rule_${DateTime.now().microsecondsSinceEpoch}',
                    type: ruleType,
                    value: v,
                    policy: policy,
                  ),
                );
              },
              child: const Text('添加'),
            ),
          ],
        ),
      ),
    );
    if (created != null) {
      await controller.addRule(created);
      if (context.mounted) _showSnack(context, '已添加规则');
    }
    WidgetsBinding.instance.addPostFrameCallback((_) => valueCtrl.dispose());
  }

  void _showConfigPreview(BuildContext context) {
    final json = controller.buildCurrentConfigJson();
    showDialog<void>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('sing-box 配置预览'),
        content: SizedBox(
          width: double.maxFinite,
          height: 360,
          child: Container(
            padding: const EdgeInsets.all(10),
            decoration: BoxDecoration(
              color: const Color(0xFF141416),
              borderRadius: BorderRadius.circular(10),
            ),
            child: SingleChildScrollView(
              child: SelectableText(
                json,
                style: const TextStyle(
                  fontFamily: 'Consolas',
                  fontSize: 11.5,
                  color: Color(0xFFE5E5EA),
                  height: 1.4,
                ),
              ),
            ),
          ),
        ),
        actions: [
          TextButton(
            onPressed: () {
              Clipboard.setData(ClipboardData(text: json));
              _showSnack(context, '已复制配置 JSON');
            },
            child: const Text('复制'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(ctx),
            child: const Text('关闭'),
          ),
        ],
      ),
    );
  }

  Color _policyColor(RulePolicy policy) {
    switch (policy) {
      case RulePolicy.proxy:
        return const Color(0xFF007AFF);
      case RulePolicy.direct:
        return const Color(0xFF34C759);
      case RulePolicy.reject:
        return const Color(0xFFFF3B30);
    }
  }

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final rules = controller.rules;

    return Scaffold(
      appBar: AppBar(
        title: const Text('配置'),
        actions: [
          IconButton(
            tooltip: '查看生成的 JSON',
            onPressed: () => _showConfigPreview(context),
            icon: const Icon(CupertinoIcons.chevron_left_slash_chevron_right),
          ),
          IconButton(
            tooltip: '恢复默认预设',
            onPressed: () async {
              await controller.resetRulesToPreset();
              if (context.mounted) _showSnack(context, '已恢复默认分流预设');
            },
            icon: const Icon(CupertinoIcons.arrow_counterclockwise),
          ),
          IconButton(
            tooltip: '添加规则',
            onPressed: () => _showAddRuleDialog(context),
            icon: const Icon(CupertinoIcons.add_circled),
          ),
          const SizedBox(width: 4),
        ],
      ),
      body: ListView(
        padding: const EdgeInsets.fromLTRB(14, 12, 14, 24),
        children: [
          _buildCnBypassCard(context, theme),
          const SizedBox(height: 16),
          Padding(
            padding: const EdgeInsets.fromLTRB(6, 0, 6, 8),
            child: Text(
              '自定义规则（在「配置」模式下生效，优先级高于内置分流）',
              style: TextStyle(
                fontSize: 12,
                color: theme.colorScheme.onSurfaceVariant,
              ),
            ),
          ),
          if (rules.isEmpty)
            Container(
              padding: const EdgeInsets.all(28),
              decoration: BoxDecoration(
                color: theme.cardColor,
                borderRadius: BorderRadius.circular(14),
              ),
              child: const Center(child: Text('暂无规则，点击右上角 + 添加')),
            )
          else
            Container(
              decoration: BoxDecoration(
                color: theme.cardColor,
                borderRadius: BorderRadius.circular(14),
              ),
              child: Column(
                children: [
                  for (var i = 0; i < rules.length; i++) ...[
                    _buildRuleTile(context, rules[i], theme),
                    if (i != rules.length - 1)
                      Divider(height: 0.5, indent: 14, color: theme.dividerColor),
                  ],
                ],
              ),
            ),
          const SizedBox(height: 16),
          Padding(
            padding: const EdgeInsets.fromLTRB(6, 0, 6, 8),
            child: Text(
              '内置生效规则（按匹配顺序执行，无需手动添加）',
              style: TextStyle(
                fontSize: 12,
                color: theme.colorScheme.onSurfaceVariant,
              ),
            ),
          ),
          _buildBuiltinRulesCard(theme),
        ],
      ),
    );
  }

  Widget _buildBuiltinRulesCard(ThemeData theme) {
    final enabledCustomCount = controller.rules.where((r) => r.enabled).length;
    final cnActive =
        controller.settings.bypassCn && controller.ruleSetPaths.isReady;
    final isDirectMode =
        controller.settings.routingMode == GlobalRoutingMode.direct;

    Widget item({
      required String policyText,
      required Color policyColor,
      required String title,
      required String subtitle,
      bool dimmed = false,
    }) {
      return Padding(
        padding: const EdgeInsets.fromLTRB(12, 10, 12, 10),
        child: Row(
          children: [
            Container(
              constraints: const BoxConstraints(minWidth: 40),
              alignment: Alignment.center,
              padding: const EdgeInsets.symmetric(horizontal: 6, vertical: 2),
              decoration: BoxDecoration(
                color: policyColor.withValues(alpha: dimmed ? 0.08 : 0.14),
                borderRadius: BorderRadius.circular(6),
              ),
              child: Text(
                policyText,
                style: TextStyle(
                  fontSize: 11,
                  fontWeight: FontWeight.w700,
                  color: dimmed
                      ? theme.colorScheme.onSurfaceVariant
                      : policyColor,
                ),
              ),
            ),
            const SizedBox(width: 10),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text(
                    title,
                    style: TextStyle(
                      fontSize: 13.5,
                      fontWeight: FontWeight.w500,
                      color: dimmed ? theme.colorScheme.onSurfaceVariant : null,
                    ),
                  ),
                  const SizedBox(height: 1),
                  Text(
                    subtitle,
                    style: TextStyle(
                      fontSize: 11,
                      color: theme.colorScheme.onSurfaceVariant,
                    ),
                  ),
                ],
              ),
            ),
          ],
        ),
      );
    }

    return Container(
      decoration: BoxDecoration(
        color: theme.cardColor,
        borderRadius: BorderRadius.circular(14),
      ),
      child: Column(
        children: [
          item(
            policyText: '1',
            policyColor: const Color(0xFF5856D6),
            title: '自定义规则（已启用 $enabledCustomCount 条）',
            subtitle: '最高优先级，命中后直接执行对应策略',
          ),
          Divider(height: 0.5, indent: 14, color: theme.dividerColor),
          item(
            policyText: '直连',
            policyColor: const Color(0xFF34C759),
            title: 'IP-PRIVATE · 局域网与私有地址',
            subtitle: '127.0.0.0/8、10.0.0.0/8、192.168.0.0/16 等',
          ),
          Divider(height: 0.5, indent: 14, color: theme.dividerColor),
          item(
            policyText: '直连',
            policyColor: const Color(0xFF34C759),
            title: 'geosite-cn / geosite-private',
            subtitle: cnActive
                ? '中国大陆网站域名直连 + 阿里 DNS (223.5.5.5)'
                : (controller.settings.bypassCn
                    ? '规则集缺失，请先点击上方「更新规则集」'
                    : '已关闭（上方开关关闭）'),
            dimmed: !cnActive,
          ),
          Divider(height: 0.5, indent: 14, color: theme.dividerColor),
          item(
            policyText: '直连',
            policyColor: const Color(0xFF34C759),
            title: 'geoip-cn · 中国大陆 IP 段',
            subtitle: cnActive ? '命中国内 IP 段直接连接' : '当前未启用',
            dimmed: !cnActive,
          ),
          Divider(height: 0.5, indent: 14, color: theme.dividerColor),
          item(
            policyText: isDirectMode ? '直连' : '代理',
            policyColor: isDirectMode
                ? const Color(0xFF34C759)
                : const Color(0xFF007AFF),
            title: 'FINAL · 其余未匹配流量兜底',
            subtitle: isDirectMode
                ? '当前全局路由为「直连」'
                : '默认走当前选中节点（海外流量）',
          ),
        ],
      ),
    );
  }

  Widget _buildCnBypassCard(BuildContext context, ThemeData theme) {
    final ready = controller.ruleSetPaths.isReady;
    final updatedAt = controller.ruleSetUpdatedAt;
    final dateText = updatedAt == null
        ? '内置版本'
        : '${updatedAt.year}-${updatedAt.month.toString().padLeft(2, '0')}-${updatedAt.day.toString().padLeft(2, '0')}';

    return Container(
      decoration: BoxDecoration(
        color: theme.cardColor,
        borderRadius: BorderRadius.circular(14),
      ),
      child: Column(
        children: [
          SwitchListTile.adaptive(
            dense: true,
            secondary: const IosIconBadge(
              icon: CupertinoIcons.globe,
              color: Color(0xFF34C759),
            ),
            title: const Text(
              '绕过局域网及中国大陆',
              style: TextStyle(fontSize: 15, fontWeight: FontWeight.w600),
            ),
            subtitle: Text(
              Platform.isAndroid
                  ? '在「配置」模式下直连国内网站和 IP，并使用阿里 DNS'
                  : '在「配置」模式下直连国内网站和 IP，并使用阿里 DNS（系统代理 / 虚拟网卡通用）',
              style: TextStyle(
                fontSize: 11.5,
                color: theme.colorScheme.onSurfaceVariant,
              ),
            ),
            value: controller.settings.bypassCn,
            onChanged: (v) => controller
                .updateSettings(controller.settings.copyWith(bypassCn: v)),
          ),
          Divider(height: 0.5, indent: 16, color: theme.dividerColor),
          Padding(
            padding: const EdgeInsets.fromLTRB(16, 10, 12, 10),
            child: Row(
              children: [
                Icon(
                  ready
                      ? CupertinoIcons.checkmark_seal_fill
                      : CupertinoIcons.exclamationmark_triangle_fill,
                  size: 16,
                  color: ready
                      ? const Color(0xFF34C759)
                      : const Color(0xFFFF9500),
                ),
                const SizedBox(width: 8),
                Expanded(
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Text(
                        ready ? '中国大陆规则集就绪' : '规则集缺失，请点击右侧更新',
                        style: TextStyle(
                          fontSize: 12.5,
                          fontWeight: FontWeight.w500,
                          color: ready
                              ? theme.colorScheme.onSurface
                              : const Color(0xFFFF9500),
                        ),
                      ),
                      const SizedBox(height: 1),
                      Text(
                        'geosite-cn · geoip-cn · $dateText',
                        style: TextStyle(
                          fontSize: 11,
                          color: theme.colorScheme.onSurfaceVariant,
                        ),
                      ),
                    ],
                  ),
                ),
                const SizedBox(width: 6),
                controller.isUpdatingRuleSets
                    ? const Padding(
                        padding: EdgeInsets.symmetric(horizontal: 10),
                        child: CupertinoActivityIndicator(radius: 8),
                      )
                    : TextButton.icon(
                        style: TextButton.styleFrom(
                          visualDensity: VisualDensity.compact,
                          padding: const EdgeInsets.symmetric(horizontal: 8),
                        ),
                        onPressed: () async {
                          final msg = await controller.updateRuleSets();
                          if (context.mounted) _showSnack(context, msg);
                        },
                        icon: const Icon(CupertinoIcons.refresh, size: 14),
                        label: const Text(
                          '更新规则集',
                          style: TextStyle(fontSize: 12),
                        ),
                      ),
              ],
            ),
          ),
        ],
      ),
    );
  }

  Widget _buildRuleTile(
    BuildContext context,
    RoutingRule rule,
    ThemeData theme,
  ) {
    final pColor = _policyColor(rule.policy);
    return Padding(
      padding: const EdgeInsets.fromLTRB(12, 8, 4, 8),
      child: Row(
        children: [
          Container(
            padding: const EdgeInsets.symmetric(horizontal: 6, vertical: 2),
            decoration: BoxDecoration(
              color: pColor.withValues(alpha: 0.14),
              borderRadius: BorderRadius.circular(6),
            ),
            child: Text(
              rule.policy.label,
              style: TextStyle(
                fontSize: 11,
                fontWeight: FontWeight.w700,
                color: pColor,
              ),
            ),
          ),
          const SizedBox(width: 10),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  rule.value,
                  maxLines: 1,
                  overflow: TextOverflow.ellipsis,
                  style: TextStyle(
                    fontSize: 14,
                    fontWeight: FontWeight.w500,
                    color: rule.enabled
                        ? null
                        : theme.colorScheme.onSurfaceVariant,
                  ),
                ),
                Text(
                  rule.type.label,
                  style: TextStyle(
                    fontSize: 10.5,
                    color: theme.colorScheme.onSurfaceVariant,
                  ),
                ),
              ],
            ),
          ),
          Transform.scale(
            scale: 0.8,
            child: Switch.adaptive(
              value: rule.enabled,
              onChanged: (val) => controller.toggleRule(rule.id, val),
            ),
          ),
          IconButton(
            visualDensity: VisualDensity.compact,
            tooltip: '删除规则',
            icon: const Icon(
              CupertinoIcons.trash,
              size: 16,
              color: Color(0xFFFF3B30),
            ),
            onPressed: () => controller.deleteRule(rule.id),
          ),
        ],
      ),
    );
  }
}
