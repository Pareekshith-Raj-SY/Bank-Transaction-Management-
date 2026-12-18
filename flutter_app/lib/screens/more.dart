import 'dart:math';
import 'package:flutter/material.dart';
import '../api.dart';
import '../main.dart' show themeMode;
import '../util.dart';

class MoreScreen extends StatelessWidget {
  final VoidCallback onLogout;
  const MoreScreen({super.key, required this.onLogout});

  void open(BuildContext c, String title, Widget body) =>
      Navigator.push(c, MaterialPageRoute(builder: (_) => Scaffold(appBar: AppBar(title: Text(title)), body: body)));

  @override
  Widget build(BuildContext context) {
    Widget tile(IconData i, String t, String s, VoidCallback f) => ListTile(leading: Icon(i), title: Text(t), subtitle: Text(s), onTap: f, trailing: const Icon(Icons.chevron_right));
    return ListView(children: [
      ListTile(leading: const CircleAvatar(child: Icon(Icons.person)), title: Text(Api.userName), subtitle: Text(Api.isAdmin ? 'Administrator' : 'Customer')),
      const Divider(),
      tile(Icons.notifications, 'Notifications', 'Transaction, budget and fraud alerts', () => open(context, 'Notifications', const _Notifs())),
      tile(Icons.receipt, 'Balance slips', 'History of slips + verify a slip', () => open(context, 'Balance slips', const _Slips())),
      tile(Icons.security, 'Security', 'Daily limit, change PIN, freeze account', () => open(context, 'Security', const _Security())),
      tile(Icons.devices, 'Login activity', 'Recent logins with device and IP', () => open(context, 'Login activity', const _Logins())),
      tile(Icons.calculate, 'EMI calculator', 'Loan EMI estimate', () => open(context, 'EMI calculator', const _Emi())),
      tile(Icons.groups, 'Split bill', 'Split an amount among friends', () => open(context, 'Split bill', const _Split())),
      SwitchListTile(
        secondary: const Icon(Icons.dark_mode),
        title: const Text('Dark mode'),
        value: themeMode.value == ThemeMode.dark,
        onChanged: (v) { themeMode.value = v ? ThemeMode.dark : ThemeMode.light; },
      ),
      const Divider(),
      ListTile(leading: const Icon(Icons.logout, color: Colors.red), title: const Text('Logout'), onTap: onLogout),
    ]);
  }
}

class _Notifs extends StatelessWidget {
  const _Notifs();
  @override
  Widget build(BuildContext context) => Loader(
        path: '/api/notifs',
        builder: (c, d, reload) {
          final items = L(d['items']);
          return Column(children: [
            Align(alignment: Alignment.centerRight, child: TextButton(onPressed: () async { await Api.post('/api/notifs_clear'); reload(); }, child: const Text('Clear all'))),
            Expanded(
              child: items.isEmpty
                  ? const Center(child: Text('No notifications'))
                  : ListView(children: items.map((x) => ListTile(
                        leading: Icon(('${x['msg']}').contains('FRAUD') ? Icons.warning : Icons.notifications_none, color: ('${x['msg']}').contains('FRAUD') ? Colors.red : null),
                        title: Text('${x['msg']}'),
                        subtitle: Text('${x['time']}'),
                      )).toList()),
            ),
          ]);
        },
      );
}

class _Slips extends StatefulWidget {
  const _Slips();
  @override
  State<_Slips> createState() => _SlipsState();
}

class _SlipsState extends State<_Slips> {
  final ref = TextEditingController();
  String result = '';
  Future<void> verify() async {
    final r = await Api.get('/api/verify_slip', {'ref': ref.text.trim()});
    setState(() => result = r['valid'] == true
        ? '\u2705 Genuine slip\nIssued: ${r['time']}\nHolder: ${r['holder']}  (${r['masked']})\nBalance is hidden for privacy.'
        : '\u274C No slip found with this reference number');
  }

  @override
  Widget build(BuildContext context) => ListView(padding: const EdgeInsets.all(16), children: [
        const Text('Verify a slip', style: TextStyle(fontWeight: FontWeight.bold, fontSize: 16)),
        const SizedBox(height: 8),
        TextField(controller: ref, decoration: const InputDecoration(labelText: 'Reference no. (e.g. BAL-20261218-000001)', border: OutlineInputBorder())),
        const SizedBox(height: 8),
        FilledButton(onPressed: verify, child: const Text('Verify')),
        if (result.isNotEmpty) Padding(padding: const EdgeInsets.all(12), child: Text(result)),
        section('My slips'),
        SizedBox(
          height: 420,
          child: Loader(
            path: '/api/slips',
            builder: (c, d, _) => ListView(children: L(d['items']).reversed.map((s) => ListTile(
                  leading: const Icon(Icons.receipt_long),
                  title: Text('${s['ref']}'),
                  subtitle: Text('${s['time']}'),
                  trailing: Text(money(n(s['balance']))),
                  onTap: () { ref.text = '${s['ref']}'; },
                )).toList()),
          ),
        ),
      ]);
}

class _Security extends StatefulWidget {
  const _Security();
  @override
  State<_Security> createState() => _SecurityState();
}

class _SecurityState extends State<_Security> {
  Key k = UniqueKey();
  final limit = TextEditingController(), oldPin = TextEditingController(), newPin = TextEditingController();

  Future<void> setLimit() async {
    final pin = await askPin(context);
    if (pin == null) return;
    final r = await Api.post('/api/set_limit', {'limit': limit.text, 'pin': pin});
    if (!mounted) return;
    snack(context, r['ok'] == true ? 'Daily limit updated' : r['error'].toString(), error: r['ok'] != true);
    if (r['ok'] == true) setState(() => k = UniqueKey());
  }

  Future<void> changePin() async {
    final r = await Api.post('/api/change_pin', {'pin': oldPin.text, 'new_pin': newPin.text});
    if (!mounted) return;
    snack(context, r['ok'] == true ? 'PIN changed' : r['error'].toString(), error: r['ok'] != true);
  }

  Future<void> toggleFreeze(bool freezeNow) async {
    String pin = '';
    if (!freezeNow) {
      final p = await askPin(context, title: 'PIN to unfreeze');
      if (p == null) return;
      pin = p;
    }
    final r = await Api.post('/api/freeze', {'on': freezeNow ? '1' : '0', 'pin': pin});
    if (!mounted) return;
    snack(context, r['ok'] == true ? (freezeNow ? 'Account frozen' : 'Account unfrozen') : r['error'].toString(), error: r['ok'] != true);
    setState(() => k = UniqueKey());
  }

  @override
  Widget build(BuildContext context) => Loader(
        key: k,
        path: '/api/dashboard',
        builder: (c, d, _) => ListView(padding: const EdgeInsets.all(16), children: [
          SwitchListTile(
            title: const Text('Freeze account'),
            subtitle: const Text('Blocks all deposits, withdrawals and transfers'),
            value: d['frozen'] == true,
            onChanged: (v) => toggleFreeze(v),
          ),
          const Divider(),
          Text('Daily transfer limit: ${money(n(d['daily_limit']))}', style: const TextStyle(fontWeight: FontWeight.bold)),
          const SizedBox(height: 8),
          TextField(controller: limit, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: 'New limit (\u20B9)', border: OutlineInputBorder())),
          const SizedBox(height: 8),
          FilledButton(onPressed: setLimit, child: const Text('Update limit')),
          const Divider(height: 32),
          const Text('Change transaction PIN', style: TextStyle(fontWeight: FontWeight.bold)),
          const SizedBox(height: 8),
          TextField(controller: oldPin, obscureText: true, maxLength: 4, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: 'Current PIN', border: OutlineInputBorder())),
          TextField(controller: newPin, obscureText: true, maxLength: 4, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: 'New PIN', border: OutlineInputBorder())),
          const SizedBox(height: 8),
          FilledButton(onPressed: changePin, child: const Text('Change PIN')),
        ]),
      );
}

class _Logins extends StatelessWidget {
  const _Logins();
  @override
  Widget build(BuildContext context) => Loader(
        path: '/api/logins',
        builder: (c, d, _) => ListView(children: L(d['items']).map((l) => ListTile(
              leading: Icon(l['ok'] == true ? Icons.check_circle : Icons.error, color: l['ok'] == true ? Colors.green : Colors.red),
              title: Text('${l['time']}'),
              subtitle: Text('${l['device']}\nIP ${l['ip']}'),
              isThreeLine: true,
            )).toList()),
      );
}

class _Emi extends StatefulWidget {
  const _Emi();
  @override
  State<_Emi> createState() => _EmiState();
}

class _EmiState extends State<_Emi> {
  final p = TextEditingController(text: '500000'), r = TextEditingController(text: '9.5'), m = TextEditingController(text: '60');
  String out = '';
  void calc() {
    final P = double.tryParse(p.text) ?? 0, R = (double.tryParse(r.text) ?? 0) / 12 / 100, N = (int.tryParse(m.text) ?? 0).toDouble();
    if (P <= 0 || N <= 0) return;
    final emi = R == 0 ? P / N : P * R * pow(1 + R, N) / (pow(1 + R, N) - 1);
    setState(() => out = 'Monthly EMI: ${money(emi)}\nTotal payable: ${money(emi * N)}\nTotal interest: ${money(emi * N - P)}');
  }

  @override
  Widget build(BuildContext context) => ListView(padding: const EdgeInsets.all(16), children: [
        TextField(controller: p, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: 'Loan amount (\u20B9)', border: OutlineInputBorder())),
        const SizedBox(height: 12),
        TextField(controller: r, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: 'Interest rate (% per year)', border: OutlineInputBorder())),
        const SizedBox(height: 12),
        TextField(controller: m, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: 'Tenure (months)', border: OutlineInputBorder())),
        const SizedBox(height: 12),
        FilledButton(onPressed: calc, child: const Text('Calculate')),
        Padding(padding: const EdgeInsets.all(16), child: Text(out, style: const TextStyle(fontSize: 16))),
      ]);
}

class _Split extends StatefulWidget {
  const _Split();
  @override
  State<_Split> createState() => _SplitState();
}

class _SplitState extends State<_Split> {
  final total = TextEditingController(), names = TextEditingController();
  List<String> people = [];
  Map<String, bool> paid = {};
  void go() {
    people = names.text.split(',').map((e) => e.trim()).where((e) => e.isNotEmpty).toList();
    paid = {for (final x in people) x: false};
    setState(() {});
  }

  @override
  Widget build(BuildContext context) {
    final t = double.tryParse(total.text) ?? 0;
    final share = people.isEmpty ? 0.0 : t / people.length;
    final collected = paid.values.where((v) => v).length * share;
    return ListView(padding: const EdgeInsets.all(16), children: [
      TextField(controller: total, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: 'Total bill (\u20B9)', border: OutlineInputBorder())),
      const SizedBox(height: 12),
      TextField(controller: names, decoration: const InputDecoration(labelText: 'Names, comma separated (include yourself)', border: OutlineInputBorder())),
      const SizedBox(height: 12),
      FilledButton(onPressed: go, child: const Text('Split equally')),
      if (people.isNotEmpty) ...[
        section('Each person pays ${money(share)}'),
        ...people.map((x) => CheckboxListTile(title: Text(x), subtitle: Text(money(share)), value: paid[x], onChanged: (v) => setState(() => paid[x] = v ?? false))),
        Text('Collected: ${money(collected)}  \u2022  Pending: ${money(t - collected)}', style: const TextStyle(fontWeight: FontWeight.bold)),
      ],
    ]);
  }
}
