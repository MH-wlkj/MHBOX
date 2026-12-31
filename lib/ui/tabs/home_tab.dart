import 'dart:io';

import 'package:cupertino_ui/cupertino_ui.dart';
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';

import '../../models/app_settings.dart';
import '../../models/proxy_node.dart';
import '../../services/traffic_monitor.dart';
import '../../services/windows_startup.dart';
import '../../state/app_controller.dart';

/// 首页：类 Shadowrocket 极简控制面板与分组节点列表。
class HomeTab extends StatefulWidget {
  const HomeTab({super.key, required this.controller});

  final AppController controller;

  @override
  State<HomeTab> createState() => _HomeTabState();
}

class _HomeTabState extends State<HomeTab> {
  final Set<String> _collapsedGroups = {};
  final Set<String> _refreshingGroups = {};
  final TextEditingController _searchCtrl = TextEditingController();
  final FocusNode _searchFocusNode = FocusNode();
  bool _showSearch = false;
  String _searchQuery = '';

  @override
  void dispose() {
    _searchCtrl.dispose();
    _searchFocusNode.dispose();
    super.dispose();
  }

  void _openSearch() {
    setState(() => _showSearch = true);
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (mounted) _searchFocusNode.requestFocus();
    });
  }

  void _closeSearch() {
    setState(() {
      _showSearch = false;
      _searchQuery = '';
      _searchCtrl.clear();
    });
  }

  void _copyTerminalProxyCommand() {
    final cmd = WindowsStartup.buildPowerShellProxyCommand(
      widget.controller.settings.mixedPort,
    );
    Clipboard.setData(ClipboardData(text: cmd));
    _showMessage('已复制 PowerShell 代理命令');
  }

  void _showMessage(String message) {
    if (!mounted) return;
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(
        content: Text(message),
        behavior: SnackBarBehavior.floating,
        duration: const Duration(seconds: 2),
      ),
    );
  }

  Future<void> _importClipboard() async {
    final msg = await widget.controller.importFromClipboard();
    _showMessage(msg);
  }

  Future<void> _scanQr({bool fromGallery = false}) async {
    final msg = await widget.controller.importFromQrScan(
      fromGallery: fromGallery,
    );
    if (msg != null) {
      _showMessage(msg);
    }
  }

  void _disposeLater(List<TextEditingController> controllers) {
    WidgetsBinding.instance.addPostFrameCallback((_) {
      for (final ctrl in controllers) {
        ctrl.dispose();
      }
    });
  }

  Future<void> _promptAdminElevation({bool isCleanupOnly = false}) async {
    final c = widget.controller;
    c.clearAdminElevationPrompt();
    if (!mounted) return;
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('需要管理员权限'),
        content: Text(
          isCleanupOnly
              ? '检测到上次遗留的管理员权限 sing-box 进程仍在后台运行。\n是否以管理员身份重启 MHBOX 自动清理？'
              : '虚拟网卡（TUN）模式需要管理员权限创建 WinTUN 虚拟网卡。\n是否以管理员身份重启 MHBOX 并自动开启连接？',
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('取消'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(ctx, true),
            child: Text(isCleanupOnly ? '以管理员身份清理' : '以管理员权限重启并开启'),
          ),
        ],
      ),
    );
    if (confirmed == true) {
      final launched = await c.relaunchAsAdminAndConnect(
        enableTun: !isCleanupOnly,
      );
      if (launched) {
        exit(0);
      } else {
        _showMessage('已取消或无法获取管理员权限');
      }
    }
  }

  Future<void> _toggleConnection() async {
    final c = widget.controller;
    final ok = await c.toggleConnection();
    if (!ok && mounted && c.needsAdminElevation) {
      await _promptAdminElevation();
    }
  }

  Future<void> _pickRoutingMode() async {
    final c = widget.controller;
    final selected = await showModalBottomSheet<GlobalRoutingMode>(
      context: context,
      showDragHandle: true,
      builder: (ctx) {
        return SafeArea(
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              const Padding(
                padding: EdgeInsets.only(bottom: 8),
                child: Text(
                  '全局路由模式',
                  style: TextStyle(fontSize: 16, fontWeight: FontWeight.w600),
                ),
              ),
              for (final mode in GlobalRoutingMode.values)
                ListTile(
                  title: Text(mode.label),
                  subtitle: Text(mode.description),
                  trailing: c.settings.routingMode == mode
                      ? const Icon(Icons.check, color: Color(0xFF007AFF))
                      : null,
                  onTap: () => Navigator.of(ctx).pop(mode),
                ),
              const SizedBox(height: 8),
            ],
          ),
        );
      },
    );
    if (selected != null) {
      await c.setRoutingMode(selected);
      if (c.needsAdminElevation && mounted) {
        await _promptAdminElevation();
      }
    }
  }

  Future<void> _showAddUriDialog() async {
    final textCtrl = TextEditingController();
    final groupCtrl = TextEditingController(text: '本地节点');
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('导入节点链接'),
        content: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            TextField(
              controller: groupCtrl,
              decoration: const InputDecoration(
                labelText: '分组名称',
                isDense: true,
                border: OutlineInputBorder(),
              ),
            ),
            const SizedBox(height: 12),
            TextField(
              controller: textCtrl,
              maxLines: 5,
              decoration: const InputDecoration(
                hintText: '粘贴 vless://、vmess://、trojan://、ss://、hy2:// 或 Base64 订阅内容',
                border: OutlineInputBorder(),
              ),
            ),
          ],
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('取消'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('导入'),
          ),
        ],
      ),
    );
    if (confirmed == true) {
      final group =
          groupCtrl.text.trim().isNotEmpty ? groupCtrl.text.trim() : '本地节点';
      final count = await widget.controller.importNodesText(
        textCtrl.text,
        group: group,
      );
      _showMessage(count > 0 ? '成功导入 $count 个节点' : '未识别到有效节点链接');
    }
    _disposeLater([textCtrl, groupCtrl]);
  }

  Future<void> _showAddSubscriptionDialog() async {
    final nameCtrl = TextEditingController();
    final urlCtrl = TextEditingController();
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('添加订阅链接'),
        content: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            TextField(
              controller: nameCtrl,
              decoration: const InputDecoration(
                labelText: '订阅备注（可选）',
                isDense: true,
                border: OutlineInputBorder(),
              ),
            ),
            const SizedBox(height: 12),
            TextField(
              controller: urlCtrl,
              decoration: const InputDecoration(
                labelText: '订阅 URL',
                hintText: 'https://...',
                isDense: true,
                border: OutlineInputBorder(),
              ),
            ),
          ],
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('取消'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('添加并更新'),
          ),
        ],
      ),
    );
    if (confirmed == true && urlCtrl.text.trim().isNotEmpty) {
      final count = await widget.controller.addSubscription(
        name: nameCtrl.text,
        url: urlCtrl.text,
      );
      _showMessage(count >= 0 ? '订阅导入成功，共 $count 个节点' : '订阅拉取失败，请查看日志');
    }
    _disposeLater([nameCtrl, urlCtrl]);
  }

  Future<void> _showManualNodeDialog() async {
    final nameCtrl = TextEditingController();
    final serverCtrl = TextEditingController();
    final portCtrl = TextEditingController(text: '443');
    final authCtrl = TextEditingController();
    final sniCtrl = TextEditingController();
    var protocol = ProxyProtocol.vless;

    final created = await showDialog<ProxyNode>(
      context: context,
      builder: (ctx) => StatefulBuilder(
        builder: (ctx, setModalState) => AlertDialog(
          title: const Text('手动创建节点'),
          content: SingleChildScrollView(
            child: Column(
              mainAxisSize: MainAxisSize.min,
              children: [
                DropdownButtonFormField<ProxyProtocol>(
                  initialValue: protocol,
                  decoration: const InputDecoration(
                    labelText: '协议类型',
                    isDense: true,
                    border: OutlineInputBorder(),
                  ),
                  items: ProxyProtocol.values
                      .map((p) => DropdownMenuItem(
                            value: p,
                            child: Text(p.shortLabel),
                          ))
                      .toList(),
                  onChanged: (v) {
                    if (v != null) setModalState(() => protocol = v);
                  },
                ),
                const SizedBox(height: 10),
                TextField(
                  controller: nameCtrl,
                  decoration: const InputDecoration(
                    labelText: '节点备注',
                    isDense: true,
                    border: OutlineInputBorder(),
                  ),
                ),
                const SizedBox(height: 10),
                TextField(
                  controller: serverCtrl,
                  decoration: const InputDecoration(
                    labelText: '服务器地址',
                    isDense: true,
                    border: OutlineInputBorder(),
                  ),
                ),
                const SizedBox(height: 10),
                TextField(
                  controller: portCtrl,
                  keyboardType: TextInputType.number,
                  decoration: const InputDecoration(
                    labelText: '端口',
                    isDense: true,
                    border: OutlineInputBorder(),
                  ),
                ),
                const SizedBox(height: 10),
                TextField(
                  controller: authCtrl,
                  decoration: InputDecoration(
                    labelText: protocol == ProxyProtocol.vless ||
                            protocol == ProxyProtocol.vmess
                        ? 'UUID'
                        : '密码',
                    isDense: true,
                    border: const OutlineInputBorder(),
                  ),
                ),
                const SizedBox(height: 10),
                TextField(
                  controller: sniCtrl,
                  decoration: const InputDecoration(
                    labelText: 'SNI（可选）',
                    isDense: true,
                    border: OutlineInputBorder(),
                  ),
                ),
              ],
            ),
          ),
          actions: [
            TextButton(
              onPressed: () => Navigator.pop(ctx),
              child: const Text('取消'),
            ),
            FilledButton(
              onPressed: () {
                final server = serverCtrl.text.trim();
                final port = int.tryParse(portCtrl.text.trim()) ?? 443;
                final auth = authCtrl.text.trim();
                if (server.isEmpty || auth.isEmpty) return;
                final sni = sniCtrl.text.trim();
                final params = <String, dynamic>{
                  if (protocol == ProxyProtocol.vless) ...{
                    'uuid': auth,
                    'security': 'tls',
                    'sni': sni,
                    'type': 'tcp',
                  } else if (protocol == ProxyProtocol.vmess) ...{
                    'uuid': auth,
                    'alterId': 0,
                    'security': 'auto',
                    'tls': 'tls',
                    'sni': sni,
                    'net': 'tcp',
                  } else if (protocol == ProxyProtocol.shadowsocks) ...{
                    'method': 'aes-256-gcm',
                    'password': auth,
                  } else ...{
                    'password': auth,
                    'sni': sni,
                  },
                };
                Navigator.pop(
                  ctx,
                  ProxyNode(
                    id: 'node_${DateTime.now().microsecondsSinceEpoch}',
                    name: nameCtrl.text.trim().isNotEmpty
                        ? nameCtrl.text.trim()
                        : '$server:$port',
                    protocol: protocol,
                    server: server,
                    port: port,
                    params: params,
                    createdAt: DateTime.now(),
                  ),
                );
              },
              child: const Text('保存'),
            ),
          ],
        ),
      ),
    );

    if (created != null) {
      await widget.controller.addManualNode(created);
      _showMessage('已添加节点：${created.name}');
    }
    _disposeLater([nameCtrl, serverCtrl, portCtrl, authCtrl, sniCtrl]);
  }

  Future<void> _showNodeDetailSheet(ProxyNode node) async {
    final nameCtrl = TextEditingController(text: node.name);
    await showModalBottomSheet<void>(
      context: context,
      isScrollControlled: true,
      showDragHandle: true,
      builder: (ctx) {
        return Padding(
          padding: EdgeInsets.fromLTRB(
            16,
            0,
            16,
            MediaQuery.of(ctx).viewInsets.bottom + 16,
          ),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Row(
                children: [
                  _ProtocolBadge(protocol: node.protocol),
                  const SizedBox(width: 8),
                  Expanded(
                    child: Text(
                      node.name,
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: const TextStyle(
                        fontSize: 16,
                        fontWeight: FontWeight.w600,
                      ),
                    ),
                  ),
                ],
              ),
              const SizedBox(height: 12),
              Text(
                '${node.server}:${node.port}',
                style: TextStyle(
                  fontSize: 13,
                  color: Theme.of(ctx).colorScheme.onSurfaceVariant,
                ),
              ),
              const SizedBox(height: 12),
              TextField(
                controller: nameCtrl,
                decoration: const InputDecoration(
                  labelText: '修改节点备注',
                  isDense: true,
                  border: OutlineInputBorder(),
                ),
              ),
              const SizedBox(height: 12),
              Row(
                children: [
                  if (node.rawUri.isNotEmpty)
                    OutlinedButton.icon(
                      onPressed: () {
                        Clipboard.setData(ClipboardData(text: node.rawUri));
                        Navigator.pop(ctx);
                        _showMessage('已复制节点链接');
                      },
                      icon: const Icon(Icons.copy, size: 16),
                      label: const Text('复制链接'),
                    ),
                  const Spacer(),
                  TextButton(
                    onPressed: () async {
                      Navigator.pop(ctx);
                      await widget.controller.deleteNode(node.id);
                      _showMessage('已删除节点');
                    },
                    style: TextButton.styleFrom(
                      foregroundColor: const Color(0xFFFF3B30),
                    ),
                    child: const Text('删除'),
                  ),
                  const SizedBox(width: 8),
                  FilledButton(
                    onPressed: () async {
                      final trimmed = nameCtrl.text.trim();
                      Navigator.pop(ctx);
                      if (trimmed.isNotEmpty && trimmed != node.name) {
                        await widget.controller
                            .updateNode(node.copyWith(name: trimmed));
                      }
                    },
                    child: const Text('保存'),
                  ),
                ],
              ),
            ],
          ),
        );
      },
    );
    _disposeLater([nameCtrl]);
  }

  Future<void> _confirmDeleteSubscription(String groupName) async {
    final sub = widget.controller.subscriptions
        .where((s) => s.name == groupName)
        .firstOrNull;
    if (sub == null) return;
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('删除订阅'),
        content: Text('确定删除订阅「$groupName」及其下所有节点吗？'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('取消'),
          ),
          FilledButton(
            style: FilledButton.styleFrom(
              backgroundColor: const Color(0xFFFF3B30),
            ),
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('删除'),
          ),
        ],
      ),
    );
    if (confirmed == true) {
      await widget.controller.deleteSubscription(sub.id);
      _showMessage('已删除订阅「$groupName」');
    }
  }

  Future<void> _refreshGroup(String groupName) async {
    setState(() => _refreshingGroups.add(groupName));
    try {
      final count = await widget.controller.refreshGroup(groupName);
      if (count != null) {
        _showMessage(count >= 0 ? '分组「$groupName」已更新 ($count 节点)' : '订阅更新失败');
      }
    } finally {
      if (mounted) setState(() => _refreshingGroups.remove(groupName));
    }
  }

  @override
  Widget build(BuildContext context) {
    final c = widget.controller;
    final theme = Theme.of(context);
    final isDark = theme.brightness == Brightness.dark;
    final q = _searchQuery.trim().toLowerCase();
    final grouped = <String, List<ProxyNode>>{};
    for (final entry in c.groupedNodes.entries) {
      if (q.isEmpty) {
        grouped[entry.key] = entry.value;
      } else {
        final filtered = entry.value.where((n) {
          return n.name.toLowerCase().contains(q) ||
              n.server.toLowerCase().contains(q) ||
              n.protocol.shortLabel.toLowerCase().contains(q);
        }).toList();
        if (filtered.isNotEmpty) {
          grouped[entry.key] = filtered;
        }
      }
    }
    final subNames = c.subscriptions.map((s) => s.name).toSet();

    return CallbackShortcuts(
      bindings: {
        const SingleActivator(LogicalKeyboardKey.keyF, control: true):
            _openSearch,
        const SingleActivator(LogicalKeyboardKey.escape): () {
          if (_showSearch) _closeSearch();
        },
        const SingleActivator(LogicalKeyboardKey.keyV, control: true): () {
          final focused = FocusManager.instance.primaryFocus;
          if (!_searchFocusNode.hasFocus &&
              focused?.context?.widget is! EditableText) {
            _importClipboard();
          }
        },
      },
      child: Focus(
        autofocus: true,
        child: Scaffold(
          appBar: AppBar(
            title: _showSearch
                ? TextField(
                    controller: _searchCtrl,
                    focusNode: _searchFocusNode,
                    autofocus: true,
                    decoration: InputDecoration(
                      hintText: '搜索节点名称 / 地址 / 协议',
                      border: InputBorder.none,
                      isDense: true,
                      suffixIcon: IconButton(
                        tooltip: '关闭搜索',
                        visualDensity: VisualDensity.compact,
                        icon: const Icon(CupertinoIcons.xmark_circle_fill,
                            size: 16),
                        onPressed: _closeSearch,
                      ),
                    ),
                    onChanged: (v) => setState(() => _searchQuery = v),
                  )
                : const Text('MHBOX'),
            actions: [
              if (!_showSearch && c.nodes.isNotEmpty)
                IconButton(
                  tooltip: '搜索节点 (Ctrl+F)',
                  onPressed: _openSearch,
                  icon: const Icon(CupertinoIcons.search),
                ),
              if (Platform.isAndroid)
                IconButton(
                  tooltip: '扫描二维码',
                  onPressed: () => _scanQr(fromGallery: false),
                  icon: const Icon(CupertinoIcons.qrcode_viewfinder),
                ),
              IconButton(
                tooltip: '从剪贴板导入 (Ctrl+V)',
                onPressed: _importClipboard,
                icon: const Icon(CupertinoIcons.doc_on_clipboard),
              ),
              PopupMenuButton<String>(
                tooltip: '添加',
                icon: const Icon(CupertinoIcons.add_circled),
                onSelected: (value) {
                  if (value == 'scan') _scanQr(fromGallery: false);
                  if (value == 'gallery') _scanQr(fromGallery: true);
                  if (value == 'uri') _showAddUriDialog();
                  if (value == 'sub') _showAddSubscriptionDialog();
                  if (value == 'manual') _showManualNodeDialog();
                },
                itemBuilder: (ctx) => [
                  if (Platform.isAndroid) ...const [
                    PopupMenuItem(
                      value: 'scan',
                      child: Text('扫描二维码'),
                    ),
                    PopupMenuItem(
                      value: 'gallery',
                      child: Text('从相册识别二维码'),
                    ),
                  ],
                  const PopupMenuItem(
                    value: 'uri',
                    child: Text('粘贴节点链接'),
                  ),
                  const PopupMenuItem(
                    value: 'sub',
                    child: Text('添加订阅链接'),
                  ),
                  const PopupMenuItem(
                    value: 'manual',
                    child: Text('手动创建节点'),
                  ),
                ],
              ),
              const SizedBox(width: 4),
            ],
          ),
      body: ListView(
        padding: const EdgeInsets.fromLTRB(14, 4, 14, 24),
        children: [
          if (c.availableUpdate != null) ...[
            _buildUpdateBanner(c, theme),
            const SizedBox(height: 10),
          ],
          _buildControlCard(c, theme, isDark),
          if (c.lastError != null && c.lastError!.isNotEmpty) ...[
            const SizedBox(height: 10),
            Container(
              padding: const EdgeInsets.fromLTRB(12, 8, 6, 8),
              decoration: BoxDecoration(
                color: const Color(0xFFFF3B30).withValues(alpha: 0.12),
                borderRadius: BorderRadius.circular(12),
                border: Border.all(
                  color: const Color(0xFFFF3B30).withValues(alpha: 0.35),
                  width: 0.8,
                ),
              ),
              child: Row(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  const Padding(
                    padding: EdgeInsets.only(top: 2),
                    child: Icon(
                      CupertinoIcons.exclamationmark_circle_fill,
                      size: 16,
                      color: Color(0xFFFF3B30),
                    ),
                  ),
                  const SizedBox(width: 8),
                  Expanded(
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        Text(
                          c.lastError!,
                          style: const TextStyle(
                            fontSize: 12,
                            color: Color(0xFFD70015),
                            height: 1.35,
                          ),
                        ),
                        if (c.hasResidualOrphan) ...[
                          const SizedBox(height: 6),
                          InkWell(
                            onTap: () => _promptAdminElevation(
                              isCleanupOnly: true,
                            ),
                            child: const Text(
                              '以管理员身份重启并清理残留 →',
                              style: TextStyle(
                                fontSize: 12,
                                fontWeight: FontWeight.w600,
                                color: Color(0xFF007AFF),
                              ),
                            ),
                          ),
                        ],
                      ],
                    ),
                  ),
                  IconButton(
                    visualDensity: VisualDensity.compact,
                    padding: EdgeInsets.zero,
                    constraints: const BoxConstraints(
                      minWidth: 28,
                      minHeight: 28,
                    ),
                    icon: const Icon(
                      CupertinoIcons.xmark,
                      size: 14,
                      color: Color(0xFFD70015),
                    ),
                    onPressed: c.clearError,
                  ),
                ],
              ),
            ),
          ],
          const SizedBox(height: 14),
          if (c.nodes.isEmpty)
            _buildEmptyState(theme, isDark)
          else if (grouped.isEmpty)
            Container(
              padding: const EdgeInsets.all(24),
              decoration: BoxDecoration(
                color: theme.cardColor,
                borderRadius: BorderRadius.circular(14),
              ),
              child: const Center(child: Text('没有匹配的节点')),
            )
          else
            for (final entry in grouped.entries) ...[
              _buildGroupHeader(
                entry.key,
                entry.value.length,
                isSubscription: subNames.contains(entry.key),
                isRefreshing: _refreshingGroups.contains(entry.key),
                isCollapsed: _collapsedGroups.contains(entry.key),
              ),
              if (!_collapsedGroups.contains(entry.key))
                _buildGroupCard(entry.value, c, theme, isDark),
              const SizedBox(height: 12),
            ],
        ],
      ),
        ),
      ),
    );
  }

  Widget _buildUpdateBanner(AppController c, ThemeData theme) {
    final info = c.availableUpdate!;
    final pct = (c.updateProgress * 100).round();
    return InkWell(
      borderRadius: BorderRadius.circular(12),
      onTap: c.isDownloadingUpdate
          ? null
          : () async {
              final confirmed = await showDialog<bool>(
                context: context,
                builder: (ctx) => AlertDialog(
                  title: Text('发现新版本 v${info.version}'),
                  content: SingleChildScrollView(
                    child: Text(
                      info.notes.isNotEmpty
                          ? info.notes
                          : '包含最新功能优化与 Bug 修复，点击立即下载并覆盖升级。',
                    ),
                  ),
                  actions: [
                    TextButton(
                      onPressed: () => Navigator.pop(ctx, false),
                      child: const Text('稍后'),
                    ),
                    FilledButton(
                      onPressed: () => Navigator.pop(ctx, true),
                      child: const Text('立即更新'),
                    ),
                  ],
                ),
              );
              if (confirmed == true) {
                final msg = await c.downloadAndInstallUpdate();
                if (mounted) _showMessage(msg);
              }
            },
      child: Container(
        padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 10),
        decoration: BoxDecoration(
          color: const Color(0xFF007AFF).withValues(alpha: 0.12),
          borderRadius: BorderRadius.circular(12),
          border: Border.all(
            color: const Color(0xFF007AFF).withValues(alpha: 0.35),
            width: 0.8,
          ),
        ),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              children: [
                const Icon(
                  CupertinoIcons.arrow_down_circle_fill,
                  size: 16,
                  color: Color(0xFF007AFF),
                ),
                const SizedBox(width: 8),
                Expanded(
                  child: Text(
                    c.isDownloadingUpdate
                        ? '正在下载新版本 v${info.version} ($pct%)...'
                        : '发现新版本 v${info.version} · 点击立即更新',
                    style: const TextStyle(
                      fontSize: 13,
                      fontWeight: FontWeight.w600,
                      color: Color(0xFF007AFF),
                    ),
                  ),
                ),
              ],
            ),
            if (c.isDownloadingUpdate) ...[
              const SizedBox(height: 6),
              LinearProgressIndicator(value: c.updateProgress),
            ],
          ],
        ),
      ),
    );
  }

  Widget _buildControlCard(
    AppController c,
    ThemeData theme,
    bool isDark,
  ) {
    final selected = c.selectedNode;
    final statusColor =
        c.isConnected ? const Color(0xFF34C759) : const Color(0xFF8E8E93);
    final statusText = c.isBusy
        ? (c.isConnected ? '正在断开...' : '正在连接...')
        : (c.isConnected ? '已连接' : '未连接');

    return Container(
      decoration: BoxDecoration(
        color: theme.cardColor,
        borderRadius: BorderRadius.circular(14),
      ),
      child: Column(
        children: [
          Padding(
            padding: const EdgeInsets.fromLTRB(14, 12, 12, 10),
            child: Column(
              children: [
                Row(
                  children: [
                    Container(
                      width: 10,
                      height: 10,
                      decoration: BoxDecoration(
                        color: statusColor,
                        shape: BoxShape.circle,
                      ),
                    ),
                    const SizedBox(width: 10),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Row(
                            children: [
                              Text(
                                statusText,
                                style: const TextStyle(
                                  fontSize: 16,
                                  fontWeight: FontWeight.w600,
                                ),
                              ),
                              if (c.isConnected && c.settings.tunMode) ...[
                                const SizedBox(width: 8),
                                Container(
                                  padding: const EdgeInsets.symmetric(
                                    horizontal: 6,
                                    vertical: 1.5,
                                  ),
                                  decoration: BoxDecoration(
                                    color: const Color(0xFF5856D6)
                                        .withValues(alpha: 0.16),
                                    borderRadius: BorderRadius.circular(5),
                                  ),
                                  child: const Text(
                                    'TUN',
                                    style: TextStyle(
                                      fontSize: 10,
                                      fontWeight: FontWeight.w700,
                                      color: Color(0xFF5856D6),
                                      letterSpacing: 0.4,
                                    ),
                                  ),
                                ),
                              ],
                            ],
                          ),
                          const SizedBox(height: 2),
                          Text(
                            c.settings.routingMode == GlobalRoutingMode.direct
                                ? '直连模式（不经过节点）'
                                : (selected?.name ?? '尚未选择节点'),
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                            style: TextStyle(
                              fontSize: 12,
                              color: theme.colorScheme.onSurfaceVariant,
                            ),
                          ),
                        ],
                      ),
                    ),
                    if (c.isBusy)
                      const Padding(
                        padding: EdgeInsets.only(right: 12),
                        child: CupertinoActivityIndicator(),
                      )
                    else
                      Switch.adaptive(
                        value: c.isConnected,
                        activeTrackColor: const Color(0xFF34C759),
                        onChanged: (_) => _toggleConnection(),
                      ),
                  ],
                ),
                if (c.isConnected) ...[
                  const SizedBox(height: 10),
                  Container(
                    padding:
                        const EdgeInsets.symmetric(horizontal: 10, vertical: 7),
                    decoration: BoxDecoration(
                      color: isDark
                          ? const Color(0xFF2C2C2E)
                          : const Color(0xFFF2F2F7),
                      borderRadius: BorderRadius.circular(10),
                    ),
                    child: Row(
                      children: [
                        ValueListenableBuilder<TrafficSnapshot>(
                          valueListenable: c.trafficNotifier,
                          builder: (ctx, snap, _) => Row(
                            mainAxisSize: MainAxisSize.min,
                            children: [
                              Text(
                                '↑ ${TrafficMonitor.formatBytes(snap.upBytesPerSec)}/s',
                                style: const TextStyle(
                                  fontSize: 12,
                                  fontFeatures: [FontFeature.tabularFigures()],
                                ),
                              ),
                              const SizedBox(width: 12),
                              Text(
                                '↓ ${TrafficMonitor.formatBytes(snap.downBytesPerSec)}/s',
                                style: const TextStyle(
                                  fontSize: 12,
                                  fontFeatures: [FontFeature.tabularFigures()],
                                ),
                              ),
                            ],
                          ),
                        ),
                        const Spacer(),
                        if (Platform.isWindows) ...[
                          IconButton(
                            tooltip: '复制终端代理命令',
                            visualDensity: VisualDensity.compact,
                            padding: EdgeInsets.zero,
                            constraints: const BoxConstraints(
                              minWidth: 26,
                              minHeight: 24,
                            ),
                            icon: const Icon(
                              CupertinoIcons.chevron_left_slash_chevron_right,
                              size: 13.5,
                              color: Color(0xFF007AFF),
                            ),
                            onPressed: _copyTerminalProxyCommand,
                          ),
                          const SizedBox(width: 4),
                        ],
                        InkWell(
                          onTap: c.isTestingRealDelay ? null : c.testRealDelay,
                          borderRadius: BorderRadius.circular(6),
                          child: Padding(
                            padding: const EdgeInsets.symmetric(
                              horizontal: 6,
                              vertical: 2,
                            ),
                            child: c.isTestingRealDelay
                                ? const CupertinoActivityIndicator(radius: 7)
                                : Text(
                                    c.realDelayMs == null
                                        ? '真连接测试'
                                        : (c.realDelayMs! < 0
                                            ? '超时'
                                            : '${c.realDelayMs} ms'),
                                    style: TextStyle(
                                      fontSize: 12,
                                      fontWeight: FontWeight.w600,
                                      color: _latencyColor(c.realDelayMs) ??
                                          const Color(0xFF007AFF),
                                    ),
                                  ),
                          ),
                        ),
                      ],
                    ),
                  ),
                ],
              ],
            ),
          ),
          Divider(height: 0.5, indent: 14, color: theme.dividerColor),
          ListTile(
            dense: true,
            leading: const Icon(
              CupertinoIcons.arrow_branch,
              size: 19,
              color: Color(0xFF007AFF),
            ),
            title: const Text('全局路由', style: TextStyle(fontSize: 15)),
            trailing: Row(
              mainAxisSize: MainAxisSize.min,
              children: [
                Text(
                  c.settings.routingMode.label,
                  style: TextStyle(
                    fontSize: 14,
                    color: theme.colorScheme.onSurfaceVariant,
                  ),
                ),
                const SizedBox(width: 4),
                Icon(
                  CupertinoIcons.chevron_right,
                  size: 15,
                  color: theme.colorScheme.onSurfaceVariant,
                ),
              ],
            ),
            onTap: _pickRoutingMode,
          ),
          if (Platform.isWindows) ...[
            Divider(height: 0.5, indent: 14, color: theme.dividerColor),
            Padding(
              padding: const EdgeInsets.fromLTRB(14, 6, 10, 6),
              child: Row(
                children: [
                  const Icon(
                    CupertinoIcons.shield_lefthalf_fill,
                    size: 19,
                    color: Color(0xFF5856D6),
                  ),
                  const SizedBox(width: 12),
                  Expanded(
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        const Text(
                          '虚拟网卡 (TUN)',
                          style: TextStyle(fontSize: 15),
                        ),
                        Text(
                          c.settings.tunMode
                              ? '已启用 · 当前按「${c.settings.routingMode.label}」接管全局流量'
                              : (c.isAdministrator
                                  ? '接管全部应用流量，搭配全局路由使用'
                                  : '接管全部应用流量（开启需管理员权限）'),
                          maxLines: 1,
                          overflow: TextOverflow.ellipsis,
                          style: TextStyle(
                            fontSize: 11.5,
                            color: theme.colorScheme.onSurfaceVariant,
                          ),
                        ),
                      ],
                    ),
                  ),
                  Transform.scale(
                    scale: 0.85,
                    child: Switch.adaptive(
                      value: c.settings.tunMode,
                      activeTrackColor: const Color(0xFF5856D6),
                      onChanged: (v) async {
                        final ok = await c.setTunMode(v);
                        if (!ok && mounted && c.needsAdminElevation) {
                          await _promptAdminElevation();
                        }
                      },
                    ),
                  ),
                ],
              ),
            ),
          ],
          Divider(height: 0.5, indent: 14, color: theme.dividerColor),
          ListTile(
            dense: true,
            leading: const Icon(
              CupertinoIcons.speedometer,
              size: 19,
              color: Color(0xFF34C759),
            ),
            title: const Text('连通性测试', style: TextStyle(fontSize: 15)),
            trailing: Row(
              mainAxisSize: MainAxisSize.min,
              children: [
                if (c.nodes.length > 1)
                  IconButton(
                    tooltip: '按延迟排序',
                    visualDensity: VisualDensity.compact,
                    icon: const Icon(
                      CupertinoIcons.sort_up,
                      size: 17,
                      color: Color(0xFF007AFF),
                    ),
                    onPressed: () async {
                      await c.sortNodesByLatency();
                      _showMessage('已按延迟从低到高排序');
                    },
                  ),
                if (c.isTestingAll)
                  const Padding(
                    padding: EdgeInsets.only(right: 4),
                    child: CupertinoActivityIndicator(radius: 8),
                  )
                else
                  Icon(
                    CupertinoIcons.chevron_right,
                    size: 15,
                    color: theme.colorScheme.onSurfaceVariant,
                  ),
              ],
            ),
            onTap: c.isTestingAll || c.nodes.isEmpty
                ? null
                : () async {
                    await c.testAllNodes();
                    _showMessage('节点延迟测试完成');
                  },
          ),
        ],
      ),
    );
  }

  Widget _buildGroupHeader(
    String name,
    int count, {
    required bool isSubscription,
    required bool isRefreshing,
    required bool isCollapsed,
  }) {
    return Padding(
      padding: const EdgeInsets.fromLTRB(6, 0, 4, 6),
      child: Row(
        children: [
          InkWell(
            borderRadius: BorderRadius.circular(6),
            onTap: () {
              setState(() {
                if (isCollapsed) {
                  _collapsedGroups.remove(name);
                } else {
                  _collapsedGroups.add(name);
                }
              });
            },
            child: Row(
              children: [
                Icon(
                  isCollapsed
                      ? CupertinoIcons.chevron_right
                      : CupertinoIcons.chevron_down,
                  size: 14,
                  color: const Color(0xFF8E8E93),
                ),
                const SizedBox(width: 4),
                Text(
                  '$name ($count)',
                  style: const TextStyle(
                    fontSize: 12,
                    fontWeight: FontWeight.w600,
                    color: Color(0xFF8E8E93),
                  ),
                ),
              ],
            ),
          ),
          const Spacer(),
          if (isSubscription) ...[
            InkWell(
              borderRadius: BorderRadius.circular(6),
              onTap: isRefreshing ? null : () => _refreshGroup(name),
              child: Padding(
                padding: const EdgeInsets.symmetric(horizontal: 6, vertical: 2),
                child: isRefreshing
                    ? const CupertinoActivityIndicator(radius: 6)
                    : const Icon(
                        CupertinoIcons.refresh,
                        size: 15,
                        color: Color(0xFF007AFF),
                      ),
              ),
            ),
            InkWell(
              borderRadius: BorderRadius.circular(6),
              onTap: () => _confirmDeleteSubscription(name),
              child: const Padding(
                padding: EdgeInsets.symmetric(horizontal: 4, vertical: 2),
                child: Icon(
                  CupertinoIcons.trash,
                  size: 14,
                  color: Color(0xFFFF3B30),
                ),
              ),
            ),
          ],
        ],
      ),
    );
  }

  Widget _buildGroupCard(
    List<ProxyNode> nodes,
    AppController c,
    ThemeData theme,
    bool isDark,
  ) {
    final selectedId = c.selectedNode?.id;
    return Container(
      decoration: BoxDecoration(
        color: theme.cardColor,
        borderRadius: BorderRadius.circular(14),
      ),
      child: Column(
        children: [
          for (var i = 0; i < nodes.length; i++) ...[
            _buildNodeRow(nodes[i], nodes[i].id == selectedId, theme),
            if (i != nodes.length - 1)
              Divider(height: 0.5, indent: 36, color: theme.dividerColor),
          ],
        ],
      ),
    );
  }

  Widget _buildNodeRow(ProxyNode node, bool isSelected, ThemeData theme) {
    final latency = node.latencyMs;
    final latencyColor = _latencyColor(latency);
    final latencyText = latency == null
        ? ''
        : (latency < 0 ? '超时' : '${latency}ms');

    return InkWell(
      borderRadius: BorderRadius.circular(12),
      onTap: () => widget.controller.selectNode(node.id),
      child: Padding(
        padding: const EdgeInsets.fromLTRB(12, 10, 6, 10),
        child: Row(
          children: [
            Container(
              width: 8,
              height: 8,
              decoration: BoxDecoration(
                shape: BoxShape.circle,
                color: isSelected
                    ? const Color(0xFF007AFF)
                    : Colors.transparent,
              ),
            ),
            const SizedBox(width: 10),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text(
                    node.name,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(
                      fontSize: 14,
                      fontWeight:
                          isSelected ? FontWeight.w600 : FontWeight.w400,
                    ),
                  ),
                  const SizedBox(height: 3),
                  Row(
                    children: [
                      _ProtocolBadge(protocol: node.protocol),
                      const SizedBox(width: 6),
                      Expanded(
                        child: Text(
                          '${node.server}:${node.port}',
                          maxLines: 1,
                          overflow: TextOverflow.ellipsis,
                          style: TextStyle(
                            fontSize: 11,
                            color: theme.colorScheme.onSurfaceVariant,
                          ),
                        ),
                      ),
                    ],
                  ),
                ],
              ),
            ),
            if (latencyText.isNotEmpty)
              Padding(
                padding: const EdgeInsets.only(right: 4),
                child: Text(
                  latencyText,
                  style: TextStyle(
                    fontSize: 12,
                    fontWeight: FontWeight.w600,
                    color: latencyColor,
                    fontFeatures: const [FontFeature.tabularFigures()],
                  ),
                ),
              ),
            IconButton(
              visualDensity: VisualDensity.compact,
              tooltip: '节点详情',
              icon: const Icon(
                CupertinoIcons.info_circle,
                size: 18,
                color: Color(0xFF007AFF),
              ),
              onPressed: () => _showNodeDetailSheet(node),
            ),
          ],
        ),
      ),
    );
  }

  Widget _buildEmptyState(ThemeData theme, bool isDark) {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 20, vertical: 30),
      decoration: BoxDecoration(
        color: theme.cardColor,
        borderRadius: BorderRadius.circular(14),
      ),
      child: Column(
        children: [
          const Icon(
            CupertinoIcons.paperplane,
            size: 42,
            color: Color(0xFF007AFF),
          ),
          const SizedBox(height: 12),
          const Text(
            '还没有可用节点',
            style: TextStyle(fontSize: 16, fontWeight: FontWeight.w600),
          ),
          const SizedBox(height: 6),
          Text(
            '支持 VLESS / VMess / Trojan / SS / Hysteria2 链接及订阅导入',
            textAlign: TextAlign.center,
            style: TextStyle(
              fontSize: 12,
              color: theme.colorScheme.onSurfaceVariant,
            ),
          ),
          const SizedBox(height: 16),
          Wrap(
            spacing: 8,
            runSpacing: 8,
            alignment: WrapAlignment.center,
            children: [
              if (Platform.isAndroid)
                FilledButton.icon(
                  onPressed: () => _scanQr(fromGallery: false),
                  icon: const Icon(CupertinoIcons.qrcode_viewfinder, size: 16),
                  label: const Text('扫码导入'),
                ),
              FilledButton.icon(
                onPressed: _importClipboard,
                icon: const Icon(CupertinoIcons.doc_on_clipboard, size: 16),
                label: const Text('剪贴板导入'),
              ),
              OutlinedButton.icon(
                onPressed: () async {
                  await widget.controller.addSampleNodes();
                  _showMessage('已添加 3 个示例演示节点');
                },
                icon: const Icon(CupertinoIcons.sparkles, size: 16),
                label: const Text('添加示例节点'),
              ),
            ],
          ),
        ],
      ),
    );
  }

  Color? _latencyColor(int? ms) {
    if (ms == null) return null;
    if (ms < 0) return const Color(0xFFFF3B30);
    if (ms < 150) return const Color(0xFF34C759);
    if (ms < 400) return const Color(0xFFFF9500);
    return const Color(0xFFFF3B30);
  }
}

class _ProtocolBadge extends StatelessWidget {
  const _ProtocolBadge({required this.protocol});

  final ProxyProtocol protocol;

  @override
  Widget build(BuildContext context) {
    final color = protocol.badgeColor;
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 5, vertical: 1),
      decoration: BoxDecoration(
        color: color.withValues(alpha: 0.14),
        borderRadius: BorderRadius.circular(4),
      ),
      child: Text(
        protocol.shortLabel,
        style: TextStyle(
          fontSize: 9.5,
          fontWeight: FontWeight.w700,
          color: color,
          letterSpacing: 0.3,
        ),
      ),
    );
  }
}
