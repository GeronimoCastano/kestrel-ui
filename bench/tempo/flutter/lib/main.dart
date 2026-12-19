import 'dart:ui' show FontFeature;
import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/material.dart';

void main() => runApp(const TempoApp());

class TempoApp extends StatelessWidget {
  const TempoApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Tempo',
      debugShowCheckedModeBanner: false,
      home: const TempoScreen(),
    );
  }
}

const bg = Color(0xFFF5F3EF);
const surface = Color(0xFFFFFFFF);
const ink = Color(0xFF1C1916);
const ink2 = Color(0xFF6B645C);
const hairline = Color(0x141C1916);
const fill = Color(0x0F1C1916);
const accent = Color(0xFFC24E24);

const ranges = ['Day', 'Week', 'Month'];
const percents = [72.0, 58.0, 64.0];
const times = ['3h 36m', '20h 18m', '96h 0m'];
const goals = ['Goal 5h', 'Goal 35h', 'Goal 150h'];
const habits = ['Water', 'Read', 'Walk', 'Meditate'];
const details = ['8 of 8 glasses', '20 minutes', '6,240 of 8,000 steps', '10 minutes'];
const tints = [Color(0xFFE3EEF8), Color(0xFFF4ECDC), Color(0xFFE4F1E6), Color(0xFFEEE7F6)];
const glyphs = [Icons.water_drop_outlined, Icons.menu_book_outlined, Icons.directions_walk_outlined, Icons.spa_outlined];

class TempoScreen extends StatefulWidget {
  const TempoScreen({super.key});

  @override
  State<TempoScreen> createState() => _TempoScreenState();
}

class _TempoScreenState extends State<TempoScreen> {
  int range = 0;
  final done = [true, true, false, true];
  int ticked = -1;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) {
      final path = Platform.environment['TEMPO_READY_FILE'];
      if (path != null && path.isNotEmpty) {
        File(path).writeAsStringSync('ready\n');
      }
    });
  }

  void tick(int i) {
    setState(() {
      done[i] = !done[i];
      ticked = done[i] ? i : -1;
    });
  }

  @override
  Widget build(BuildContext context) {
    final mq = MediaQuery.of(context);
    final w = mq.size.width;
    final top = mq.padding.top;
    final bottom = mq.padding.bottom > 0 ? mq.padding.bottom : 34.0;
    final doneCount = done.where((d) => d).length;
    return Scaffold(
      backgroundColor: bg,
      body: Stack(
        children: [
          Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              SizedBox(height: top + 12),
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: 20),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    _header(w),
                    const SizedBox(height: 20),
                    _segmented(w),
                    const SizedBox(height: 20),
                    _focusCard(w),
                    const SizedBox(height: 32),
                    Row(
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      crossAxisAlignment: CrossAxisAlignment.baseline,
                      textBaseline: TextBaseline.alphabetic,
                      children: [
                        const Text('Habits', style: TextStyle(fontSize: 20, height: 1.2, fontWeight: FontWeight.w600, color: ink)),
                        Text('$doneCount of 4 done', style: const TextStyle(fontSize: 14, height: 20 / 14, color: ink2, fontFeatures: [FontFeature.tabularFigures()])),
                      ],
                    ),
                    const SizedBox(height: 12),
                    _habitsCard(w),
                  ],
                ),
              ),
            ],
          ),
          Positioned(left: 0, right: 0, bottom: 0, child: _tabBar(w, bottom)),
        ],
      ),
    );
  }

  Widget _header(double w) {
    return SizedBox(
      height: 56,
      width: w - 40,
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.end,
        mainAxisAlignment: MainAxisAlignment.spaceBetween,
        children: [
          Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: const [
              Text('TUESDAY, 17 DECEMBER', style: TextStyle(fontSize: 12, height: 16 / 12, fontWeight: FontWeight.w600, color: ink2, letterSpacing: 0.96)),
              SizedBox(height: 4),
              Text('Today', style: TextStyle(fontSize: 32, height: 36 / 32, fontWeight: FontWeight.w700, color: ink, letterSpacing: -0.32)),
            ],
          ),
          Container(
            width: 40, height: 40,
            decoration: const BoxDecoration(color: Color(0xFFE9DED3), shape: BoxShape.circle),
            alignment: Alignment.center,
            child: const Text('GC', style: TextStyle(fontSize: 14, height: 20 / 14, fontWeight: FontWeight.w600, color: Color(0xFF7A4A2A))),
          ),
        ],
      ),
    );
  }

  Widget _segmented(double w) {
    final segment = (w - 40 - 6) / 3;
    return Container(
      width: w - 40, height: 36,
      padding: const EdgeInsets.all(3),
      decoration: BoxDecoration(color: fill, borderRadius: BorderRadius.circular(10)),
      child: Stack(
        children: [
          AnimatedPositioned(
            duration: const Duration(milliseconds: 280),
            curve: const Cubic(0.77, 0, 0.175, 1),
            left: range * segment,
            top: 0,
            width: segment,
            height: 30,
            child: Container(
              decoration: BoxDecoration(
                color: surface,
                borderRadius: BorderRadius.circular(7),
                boxShadow: const [BoxShadow(color: Color(0x141C1916), offset: Offset(0, 1), blurRadius: 2), BoxShadow(color: Color(0x0F1C1916), offset: Offset(0, 2), blurRadius: 6)],
              ),
            ),
          ),
          SizedBox(
            width: w - 46, height: 30,
            child: Row(
              children: List.generate(3, (i) => Expanded(
                child: GestureDetector(
                  behavior: HitTestBehavior.opaque,
                  onTap: () => setState(() => range = i),
                  child: Center(child: Text(ranges[i], style: TextStyle(fontSize: 14, height: 20 / 14, fontWeight: FontWeight.w500, color: range == i ? ink : ink2))),
                ),
              )),
            ),
          ),
        ],
      ),
    );
  }

  Widget _focusCard(double w) {
    return Container(
      width: w - 40,
      padding: const EdgeInsets.all(20),
      decoration: BoxDecoration(
        color: surface,
        borderRadius: BorderRadius.circular(20),
        boxShadow: const [BoxShadow(color: Color(0x0F1C1916), offset: Offset(0, 1), blurRadius: 2), BoxShadow(color: Color(0x0F1C1916), offset: Offset(0, 4), blurRadius: 16)],
      ),
      child: Column(
        children: [
          Row(
            children: [
              TweenAnimationBuilder<double>(
                tween: Tween<double>(end: percents[range]),
                duration: const Duration(milliseconds: 400),
                curve: const Cubic(0.65, 0, 0.35, 1),
                builder: (context, value, child) => SizedBox(
                  width: 96, height: 96,
                  child: Stack(
                    children: [
                      Positioned.fill(child: CustomPaint(painter: RingPainter(value / 100))),
                      Positioned(left: 8, top: 8, width: 80, height: 80, child: Container(
                        decoration: const BoxDecoration(color: surface, shape: BoxShape.circle),
                        child: Column(mainAxisAlignment: MainAxisAlignment.center, children: [
                          Text('${value.round()}%', style: const TextStyle(fontSize: 20, height: 24 / 20, fontWeight: FontWeight.w600, color: ink, fontFeatures: [FontFeature.tabularFigures()])),
                          const Text('of goal', style: TextStyle(fontSize: 12, height: 16 / 12, color: ink2)),
                        ]),
                      )),
                    ],
                  ),
                ),
              ),
              const SizedBox(width: 20),
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    const Text('Focus time', style: TextStyle(fontSize: 14, height: 20 / 14, color: ink2)),
                    const SizedBox(height: 4),
                    Text(times[range], style: const TextStyle(fontSize: 32, height: 36 / 32, fontWeight: FontWeight.w700, color: ink, letterSpacing: -0.32)),
                    const SizedBox(height: 4),
                    Text(goals[range], style: const TextStyle(fontSize: 14, height: 20 / 14, color: ink2)),
                  ],
                ),
              ),
            ],
          ),
          const SizedBox(height: 20),
          Container(
            width: double.infinity, height: 48,
            decoration: BoxDecoration(color: accent, borderRadius: BorderRadius.circular(12)),
            child: Row(
              mainAxisAlignment: MainAxisAlignment.center,
              children: const [
                Icon(Icons.play_arrow, color: Colors.white, size: 18),
                SizedBox(width: 8),
                Text('Start focus', style: TextStyle(fontSize: 16, height: 22 / 16, fontWeight: FontWeight.w600, color: Colors.white)),
              ],
            ),
          ),
        ],
      ),
    );
  }

  Widget _habitsCard(double w) {
    return Container(
      width: w - 40,
      decoration: BoxDecoration(
        color: surface,
        borderRadius: BorderRadius.circular(16),
        boxShadow: const [BoxShadow(color: Color(0x0F1C1916), offset: Offset(0, 1), blurRadius: 2), BoxShadow(color: Color(0x0F1C1916), offset: Offset(0, 4), blurRadius: 16)],
      ),
      clipBehavior: Clip.antiAlias,
      child: Column(
        children: List.generate(4, (i) => _habit(i)),
      ),
    );
  }

  Widget _habit(int i) {
    final finished = done[i];
    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: () => tick(i),
      child: Container(
        height: 64,
        padding: const EdgeInsets.symmetric(horizontal: 16),
        decoration: BoxDecoration(
          border: i > 0 ? const Border(top: BorderSide(color: hairline)) : null,
        ),
        child: Row(
          children: [
            AnimatedOpacity(
              duration: const Duration(milliseconds: 200),
              curve: Curves.easeOut,
              opacity: finished ? 0.55 : 1,
              child: Container(
                width: 36, height: 36,
                decoration: BoxDecoration(color: tints[i], borderRadius: BorderRadius.circular(10)),
                child: Icon(glyphs[i], size: 20, color: ink),
              ),
            ),
            const SizedBox(width: 12),
            Expanded(
              child: AnimatedOpacity(
                duration: const Duration(milliseconds: 200),
                curve: Curves.easeOut,
                opacity: finished ? 0.55 : 1,
                child: Column(
                  mainAxisAlignment: MainAxisAlignment.center,
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(habits[i], style: const TextStyle(fontSize: 16, height: 22 / 16, fontWeight: FontWeight.w500, color: ink)),
                    Text(details[i], style: const TextStyle(fontSize: 14, height: 20 / 14, color: ink2)),
                  ],
                ),
              ),
            ),
            Stack(
              alignment: Alignment.center,
              children: [
                Container(width: 28, height: 28, decoration: BoxDecoration(shape: BoxShape.circle, border: Border.all(color: const Color(0x331C1916), width: 1.5))),
                AnimatedOpacity(
                  duration: const Duration(milliseconds: 150),
                  opacity: finished ? 1 : 0,
                  child: AnimatedScale(
                    duration: const Duration(milliseconds: 200),
                    curve: Curves.easeOut,
                    scale: finished ? 1 : 0.6,
                    child: Container(
                      width: 28, height: 28,
                      decoration: const BoxDecoration(color: accent, shape: BoxShape.circle),
                      child: const Icon(Icons.check, size: 18, color: Colors.white),
                    ),
                  ),
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }

  Widget _tabBar(double w, double bottom) {
    return Container(
      width: w, height: 49 + bottom,
      decoration: const BoxDecoration(color: surface, border: Border(top: BorderSide(color: hairline, width: 1))),
      padding: EdgeInsets.only(bottom: bottom),
      child: Row(
        children: [
          _tab(Icons.wb_sunny_outlined, 'Today', true),
          _tab(Icons.bar_chart_outlined, 'Stats', false),
          _tab(Icons.tune_outlined, 'Settings', false),
        ],
      ),
    );
  }

  Widget _tab(IconData icon, String label, bool active) {
    return Expanded(
      child: Column(
        mainAxisAlignment: MainAxisAlignment.center,
        children: [
          Icon(icon, size: 24, color: active ? accent : ink2),
          const SizedBox(height: 2),
          Text(label, style: TextStyle(fontSize: 12, height: 16 / 12, fontWeight: FontWeight.w500, color: active ? accent : ink2)),
        ],
      ),
    );
  }
}

class RingPainter extends CustomPainter {
  RingPainter(this.fraction);
  final double fraction;

  @override
  void paint(Canvas canvas, Size size) {
    final rect = Rect.fromLTWH(4, 4, size.width - 8, size.height - 8);
    final track = Paint()..style = PaintingStyle.stroke..strokeWidth = 8..color = const Color(0x141C1916);
    canvas.drawArc(rect, 0, 2 * math.pi, false, track);
    final p = Paint()..style = PaintingStyle.stroke..strokeWidth = 8..color = accent;
    canvas.drawArc(rect, -math.pi / 2, 2 * math.pi * fraction.clamp(0.0, 1.0), false, p);
  }

  @override
  bool shouldRepaint(covariant RingPainter oldDelegate) => oldDelegate.fraction != fraction;
}
