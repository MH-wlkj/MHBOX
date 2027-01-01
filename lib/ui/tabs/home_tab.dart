import 'dart:io';

import 'package:cupertino_ui/cupertino_ui.dart';
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';

import '../../models/app_settings.dart';
import '../../models/proxy_node.dart';
import '../../services/android_vpn_service.dart';
import '../../services/traffic_monitor.dart';
import '../../services/uri_parser.dart';
import '../../services/windows_startup.dart';
import '../../state/app_controller.dart';
import '../widgets/ios_icon_badge.dart';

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
    final c = widget.controller;
    final quickCtrl = TextEditingController();
    final nameCtrl = TextEditingController();
    final serverCtrl = TextEditingController();
    final portCtrl = TextEditingController(text: '1080');
    final userCtrl = TextEditingController();
    final passCtrl = TextEditingController();
    String? selectedDetourId;
    String? parseHint;
    bool parseError = false;
    bool updatingFields = false;

    bool applyParsed(String raw, StateSetter setModalState) {
      final trimmed = raw.trim();
      if (trimmed.isEmpty) {
        setModalState(() {
          parseHint = null;
          parseError = false;
        });
        return false;
      }
      final sp = UriParser.parseSocks5Spec(trimmed);
      if (sp == null) {
        setModalState(() {
          parseHint = '未识别格式，示例：1.2.3.4:1080:user:pass';
          parseError = true;
        });
        return false;
      }
      updatingFields = true;
      final host = sp['host'] as String;
      final port = sp['port'] as int;
      final user = sp['username'] as String;
      final pass = sp['password'] as String;
      final remark = sp['remark'] as String;
      serverCtrl.text = host;
      portCtrl.text = port.toString();
      userCtrl.text = user;
      passCtrl.text = pass;
      if (nameCtrl.text.trim().isEmpty) {
        nameCtrl.text = remark.isNotEmpty ? remark : 'SOCKS5 · $host:$port';
      }
      updatingFields = false;
      setModalState(() {
        parseHint = user.isEmpty
            ? '已自动识别：$host:$port（无鉴权）'
            : '已自动识别：$host:$port · 含账号密码';
        parseError = false;
      });
      return true;
    }

    final created = await showDialog<ProxyNode>(
      context: context,
      builder: (ctx) => StatefulBuilder(
        builder: (ctx, setModalState) {
          final detourNode = c.findNodeById(selectedDetourId);
          return AlertDialog(
            title: const Text('添加落地 SOCKS5'),
            content: SingleChildScrollView(
              child: Column(
                mainAxisSize: MainAxisSize.min,
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  Row(
                    children: [
                      const Expanded(
                        child: Text(
                          '快捷粘贴自动识别',
                          style: TextStyle(fontSize: 12, fontWeight: FontWeight.w600),
                        ),
                      ),
                      TextButton.icon(
                        onPressed: () async {
                          final data = await Clipboard.getData(Clipboard.kTextPlain);
                          final raw = (data?.text ?? '').trim();
                          final firstLine = raw.split(RegExp(r'[\r\n]+')).first.trim();
                          if (firstLine.isNotEmpty) {
                            quickCtrl.text = firstLine;
                          }
                          applyParsed(firstLine, setModalState);
                        },
                        icon: const Icon(CupertinoIcons.doc_on_clipboard, size: 15),
                        label: const Text('从剪贴板识别', style: TextStyle(fontSize: 12)),
                      ),
                    ],
                  ),
                  TextField(
                    controller: quickCtrl,
                    decoration: const InputDecoration(
                      hintText: 'IP:端口:用户名:密码',
                      isDense: true,
                      border: OutlineInputBorder(),
                    ),
                    onChanged: (v) {
                      if (!updatingFields) applyParsed(v, setModalState);
                    },
                  ),
                  if (parseHint != null) ...[
                    const SizedBox(height: 6),
                    Text(
                      parseHint!,
                      style: TextStyle(
                        fontSize: 12,
                        color: parseError
                            ? const Color(0xFFFF3B30)
                            : const Color(0xFF34C759),
                      ),
                    ),
                  ],
                  const SizedBox(height: 12),
                  TextField(
                    controller: nameCtrl,
                    decoration: const InputDecoration(
                      labelText: '节点备注（可选）',
                      isDense: true,
                      border: OutlineInputBorder(),
                    ),
                  ),
                  const SizedBox(height: 10),
                  Row(
                    children: [
                      Expanded(
                        flex: 7,
                        child: TextField(
                          controller: serverCtrl,
                          decoration: const InputDecoration(
                            labelText: '服务器 IP / 域名',
                            isDense: true,
                            border: OutlineInputBorder(),
                          ),
                        ),
                      ),
                      const SizedBox(width: 8),
                      Expanded(
                        flex: 3,
                        child: TextField(
                          controller: portCtrl,
                          keyboardType: TextInputType.number,
                          decoration: const InputDecoration(
                            labelText: '端口',
                            isDense: true,
                            border: OutlineInputBorder(),
                          ),
                        ),
                      ),
                    ],
                  ),
                  const SizedBox(height: 10),
                  Row(
                    children: [
                      Expanded(
                        child: TextField(
                          controller: userCtrl,
                          decoration: const InputDecoration(
                            labelText: '用户名（可选）',
                            isDense: true,
                            border: OutlineInputBorder(),
                          ),
                        ),
                      ),
                      const SizedBox(width: 8),
                      Expanded(
                        child: TextField(
                          controller: passCtrl,
                          decoration: const InputDecoration(
                            labelText: '密码（可选）',
                            isDense: true,
                            border: OutlineInputBorder(),
                          ),
                        ),
                      ),
                    ],
                  ),
                  const SizedBox(height: 12),
                  DropdownButtonFormField<String?>(
                    initialValue: selectedDetourId,
                    isExpanded: true,
                    decoration: const InputDecoration(
                      labelText: '前置代理（链式转发，可选）',
                      isDense: true,
                      border: OutlineInputBorder(),
                    ),
                    items: [
                      const DropdownMenuItem<String?>(
                        value: null,
                        child: Text('无（直连连接）'),
                      ),
                      ...c.nodes.map(
                        (n) => DropdownMenuItem<String?>(
                          value: n.id,
                          child: Text(
                            '[${n.protocol.shortLabel}] ${n.name}',
                            overflow: TextOverflow.ellipsis,
                          ),
                        ),
                      ),
                    ],
                    onChanged: (v) => setModalState(() => selectedDetourId = v),
                  ),
                  const SizedBox(height: 6),
                  Text(
                    detourNode == null
                        ? '直连落地，创建后也可在节点详情中随时修改前置代理'
                        : '链路预览：本机 → ${detourNode.name} → SOCKS5 落地',
                    style: TextStyle(
                      fontSize: 11.5,
                      color: detourNode == null
                          ? Theme.of(ctx).colorScheme.onSurfaceVariant
                          : const Color(0xFF5856D6),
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
                  var server = serverCtrl.text.trim();
                  var port = int.tryParse(portCtrl.text.trim()) ?? 0;
                  if (server.isEmpty || port < 1 || port > 65535) {
                    if (!applyParsed(quickCtrl.text, setModalState)) return;
                    server = serverCtrl.text.trim();
                    port = int.tryParse(portCtrl.text.trim()) ?? 0;
                  }
                  if (server.isEmpty || port < 1 || port > 65535) return;
                  final user = userCtrl.text.trim();
                  final pass = passCtrl.text;
                  final formattedHost = server.contains(':') ? '[$server]' : server;
                  final canonical = (user.isNotEmpty || pass.isNotEmpty)
                      ? '$formattedHost:$port:$user:$pass'
                      : '$formattedHost:$port';
                  Navigator.pop(
                    ctx,
                    ProxyNode(
                      id: 'node_${DateTime.now().microsecondsSinceEpoch}',
                      name: nameCtrl.text.trim().isNotEmpty
                          ? nameCtrl.text.trim()
                          : 'SOCKS5 · $server:$port',
                      protocol: ProxyProtocol.socks5,
                      server: server,
                      port: port,
                      rawUri: canonical,
                      detourNodeId: selectedDetourId,
                      params: {
                        'username': user,
                        'password': pass,
                      },
                      createdAt: DateTime.now(),
                    ),
                  );
                },
                child: const Text('添加落地节点'),
              ),
            ],
          );
        },
      ),
    );

    if (created != null) {
      await widget.controller.addManualNode(created);
      _showMessage('已添加落地 SOCKS5：${created.name}');
    }
    _disposeLater([quickCtrl, nameCtrl, serverCtrl, portCtrl, userCtrl, passCtrl]);
  }

  Future<void> _showNodeDetailSheet(ProxyNode initialNode) async {
    final c = widget.controller;
    final nameCtrl = TextEditingController(text: initialNode.name);
    var currentDetourId = initialNode.detourNodeId;

    await showModalBottomSheet<void>(
      context: context,
      isScrollControlled: true,
      showDragHandle: true,
      builder: (ctx) => StatefulBuilder(
        builder: (ctx, setModalState) {
          final liveNode = c.findNodeById(initialNode.id) ?? initialNode;
          final detourNode = c.findNodeById(currentDetourId);
          final candidates = c.nodes
              .where((cand) =>
                  cand.id != liveNode.id &&
                  !c.wouldCreateDetourCycle(liveNode.id, cand.id))
              .toList();

          Future<void> pickDetour() async {
            final chosen = await showModalBottomSheet<String?>(
              context: ctx,
              showDragHandle: true,
              builder: (pickerCtx) => SafeArea(
                child: Column(
                  mainAxisSize: MainAxisSize.min,
                  children: [
                    const Padding(
                      padding: EdgeInsets.only(bottom: 8),
                      child: Text(
                        '代理通过（链式前置节点）',
                        style: TextStyle(
                          fontSize: 16,
                          fontWeight: FontWeight.w600,
                        ),
                      ),
                    ),
                    Flexible(
                      child: ListView(
                        shrinkWrap: true,
                        children: [
                          ListTile(
                            leading: const IosIconBadge(
                              icon: CupertinoIcons.bolt_fill,
                              color: Color(0xFF8E8E93),
                              size: 26,
                              iconSize: 14,
                            ),
                            title: const Text('无（直连连接）'),
                            trailing: currentDetourId == null
                                ? const Icon(Icons.check,
                                    color: Color(0xFF007AFF))
                                : null,
                            onTap: () => Navigator.pop(pickerCtx, ''),
                          ),
                          for (final cand in candidates)
                            ListTile(
                              leading: _ProtocolBadge(protocol: cand.protocol),
                              title: Text(
                                cand.name,
                                maxLines: 1,
                                overflow: TextOverflow.ellipsis,
                              ),
                              subtitle: Text(
                                '${cand.server}:${cand.port}',
                                maxLines: 1,
                                overflow: TextOverflow.ellipsis,
                              ),
                              trailing: currentDetourId == cand.id
                                  ? const Icon(Icons.check,
                                      color: Color(0xFF007AFF))
                                  : null,
                              onTap: () => Navigator.pop(pickerCtx, cand.id),
                            ),
                        ],
                      ),
                    ),
                    const SizedBox(height: 8),
                  ],
                ),
              ),
            );
            if (chosen == null) return;
            setModalState(() => currentDetourId = chosen.isEmpty ? null : chosen);
          }

          final previewChain = currentDetourId == null
              ? '本机 → ${liveNode.name}'
              : '本机 → ${c.formatNodeChainLabel(liveNode.copyWith(detourNodeId: currentDetourId))}';

          return Padding(
            padding: EdgeInsets.fromLTRB(
              16,
              0,
              16,
              MediaQuery.of(ctx).viewInsets.bottom + 18,
            ),
            child: Column(
              mainAxisSize: MainAxisSize.min,
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Row(
                  children: [
                    _ProtocolBadge(protocol: liveNode.protocol),
                    const SizedBox(width: 8),
                    Expanded(
                      child: Text(
                        liveNode.name,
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
                const SizedBox(height: 6),
                Text(
                  '${liveNode.server}:${liveNode.port}',
                  style: TextStyle(
                    fontSize: 12.5,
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
                Container(
                  decoration: BoxDecoration(
                    color: const Color(0xFFF2F2F7),
                    borderRadius: BorderRadius.circular(12),
                  ),
                  child: ListTile(
                    dense: true,
                    leading: const IosIconBadge(
                      icon: CupertinoIcons.link,
                      color: Color(0xFF5856D6),
                      size: 26,
                      iconSize: 14,
                    ),
                    title: const Text('代理通过（链式前置）'),
                    subtitle: Text(
                      detourNode != null ? previewChain : '无（直连连接）',
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: TextStyle(
                        fontSize: 11.5,
                        color: detourNode != null
                            ? const Color(0xFF5856D6)
                            : const Color(0xFF8E8E93),
                      ),
                    ),
                    trailing: const Icon(
                      CupertinoIcons.chevron_right,
                      size: 15,
                      color: Color(0xFF8E8E93),
                    ),
                    onTap: candidates.isEmpty ? null : pickDetour,
                  ),
                ),
                const SizedBox(height: 14),
                Row(
                  children: [
                    if (liveNode.rawUri.isNotEmpty)
                      OutlinedButton.icon(
                        onPressed: () {
                          Clipboard.setData(
                            ClipboardData(text: liveNode.rawUri),
                          );
                          Navigator.pop(ctx);
                          _showMessage('已复制节点链接');
                        },
                        icon: const Icon(Icons.copy, size: 15),
                        label: const Text('复制'),
                      ),
                    const Spacer(),
                    TextButton(
                      onPressed: () async {
                        Navigator.pop(ctx);
                        await c.deleteNode(liveNode.id);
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
                        final detourChanged =
                            currentDetourId != liveNode.detourNodeId;
                        Navigator.pop(ctx);
                        if (trimmed.isNotEmpty && trimmed != liveNode.name) {
                          await c.updateNode(liveNode.copyWith(name: trimmed));
                        }
                        if (detourChanged) {
                          await c.setNodeDetour(liveNode.id, currentDetourId);
                          _showMessage(
                            currentDetourId == null
                                ? '已取消链式前置代理'
                                : '已保存链式代理链路',
                          );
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
      ),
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
            leading: !_showSearch && Platform.isAndroid
                ? IconButton(
                    tooltip: '扫描二维码',
                    onPressed: () => _scanQr(fromGallery: false),
                    icon: const Icon(CupertinoIcons.qrcode_viewfinder),
                  )
                : null,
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
                : Row(
                    mainAxisSize: MainAxisSize.min,
                    children: [
                      if (!Platform.isAndroid) ...[
                        const IosIconBadge(
                          icon: CupertinoIcons.paperplane_fill,
                          color: Color(0xFF007AFF),
                          size: 26,
                          iconSize: 15,
                        ),
                        const SizedBox(width: 8),
                      ],
                      const Text('MHBOX'),
                    ],
                  ),
            actions: [
              if (!_showSearch)
                Padding(
                  padding: const EdgeInsets.only(right: 2),
                  child: Center(
                    child: InkWell(
                      borderRadius: BorderRadius.circular(14),
                      onTap: () async {
                        final ok = await AndroidSingBoxService.openExternalUrl(
                          'https://www.778proxy.com',
                        );
                        if (!ok && mounted) {
                          _showMessage('无法打开浏览器，请访问 www.778proxy.com');
                        }
                      },
                      child: Container(
                        padding: const EdgeInsets.symmetric(
                          horizontal: 10,
                          vertical: 5,
                        ),
                        decoration: BoxDecoration(
                          color: const Color(0xFF007AFF).withValues(alpha: 0.12),
                          borderRadius: BorderRadius.circular(14),
                          border: Border.all(
                            color: const Color(0xFF007AFF).withValues(alpha: 0.35),
                            width: 0.8,
                          ),
                        ),
                        child: const Text(
                          '购买节点',
                          style: TextStyle(
                            fontSize: 12,
                            fontWeight: FontWeight.w600,
                            color: Color(0xFF007AFF),
                          ),
                        ),
                      ),
                    ),
                  ),
                ),
              if (!_showSearch && c.nodes.isNotEmpty)
                IconButton(
                  tooltip: '搜索节点 (Ctrl+F)',
                  onPressed: _openSearch,
                  icon: const Icon(CupertinoIcons.search),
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
                    child: Text('添加落地 SOCKS5'),
                  ),
                ],
              ),
              const SizedBox(width: 4),
            ],
          ),
      body: ListView(
        padding: const EdgeInsets.fromLTRB(14, 12, 14, 24),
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
                    IosIconBadge(
                      icon: CupertinoIcons.paperplane_fill,
                      color: c.isConnected
                          ? const Color(0xFF34C759)
                          : const Color(0xFF007AFF),
                      size: 36,
                      iconSize: 19,
                    ),
                    const SizedBox(width: 12),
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
                                : (selected != null
                                    ? c.formatNodeChainLabel(selected)
                                    : '尚未选择节点'),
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
          Divider(height: 0.5, indent: 56, color: theme.dividerColor),
          ListTile(
            dense: true,
            leading: const IosIconBadge(
              icon: CupertinoIcons.arrow_branch,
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
            Divider(height: 0.5, indent: 56, color: theme.dividerColor),
            Padding(
              padding: const EdgeInsets.fromLTRB(16, 8, 10, 8),
              child: Row(
                children: [
                  const IosIconBadge(
                    icon: CupertinoIcons.shield_lefthalf_fill,
                    color: Color(0xFF5856D6),
                  ),
                  const SizedBox(width: 14),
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
          Divider(height: 0.5, indent: 56, color: theme.dividerColor),
          ListTile(
            dense: true,
            leading: const IosIconBadge(
              icon: CupertinoIcons.speedometer,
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
    final c = widget.controller;
    final latency = node.latencyMs;
    final isPinging = c.testingNodeIds.contains(node.id);
    final detourNode = c.findNodeById(node.detourNodeId);
    final latencyColor = _latencyColor(latency);
    final latencyText =
        latency == null ? '测速' : (latency < 0 ? '超时' : '${latency}ms');

    return InkWell(
      borderRadius: BorderRadius.circular(12),
      onTap: () => c.selectNode(node.id),
      child: Padding(
        padding: const EdgeInsets.fromLTRB(12, 10, 4, 10),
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
                      fontSize: 14.5,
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
                            fontSize: 11.5,
                            color: theme.colorScheme.onSurfaceVariant,
                          ),
                        ),
                      ),
                    ],
                  ),
                  if (detourNode != null) ...[
                    const SizedBox(height: 4),
                    Container(
                      padding: const EdgeInsets.symmetric(
                        horizontal: 6,
                        vertical: 1.5,
                      ),
                      decoration: BoxDecoration(
                        color: const Color(0xFF5856D6).withValues(alpha: 0.12),
                        borderRadius: BorderRadius.circular(5),
                      ),
                      child: Row(
                        mainAxisSize: MainAxisSize.min,
                        children: [
                          const Icon(
                            CupertinoIcons.link,
                            size: 10,
                            color: Color(0xFF5856D6),
                          ),
                          const SizedBox(width: 3),
                          Flexible(
                            child: Text(
                              '经由: ${detourNode.name}',
                              maxLines: 1,
                              overflow: TextOverflow.ellipsis,
                              style: const TextStyle(
                                fontSize: 10,
                                fontWeight: FontWeight.w600,
                                color: Color(0xFF5856D6),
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
            // 独立可点击延迟热区：点击单独测速该节点，不误触切换
            InkWell(
              borderRadius: BorderRadius.circular(8),
              onTap: isPinging ? null : () => c.testSingleNode(node.id),
              child: Container(
                constraints: const BoxConstraints(minWidth: 50, minHeight: 30),
                alignment: Alignment.centerRight,
                padding: const EdgeInsets.symmetric(horizontal: 6, vertical: 4),
                child: isPinging
                    ? const CupertinoActivityIndicator(radius: 6.5)
                    : Text(
                        latencyText,
                        style: TextStyle(
                          fontSize: 12,
                          fontWeight: latency == null
                              ? FontWeight.w500
                              : FontWeight.w600,
                          color: latencyColor ??
                              theme.colorScheme.onSurfaceVariant
                                  .withValues(alpha: 0.7),
                          fontFeatures: const [FontFeature.tabularFigures()],
                        ),
                      ),
              ),
            ),
            IconButton(
              visualDensity: VisualDensity.compact,
              tooltip: '节点详情与链式代理',
              icon: const Icon(
                CupertinoIcons.info_circle,
                size: 19,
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
