import 'package:flutter/material.dart';
import '../api.dart';
import '../util.dart';

class InsightsScreen extends StatefulWidget {
  const InsightsScreen({super.key});
  @override
  State<InsightsScreen> createState() => _InsightsScreenState();
}

class _InsightsScreenState extends State<InsightsScreen> {
  Key k = UniqueKey();
  void refresh() => setState(() => k = UniqueKey());

  Future<List<String>?> form(String title, List<String> labels) {
    final ctls = labels.map((_) => TextEditingController()).toList();
    return showDialog<List<String>>(
      context: context,
      builder: (c) => AlertDialog(
        title: Text(title),
        content: Column(mainAxisSize: MainAxisSize.min, children: [
          for (int i = 0; i < labels.length; i++)
            TextField(controller: ctls[i], decoration: InputDecoration(labelText: labels[i])),
        ]),
        actions: [
          TextButton(onPressed: () => Navigator.pop(c), child: const Text('Cancel')),
          FilledButton(onPressed: () => Navigator.pop(c, ctls.map((e) => e.text).toList()), child: const Text('Save')),
        ],
      ),
    );
  }

  Future<void> addBudget() async {
    final v = await form('Monthly budget', ['Category (Food, Travel, Shopping...)', 'Limit (\u20B9)']);
    if (v == null) return;
    final r = await Api.post('/api/budget_set', {'cat': v[0], 'limit': v[1]});
    if (!mounted) return;
    r['ok'] == true ? refresh() : snack(context, r['error'].toString(), error: true);
  }

  Future<void> addGoal() async {
    final v = await form('Savings goal', ['Goal name (e.g. Laptop)', 'Target amount (\u20B9)', 'Months to reach it']);
    if (v == null) return;
    final r = await Api.post('/api/goal_add', {'name': v[0], 'target': v[1], 'months': v[2]});
    if (!mounted) return;
    r['ok'] == true ? refresh() : snack(context, r['error'].toString(), error: true);
  }

  Future<void> fundGoal(String id) async {
    final v = await form('Add money to goal', ['Amount (\u20B9)']);
    if (v == null) return;
    final r = await Api.post('/api/goal_fund', {'id': id, 'amount': v[0]});
    if (!mounted) return;
    r['ok'] == true ? refresh() : snack(context, r['error'].toString(), error: true);
  }

  static const colors = [Colors.indigo, Colors.teal, Colors.orange, Colors.pink, Colors.green, Colors.purple, Colors.brown, Colors.blueGrey];

  @override
  Widget build(BuildContext context) {
    return RefreshIndicator(
      onRefresh: () async => refresh(),
      child: ListView(key: k, padding: const EdgeInsets.only(bottom: 24), children: [
        section('Spending this month'),
        Loader(
          path: '/api/analytics',
          builder: (c, d, _) {
            final cats = L(d['categories']);
            final total = n(d['month_total']);
            final trend = L(d['trend']);
            double mx = 1;
            for (final t in trend) {
              mx = [mx, n(t['income']), n(t['expense'])].reduce((a, b) => a > b ? a : b);
            }
            return Padding(
              padding: const EdgeInsets.symmetric(horizontal: 16),
              child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                Text('Total spent: ${money(total)}', style: const TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 8),
                for (int i = 0; i < cats.length; i++)
                  Padding(
                    padding: const EdgeInsets.symmetric(vertical: 4),
                    child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                      Row(children: [Text('${cats[i]['cat']}'), const Spacer(), Text(money(n(cats[i]['amount'])))]),
                      const SizedBox(height: 2),
                      LinearProgressIndicator(value: total == 0 ? 0 : n(cats[i]['amount']) / total, minHeight: 8, color: colors[i % colors.length], borderRadius: BorderRadius.circular(4)),
                    ]),
                  ),
                section('Income vs expense (6 months)'),
                SizedBox(
                  height: 160,
                  child: Row(crossAxisAlignment: CrossAxisAlignment.end, children: trend.map((t) {
                    return Expanded(
                      child: Column(mainAxisAlignment: MainAxisAlignment.end, children: [
                        Row(crossAxisAlignment: CrossAxisAlignment.end, mainAxisAlignment: MainAxisAlignment.center, children: [
                          Container(width: 12, height: 120 * n(t['income']) / mx, color: Colors.green),
                          const SizedBox(width: 2),
                          Container(width: 12, height: 120 * n(t['expense']) / mx, color: Colors.red),
                        ]),
                        const SizedBox(height: 4),
                        Text('${t['label']}', style: const TextStyle(fontSize: 11)),
                      ]),
                    );
                  }).toList()),
                ),
                const Row(mainAxisAlignment: MainAxisAlignment.center, children: [
                  Icon(Icons.square, color: Colors.green, size: 12), Text(' Income   '),
                  Icon(Icons.square, color: Colors.red, size: 12), Text(' Expense'),
                ]),
              ]),
            );
          },
        ),
        Row(children: [
          Expanded(child: section('Budgets')),
          IconButton(onPressed: addBudget, icon: const Icon(Icons.add_circle_outline)),
        ]),
        Loader(
          path: '/api/budgets',
          builder: (c, d, _) {
            final items = L(d['items']);
            if (items.isEmpty) return const Padding(padding: EdgeInsets.all(16), child: Text('No budgets yet. Tap + to add one.'));
            return Column(children: items.map((b) {
              final pct = n(b['pct']);
              final col = pct >= 100 ? Colors.red : (pct >= 80 ? Colors.orange : Colors.green);
              return ListTile(
                title: Text('${b['cat']}  \u2022  ${money(n(b['spent']))} of ${money(n(b['limit']))}'),
                subtitle: Padding(
                  padding: const EdgeInsets.only(top: 4),
                  child: LinearProgressIndicator(value: (pct / 100).clamp(0.0, 1.0), color: col, minHeight: 8, borderRadius: BorderRadius.circular(4)),
                ),
                trailing: Text('${pct.toStringAsFixed(0)}%', style: TextStyle(color: col, fontWeight: FontWeight.bold)),
              );
            }).toList());
          },
        ),
        Row(children: [
          Expanded(child: section('Savings goals')),
          IconButton(onPressed: addGoal, icon: const Icon(Icons.add_circle_outline)),
        ]),
        Loader(
          path: '/api/goals',
          builder: (c, d, _) {
            final items = L(d['items']);
            if (items.isEmpty) return const Padding(padding: EdgeInsets.all(16), child: Text('No goals yet. Tap + to add one.'));
            return Column(children: items.map((g) {
              final p = n(g['target']) == 0 ? 0.0 : n(g['saved']) / n(g['target']);
              return ListTile(
                title: Text('${g['name']}  \u2022  ${money(n(g['saved']))} / ${money(n(g['target']))}'),
                subtitle: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                  const SizedBox(height: 4),
                  LinearProgressIndicator(value: p.clamp(0.0, 1.0), minHeight: 8, borderRadius: BorderRadius.circular(4)),
                  Text('Save ${money(n(g['monthly']))} / month for ${g['months']} months'),
                ]),
                trailing: IconButton(icon: const Icon(Icons.savings), onPressed: () => fundGoal('${g['id']}')),
              );
            }).toList());
          },
        ),
      ]),
    );
  }
}
