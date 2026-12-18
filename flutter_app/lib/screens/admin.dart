import 'package:flutter/material.dart';
import '../api.dart';
import '../util.dart';

class AdminScreen extends StatelessWidget {
  const AdminScreen({super.key});
  @override
  Widget build(BuildContext context) {
    return DefaultTabController(
      length: 4,
      child: Column(children: [
        const TabBar(isScrollable: true, tabs: [Tab(text: 'Overview'), Tab(text: 'Users'), Tab(text: 'Transactions'), Tab(text: 'Audit trail')]),
        Expanded(
          child: TabBarView(children: [
            Loader(
              path: '/api/admin/stats',
              builder: (c, d, reload) => ListView(padding: const EdgeInsets.all(16), children: [
                _card('Customers', '${d['users']}', Icons.people),
                _card('Transactions', '${d['transactions']}', Icons.swap_horiz),
                _card('Flagged (fraud)', '${d['flagged']}', Icons.warning),
                _card('Frozen / locked accounts', '${d['frozen']}', Icons.lock),
                _card('Total deposits held', money(n(d['total_balance'])), Icons.account_balance),
                OutlinedButton(onPressed: reload, child: const Text('Refresh')),
              ]),
            ),
            Loader(
              path: '/api/admin/users',
              builder: (c, d, reload) => ListView(children: L(d['items']).map((u) => ListTile(
                    leading: Icon(u['admin'] == true ? Icons.shield : Icons.person),
                    title: Text('${u['name']}  \u2022  ${money(n(u['balance']))}'),
                    subtitle: Text('${u['email']}\nA/C ${u['acct']}${u['locked'] == true ? '  \u2022  LOCKED' : ''}'),
                    isThreeLine: true,
                    trailing: u['admin'] == true
                        ? null
                        : Switch(
                            value: u['frozen'] == true || u['locked'] == true,
                            onChanged: (v) async {
                              await Api.post('/api/admin/freeze', {'uid': '${u['id']}', 'on': v ? '1' : '0'});
                              reload();
                            },
                          ),
                  )).toList()),
            ),
            Loader(
              path: '/api/admin/txns',
              builder: (c, d, _) => ListView(children: L(d['items']).map((x) {
                    final t = Map<String, dynamic>.from(x['txn'] as Map);
                    return Container(
                      color: t['flagged'] == true ? Colors.red.withOpacity(0.08) : null,
                      child: Column(children: [
                        Padding(padding: const EdgeInsets.only(left: 16, top: 6), child: Align(alignment: Alignment.centerLeft, child: Text('${x['user']}', style: const TextStyle(fontSize: 11, fontWeight: FontWeight.bold)))),
                        txnTile(t),
                      ]),
                    );
                  }).toList()),
            ),
            Loader(
              path: '/api/admin/audit',
              builder: (c, d, _) => ListView(children: L(d['items']).map((a) => ListTile(
                    dense: true,
                    leading: const Icon(Icons.history, size: 18),
                    title: Text('${a['action']}  \u2022  ${a['user']}'),
                    subtitle: Text('${a['time']}\n${a['detail']}'),
                    isThreeLine: true,
                  )).toList()),
            ),
          ]),
        ),
      ]),
    );
  }

  Widget _card(String t, String v, IconData i) => Card(child: ListTile(leading: Icon(i), title: Text(t), trailing: Text(v, style: const TextStyle(fontSize: 18, fontWeight: FontWeight.bold))));
}
