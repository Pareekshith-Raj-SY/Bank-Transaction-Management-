import 'package:flutter/material.dart';
import '../api.dart';
import '../util.dart';

class MoneyScreen extends StatelessWidget {
  const MoneyScreen({super.key});
  @override
  Widget build(BuildContext context) {
    return const DefaultTabController(
      length: 5,
      child: Column(children: [
        TabBar(isScrollable: true, tabs: [
          Tab(text: 'Deposit'), Tab(text: 'Withdraw'), Tab(text: 'Transfer'), Tab(text: 'Payees'), Tab(text: 'Scheduled'),
        ]),
        Expanded(
          child: TabBarView(children: [
            _AmountForm(kind: 'deposit'),
            _AmountForm(kind: 'withdraw'),
            _TransferForm(),
            _Payees(),
            _Scheduled(),
          ]),
        ),
      ]),
    );
  }
}

Widget _tf(TextEditingController c, String label, {bool number = false, bool pin = false, int? max}) => Padding(
      padding: const EdgeInsets.only(bottom: 12),
      child: TextField(
        controller: c,
        obscureText: pin,
        maxLength: max,
        keyboardType: number || pin ? TextInputType.number : TextInputType.text,
        decoration: InputDecoration(labelText: label, border: const OutlineInputBorder()),
      ),
    );

class _AmountForm extends StatefulWidget {
  final String kind;
  const _AmountForm({required this.kind});
  @override
  State<_AmountForm> createState() => _AmountFormState();
}

class _AmountFormState extends State<_AmountForm> {
  final amt = TextEditingController(), desc = TextEditingController(), pin = TextEditingController();
  Future<void> go() async {
    final p = {'amount': amt.text, 'desc': desc.text};
    if (widget.kind == 'withdraw') p['pin'] = pin.text;
    final r = await Api.post('/api/${widget.kind}', p);
    if (!mounted) return;
    if (r['ok'] == true) {
      snack(context, '${widget.kind == 'deposit' ? 'Deposited' : 'Withdrawn'}. New balance ${money(n(r['balance']))}');
      amt.clear(); desc.clear(); pin.clear();
    } else {
      snack(context, r['error'].toString(), error: true);
    }
  }

  @override
  Widget build(BuildContext context) {
    final w = widget.kind == 'withdraw';
    return ListView(padding: const EdgeInsets.all(16), children: [
      _tf(amt, 'Amount (\u20B9)', number: true),
      _tf(desc, w ? 'Note (e.g. ATM cash, Swiggy)' : 'Note (e.g. Salary)'),
      if (w) _tf(pin, 'Transaction PIN', pin: true, max: 4),
      FilledButton(onPressed: go, child: Text(w ? 'Withdraw' : 'Deposit')),
    ]);
  }
}

class _TransferForm extends StatefulWidget {
  const _TransferForm();
  @override
  State<_TransferForm> createState() => _TransferFormState();
}

class _TransferFormState extends State<_TransferForm> {
  final to = TextEditingController(), amt = TextEditingController(), desc = TextEditingController(), pin = TextEditingController();
  bool fail = false;
  Future<void> go() async {
    final r = await Api.post('/api/transfer', {'to': to.text, 'amount': amt.text, 'desc': desc.text, 'pin': pin.text, 'fail': fail ? '1' : '0'});
    if (!mounted) return;
    if (r['ok'] == true) {
      final fl = r['flagged'] == true ? '\n\u26A0 Flagged: ${r['reason']}' : '';
      snack(context, 'Transfer successful. Balance ${money(n(r['balance']))}$fl');
      amt.clear(); desc.clear(); pin.clear();
    } else {
      snack(context, r['error'].toString(), error: true);
    }
  }

  @override
  Widget build(BuildContext context) {
    return ListView(padding: const EdgeInsets.all(16), children: [
      Loader(
        path: '/api/benefs',
        builder: (c, d, _) {
          final items = L(d['items']);
          if (items.isEmpty) return const SizedBox.shrink();
          return Wrap(spacing: 8, children: items.map((b) => ActionChip(avatar: const Icon(Icons.person, size: 16), label: Text('${b['nick']}'), onPressed: () => setState(() => to.text = '${b['acct']}'))).toList());
        },
      ),
      const SizedBox(height: 8),
      _tf(to, 'Recipient account number', number: true),
      _tf(amt, 'Amount (\u20B9)', number: true),
      _tf(desc, 'Note'),
      _tf(pin, 'Transaction PIN', pin: true, max: 4),
      SwitchListTile(
        contentPadding: EdgeInsets.zero,
        title: const Text('Simulate failure (rollback demo)'),
        subtitle: const Text('Debit happens, then the transfer fails and is fully rolled back'),
        value: fail,
        onChanged: (v) => setState(() => fail = v),
      ),
      FilledButton(onPressed: go, child: const Text('Send money')),
      const SizedBox(height: 8),
      const Text('Fraud rules: \u20B950,000+ or 4+ quick transactions get flagged. New/unsaved payees are limited to \u20B910,000.', style: TextStyle(fontSize: 12)),
    ]);
  }
}

class _Payees extends StatefulWidget {
  const _Payees();
  @override
  State<_Payees> createState() => _PayeesState();
}

class _PayeesState extends State<_Payees> {
  final acct = TextEditingController(), nick = TextEditingController();
  Key k = UniqueKey();
  Future<void> add() async {
    final r = await Api.post('/api/benef_add', {'acct': acct.text, 'nick': nick.text});
    if (!mounted) return;
    if (r['ok'] == true) {
      snack(context, 'Payee saved. Cooling period: ${r['cooling_secs']}s before large transfers.');
      acct.clear(); nick.clear();
      setState(() => k = UniqueKey());
    } else {
      snack(context, r['error'].toString(), error: true);
    }
  }

  @override
  Widget build(BuildContext context) {
    return ListView(padding: const EdgeInsets.all(16), children: [
      _tf(acct, 'Account number', number: true),
      _tf(nick, 'Nickname'),
      FilledButton(onPressed: add, child: const Text('Save beneficiary')),
      SizedBox(
        height: 400,
        child: Loader(
          key: k,
          path: '/api/benefs',
          builder: (c, d, reload) => ListView(children: L(d['items']).map((b) {
            final left = (b['cooling_left'] as num).toInt();
            return ListTile(
              leading: const CircleAvatar(child: Icon(Icons.person)),
              title: Text('${b['nick']} (${b['name']})'),
              subtitle: Text('${b['acct']}${left > 0 ? '  \u2022  cooling: ${left}s' : '  \u2022  active'}'),
              trailing: IconButton(
                icon: const Icon(Icons.delete_outline),
                onPressed: () async { await Api.post('/api/benef_del', {'id': '${b['id']}'}); reload(); },
              ),
            );
          }).toList()),
        ),
      ),
    ]);
  }
}

class _Scheduled extends StatefulWidget {
  const _Scheduled();
  @override
  State<_Scheduled> createState() => _ScheduledState();
}

class _ScheduledState extends State<_Scheduled> {
  final to = TextEditingController(), amt = TextEditingController(), desc = TextEditingController();
  final mins = TextEditingController(text: '1'), rep = TextEditingController(text: '0'), pin = TextEditingController();
  Key k = UniqueKey();
  Future<void> add() async {
    final r = await Api.post('/api/sched_add', {'to': to.text, 'amount': amt.text, 'desc': desc.text, 'mins': mins.text, 'repeat_mins': rep.text, 'pin': pin.text});
    if (!mounted) return;
    if (r['ok'] == true) {
      snack(context, 'Scheduled. It runs automatically from the server queue.');
      pin.clear();
      setState(() => k = UniqueKey());
    } else {
      snack(context, r['error'].toString(), error: true);
    }
  }

  @override
  Widget build(BuildContext context) {
    return ListView(padding: const EdgeInsets.all(16), children: [
      _tf(to, 'Recipient account number', number: true),
      _tf(amt, 'Amount (\u20B9)', number: true),
      _tf(desc, 'Description (e.g. Rent)'),
      Row(children: [
        Expanded(child: _tf(mins, 'Run in (minutes)', number: true)),
        const SizedBox(width: 12),
        Expanded(child: _tf(rep, 'Repeat every (min, 0 = once)', number: true)),
      ]),
      _tf(pin, 'Transaction PIN', pin: true, max: 4),
      FilledButton(onPressed: add, child: const Text('Add to payment queue')),
      SizedBox(
        height: 400,
        child: Loader(
          key: k,
          path: '/api/scheds',
          builder: (c, d, reload) => ListView(children: L(d['items']).map((s) => ListTile(
                leading: const Icon(Icons.schedule),
                title: Text('${s['desc']} \u2022 ${money(n(s['amount']))}'),
                subtitle: Text('To ${s['to']}\nNext: ${s['due']}${(s['repeat_mins'] as num) > 0 ? ' (every ${s['repeat_mins']} min)' : ''}'),
                isThreeLine: true,
                trailing: IconButton(
                  icon: const Icon(Icons.cancel_outlined),
                  onPressed: () async { await Api.post('/api/sched_cancel', {'id': '${s['id']}'}); reload(); },
                ),
              )).toList()),
        ),
      ),
    ]);
  }
}
