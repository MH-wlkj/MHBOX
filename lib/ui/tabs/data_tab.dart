import 'package:cupertino_ui/cupertino_ui.dart';
import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';

import '../../services/traffic_monitor.dart';
import '../../state/app_controller.dart';

/// 数据页：实时速率、累计流量统计与 sing-box 内核日志终端（局部刷新 + 轻量 Text 渲染）。
class DataTab extends StatelessWidget {
  const DataTab({super.key, required this.controller});

  final AppController controller;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);

    return Scaffold(
      appBar: AppBar(
        title: const Text('数据'),
        actions: [
          ValueListenableBuilder<int>(
            valueListenable: controller.logVersionNotifier,
            builder: (ctx, _, _) {
              final logs = controller.logs;
              return Row(
                mainAxisSize: MainAxisSize.min,
                children: [
                  IconButton(
                    tooltip: '复制全部日志',
                    onPressed: logs.isEmpty
                        ? null
                        : () {
                            Clipboard.setData(
                              ClipboardData(text: logs.join('\n')),
                            );
                            ScaffoldMessenger.of(ctx).showSnackBar(
                              const SnackBar(
                                content: Text('已复制全部日志'),
                                behavior: SnackBarBehavior.floating,
                                duration: Duration(seconds: 2),
                              ),
                            );
                          },
                    icon: const Icon(CupertinoIcons.doc_on_doc),
                  ),
                  IconButton(
                    tooltip: '清空日志',
                    onPressed: logs.isEmpty ? null : controller.clearLogs,
                    icon: const Icon(CupertinoIcons.trash, color: Color(0xFFFF3B30)),
                  ),
                ],
              );
            },
          ),
          const SizedBox(width: 4),
        ],
      ),
      body: Padding(
        padding: const EdgeInsets.fromLTRB(14, 12, 14, 14),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            ValueListenableBuilder<TrafficSnapshot>(
              valueListenable: controller.trafficNotifier,
              builder: (ctx, t, _) {
                return Column(
                  children: [
                    Row(
                      children: [
                        Expanded(
                          child: _StatCard(
                            title: '下载速率',
                            value:
                                '${TrafficMonitor.formatBytes(t.downBytesPerSec)}/s',
                            icon: CupertinoIcons.arrow_down,
                            color: const Color(0xFF007AFF),
                          ),
                        ),
                        const SizedBox(width: 10),
                        Expanded(
                          child: _StatCard(
                            title: '上传速率',
                            value:
                                '${TrafficMonitor.formatBytes(t.upBytesPerSec)}/s',
                            icon: CupertinoIcons.arrow_up,
                            color: const Color(0xFF34C759),
                          ),
                        ),
                      ],
                    ),
                    const SizedBox(height: 10),
                    Row(
                      children: [
                        Expanded(
                          child: _StatCard(
                            title: '累计下载',
                            value: TrafficMonitor.formatBytes(t.totalDownBytes),
                            icon: CupertinoIcons.cloud_download,
                            color: const Color(0xFF5856D6),
                          ),
                        ),
                        const SizedBox(width: 10),
                        Expanded(
                          child: _StatCard(
                            title: '累计上传',
                            value: TrafficMonitor.formatBytes(t.totalUpBytes),
                            icon: CupertinoIcons.cloud_upload,
                            color: const Color(0xFFFF9500),
                          ),
                        ),
                      ],
                    ),
                  ],
                );
              },
            ),
            const SizedBox(height: 14),
            Expanded(
              child: ValueListenableBuilder<int>(
                valueListenable: controller.logVersionNotifier,
                builder: (ctx, _, _) {
                  final logs = controller.logs;
                  return Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Padding(
                        padding: const EdgeInsets.fromLTRB(4, 0, 4, 6),
                        child: Text(
                          '内核日志 (${logs.length})',
                          style: TextStyle(
                            fontSize: 12,
                            fontWeight: FontWeight.w600,
                            color: theme.colorScheme.onSurfaceVariant,
                          ),
                        ),
                      ),
                      Expanded(
                        child: Container(
                          width: double.infinity,
                          padding: const EdgeInsets.all(10),
                          decoration: BoxDecoration(
                            color: const Color(0xFF141416),
                            borderRadius: BorderRadius.circular(14),
                          ),
                          child: logs.isEmpty
                              ? const Center(
                                  child: Text(
                                    '暂无日志输出',
                                    style: TextStyle(
                                      color: Color(0xFF8E8E93),
                                      fontSize: 12,
                                    ),
                                  ),
                                )
                              : ListView.builder(
                                  reverse: true,
                                  itemCount: logs.length,
                                  itemBuilder: (ctx, idx) {
                                    final line = logs[logs.length - 1 - idx];
                                    final isErr =
                                        line.toLowerCase().contains('error') ||
                                            line.contains('失败');
                                    return Padding(
                                      padding:
                                          const EdgeInsets.only(bottom: 3),
                                      child: Text(
                                        line,
                                        style: TextStyle(
                                          fontFamily: 'Consolas',
                                          fontSize: 11,
                                          height: 1.35,
                                          color: isErr
                                              ? const Color(0xFFFF6961)
                                              : const Color(0xFFE5E5EA),
                                        ),
                                      ),
                                    );
                                  },
                                ),
                        ),
                      ),
                    ],
                  );
                },
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _StatCard extends StatelessWidget {
  const _StatCard({
    required this.title,
    required this.value,
    required this.icon,
    required this.color,
  });

  final String title;
  final String value;
  final IconData icon;
  final Color color;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 12),
      decoration: BoxDecoration(
        color: theme.cardColor,
        borderRadius: BorderRadius.circular(14),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              Container(
                width: 24,
                height: 24,
                alignment: Alignment.center,
                decoration: BoxDecoration(
                  color: color.withValues(alpha: 0.14),
                  borderRadius: BorderRadius.circular(6),
                ),
                child: Icon(icon, size: 13.5, color: color),
              ),
              const SizedBox(width: 8),
              Text(
                title,
                style: TextStyle(
                  fontSize: 12,
                  color: theme.colorScheme.onSurfaceVariant,
                ),
              ),
            ],
          ),
          const SizedBox(height: 8),
          Text(
            value,
            maxLines: 1,
            overflow: TextOverflow.ellipsis,
            style: const TextStyle(
              fontSize: 16,
              fontWeight: FontWeight.w700,
              fontFeatures: [FontFeature.tabularFigures()],
            ),
          ),
        ],
      ),
    );
  }
}
