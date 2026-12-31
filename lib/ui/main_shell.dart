import 'package:cupertino_ui/cupertino_ui.dart';
import 'package:material_ui/material_ui.dart';

import '../state/app_controller.dart';
import 'tabs/config_tab.dart';
import 'tabs/data_tab.dart';
import 'tabs/home_tab.dart';
import 'tabs/settings_tab.dart';

/// 主框架：对标 Shadowrocket 底部 4 个 Tab（首页 / 配置 / 数据 / 设置）。
class MainShell extends StatefulWidget {
  const MainShell({super.key, required this.controller});

  final AppController controller;

  @override
  State<MainShell> createState() => _MainShellState();
}

class _MainShellState extends State<MainShell> {
  int _currentIndex = 0;

  Widget _buildCurrentPage(AppController c) {
    switch (_currentIndex) {
      case 0:
        return HomeTab(controller: c);
      case 1:
        return ConfigTab(controller: c);
      case 2:
        return DataTab(controller: c);
      case 3:
        return SettingsTab(controller: c);
      default:
        return HomeTab(controller: c);
    }
  }

  @override
  Widget build(BuildContext context) {
    final c = widget.controller;

    return ListenableBuilder(
      listenable: c,
      builder: (context, _) {
        if (!c.initialized) {
          return const Scaffold(
            body: Center(
              child: CupertinoActivityIndicator(radius: 14),
            ),
          );
        }

        return Scaffold(
          // 按需仅挂载当前 Tab，避免隐藏页面驻留内存和后台重绘
          body: _buildCurrentPage(c),
          bottomNavigationBar: Container(
            decoration: BoxDecoration(
              border: Border(
                top: BorderSide(
                  color: Theme.of(context).dividerColor,
                  width: 0.5,
                ),
              ),
            ),
            child: NavigationBar(
              selectedIndex: _currentIndex,
              onDestinationSelected: (idx) =>
                  setState(() => _currentIndex = idx),
              destinations: const [
                NavigationDestination(
                  icon: Icon(CupertinoIcons.house),
                  selectedIcon: Icon(CupertinoIcons.house_fill),
                  label: '首页',
                ),
                NavigationDestination(
                  icon: Icon(CupertinoIcons.doc_text),
                  selectedIcon: Icon(CupertinoIcons.doc_text_fill),
                  label: '配置',
                ),
                NavigationDestination(
                  icon: Icon(CupertinoIcons.chart_bar),
                  selectedIcon: Icon(CupertinoIcons.chart_bar_fill),
                  label: '数据',
                ),
                NavigationDestination(
                  icon: Icon(CupertinoIcons.settings),
                  selectedIcon: Icon(CupertinoIcons.settings_solid),
                  label: '设置',
                ),
              ],
            ),
          ),
        );
      },
    );
  }
}
