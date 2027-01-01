import 'package:material_ui/material_ui.dart';

/// Shadowrocket / iOS 设置风格圆角彩色图标方块。
class IosIconBadge extends StatelessWidget {
  const IosIconBadge({
    super.key,
    required this.icon,
    required this.color,
    this.size = 28,
    this.iconSize = 16,
    this.iconColor = Colors.white,
    this.soft = false,
  });

  final IconData icon;
  final Color color;
  final double size;
  final double iconSize;
  final Color iconColor;
  final bool soft;

  @override
  Widget build(BuildContext context) {
    return Container(
      width: size,
      height: size,
      alignment: Alignment.center,
      decoration: BoxDecoration(
        color: soft ? color.withValues(alpha: 0.14) : color,
        borderRadius: BorderRadius.circular(size * 0.25),
      ),
      child: Icon(
        icon,
        size: iconSize,
        color: soft ? color : iconColor,
      ),
    );
  }
}
