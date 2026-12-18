import 'package:flutter/material.dart';
import '../api.dart';
import '../util.dart';
import '../pdf_docs.dart';

class DashboardScreen extends StatelessWidget {
  const DashboardScreen({super.key});
  @override
  Widget build(BuildContext context) {
    return Loader(
      path: '/api/dashboard',
      builder: (c, d, reload) => _Dash(d: d, reload: reload),
    );
  }
}

class _Dash extends StatefulWidget {
  final Map<String, dynamic> d;
  final VoidCallback reload;
  const _Dash({required this.d, required this.reload});
  @override
  State<_Dash> createState() => _DashState();
}

class _DashState extends State<_Dash> {
  bool show = false;

  Future<void> checkBalance() async {
    final pin = await askPin(context, title: 'PIN to check balance');
    if (pin == null || !mounted) return;
    final r = await Api.post('/api/balance', {'pin': pin});
    if (!mounted) return;
    if (r['ok'] != true) return snack(context, r['error'].toString(), error: true);
    showDialog(context: context, builder: (_) => SlipDialog(slip: r));
  }

  @override
  Widget build(BuildContext context) {
    final d = widget.d;
    final cs = Theme.of(context).colorScheme;
    final recent = L(d['recent']);
    return RefreshIndicator(
      onRefresh: () async => widget.reload(),
      child: ListView(padding: const EdgeInsets.all(16), children: [
        Text('Hello, ${d['name']} \u{1F44B}', style: const TextStyle(fontSize: 20, fontWeight: FontWeight.bold)),
        const SizedBox(height: 12),
        Card(
          color: cs.primaryContainer,
          child: Padding(
            padding: const EdgeInsets.all(20),
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
              Row(children: [
                Text('${d['type']}', style: TextStyle(color: cs.onPrimaryContainer)),
                const Spacer(),
                if (d['frozen'] == true) const Chip(label: Text('FROZEN'), backgroundColor: Colors.redAccent),
              ]),
              const SizedBox(height: 8),
              Row(children: [
                Text(show ? money(n(d['balance'])) : '\u20B9 \u2022\u2022\u2022\u2022\u2022\u2022',
                    style: TextStyle(fontSize: 30, fontWeight: FontWeight.bold, color: cs.onPrimaryContainer)),
                IconButton(onPressed: () => setState(() => show = !show), icon: Icon(show ? Icons.visibility_off : Icons.visibility)),
              ]),
              Text('A/C ${d['masked']}   \u2022   IFSC ${d['ifsc']}', style: TextStyle(color: cs.onPrimaryContainer)),
              Text('${d['branch']}', style: TextStyle(color: cs.onPrimaryContainer)),
              const SizedBox(height: 12),
              FilledButton.icon(onPressed: checkBalance, icon: const Icon(Icons.receipt), label: const Text('Check balance + get slip')),
            ]),
          ),
        ),
        const SizedBox(height: 8),
        Row(children: [
          Expanded(child: _stat('Daily limit', money(n(d['daily_limit'])), Icons.speed)),
          Expanded(child: _stat('Used today', money(n(d['daily_used'])), Icons.trending_up)),
          Expanded(child: _stat('Alerts', '${d['unread']}', Icons.notifications)),
        ]),
        section('Recent transactions'),
        if (recent.isEmpty) const Padding(padding: EdgeInsets.all(16), child: Text('No transactions yet')),
        ...recent.map(txnTile),
      ]),
    );
  }

  Widget _stat(String t, String v, IconData i) => Card(
        child: Padding(
          padding: const EdgeInsets.all(12),
          child: Column(children: [
            Icon(i, size: 20),
            const SizedBox(height: 4),
            FittedBox(child: Text(v, style: const TextStyle(fontWeight: FontWeight.bold))),
            Text(t, style: const TextStyle(fontSize: 11)),
          ]),
        ),
      );
}

/// ATM-style slip shown on screen + downloadable as PDF.
class SlipDialog extends StatelessWidget {
  final Map<String, dynamic> slip;
  const SlipDialog({super.key, required this.slip});
  @override
  Widget build(BuildContext context) {
    final last = L(slip['last']);
    const mono = TextStyle(fontFamily: 'monospace', fontSize: 12);
    return AlertDialog(
      title: const Text('Balance slip', textAlign: TextAlign.center),
      content: SingleChildScrollView(
        child: DefaultTextStyle.merge(
          style: mono,
          child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
            Text('${slip['bank']}', textAlign: TextAlign.center, style: const TextStyle(fontSize: 18, fontWeight: FontWeight.bold)),
            const Divider(),
            Text('Ref   : ${slip['ref']}'),
            Text('Date  : ${slip['time']}'),
            Text('Name  : ${slip['name']}'),
            Text('A/C   : ${slip['masked']}'),
            Text('IFSC  : ${slip['ifsc']}'),
            const Divider(),
            Text('Balance: ${money(n(slip['balance']))}', textAlign: TextAlign.center, style: const TextStyle(fontSize: 18, fontWeight: FontWeight.bold)),
            const Divider(),
            const Text('Last 5 transactions'),
            ...last.map((t) => Text('${('${t['time']}').split(' ').first} ${t['type'] == 'DEPOSIT' || t['type'] == 'TRANSFER_IN' ? 'CR' : 'DR'} ${n(t['amount']).toStringAsFixed(2)}')),
            const Divider(),
            const Text('Computer-generated slip.\nNo signature required.', textAlign: TextAlign.center, style: TextStyle(fontSize: 10)),
          ]),
        ),
      ),
      actions: [
        TextButton(onPressed: () => Navigator.pop(context), child: const Text('Close')),
        FilledButton.icon(onPressed: () => shareSlip(slip), icon: const Icon(Icons.download), label: const Text('Download PDF')),
      ],
    );
  }
}
