import 'dart:ui' show Size;
import 'package:flutter_test/flutter_test.dart';
import 'package:tempo_flutter/main.dart';

void main() {
  testWidgets('Tempo ticks a habit', (WidgetTester tester) async {
    await tester.binding.setSurfaceSize(const Size(390, 844));
    await tester.pumpWidget(const TempoApp());
    expect(find.text('Today'), findsWidgets);
    expect(find.text('3 of 4 done'), findsOneWidget);
    await tester.tap(find.text('Walk'));
    await tester.pumpAndSettle();
    expect(find.text('4 of 4 done'), findsOneWidget);
  });
}
