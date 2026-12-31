/// 订阅源模型。
class Subscription {
  const Subscription({
    required this.id,
    required this.name,
    required this.url,
    this.updatedAt,
    this.nodeCount = 0,
  });

  final String id;
  final String name;
  final String url;
  final DateTime? updatedAt;
  final int nodeCount;

  Subscription copyWith({
    String? id,
    String? name,
    String? url,
    DateTime? updatedAt,
    int? nodeCount,
  }) {
    return Subscription(
      id: id ?? this.id,
      name: name ?? this.name,
      url: url ?? this.url,
      updatedAt: updatedAt ?? this.updatedAt,
      nodeCount: nodeCount ?? this.nodeCount,
    );
  }

  Map<String, dynamic> toJson() {
    return {
      'id': id,
      'name': name,
      'url': url,
      'updatedAt': updatedAt?.toIso8601String(),
      'nodeCount': nodeCount,
    };
  }

  factory Subscription.fromJson(Map<String, dynamic> json) {
    return Subscription(
      id: json['id'] as String? ?? '',
      name: json['name'] as String? ?? '未命名订阅',
      url: json['url'] as String? ?? '',
      updatedAt: json['updatedAt'] != null
          ? DateTime.tryParse(json['updatedAt'] as String)
          : null,
      nodeCount: (json['nodeCount'] as num?)?.toInt() ?? 0,
    );
  }
}
