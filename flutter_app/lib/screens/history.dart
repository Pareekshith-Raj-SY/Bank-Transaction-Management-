import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import '../api.dart';
import '../util.dart';
import '../pdf_docs.dart';

class HistoryScreen extends StatefulWidget {
  const HistoryScreen({super.key});
  @override
  State<HistoryScreen> createState() => _HistoryScreenState();
}

class _HistoryScreenState extends State<HistoryScreen> {
  final q = TextEditingController(), minC = TextEditingController(), maxC = TextEditingController();
  String type = 'ALL', from = '', to = '';
  int page = 1;
  Key k = UniqueKey();

  String _fmt(DateTime d) => '${d.year}-${d.month.toString().padLeft(2, '0')}-${d.day.toString().padLeft(2, '0')}';

  Future<void> pick(bool isFrom) async {
    final d = await showDatePicker(context: context, initialDate: DateTime.now(), firstDate: DateTime(2020), lastDate: DateTime(2100));
    if (d != null) setState(() { if (isFrom) { from = _fmt(d); } else { to = _fmt(d); } });
  }

  void apply() => setState(() { page = 1; k = UniqueKey(); });

  Future<void> pdf() async {
    final r = await Api.get('/api/history', {'per': '1000'});
    final dash = await Api.get('/api/dashboard');
    if (r['ok'] == true && dash['ok'] == true) await shareStatement('${dash['name']}', '${dash['acct']}', L(r['items']));
  }

  Future<void> csv() async {
    final t = await Api.raw('/api/statement');
    await Clipboard.setData(ClipboardData(text: t));
    if (mounted) snack(context, 'CSV statement copied to clipboard (${t.split('\n').length - 1} rows)');
  }

  @override
  Widget build(BuildContext context) {
    final params = {'q': q.text, 'type': type, 'from': from, 'to': to, 'min': minC.text, 'max': maxC.text, 'page': '$page', 'per': '10'};
    return Column(children: [
      ExpansionTile(
        title: const Text('Search & filters'),
        leading: const Icon(Icons.filter_list),
        childrenPadding: const EdgeInsets.symmetric(horizontal: 16),
        children: [
          TextField(controller: q, decoration: const InputDecoration(labelText: 'Search description / category', prefixIcon: Icon(Icons.search))),
          const SizedBox(height: 8),
          DropdownButtonFormField<String>(
            value: type,
            decoration: const InputDecoration(labelText: 'Type'),
            items: const ['ALL', 'DEPOSIT', 'WITHDRAW', 'TRANSFER_OUT', 'TRANSFER_IN'].map((e) => DropdownMenuItem(value: e, child: Text(e))).toList(),
            onChanged: (v) => setState(() => type = v ?? 'ALL'),
          ),
          Row(children: [
            Expanded(child: TextField(controller: minC, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: 'Min \u20B9'))),
            const SizedBox(width: 12),
            Expanded(child: TextField(controller: maxC, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: 'Max \u20B9'))),
          ]),
          Row(children: [
            Expanded(child: TextButton.icon(onPressed: () => pick(true), icon: const Icon(Icons.date_range), label: Text(from.isEmpty ? 'From date' : from))),
            Expanded(child: TextButton.icon(onPressed: () => pick(false), icon: const Icon(Icons.date_range), label: Text(to.isEmpty ? 'To date' : to))),
          ]),
          Row(children: [
            FilledButton(onPressed: apply, child: const Text('Apply')),
            const SizedBox(width: 8),
            TextButton(
              onPressed: () { q.clear(); minC.clear(); maxC.clear(); type = 'ALL'; from = ''; to = ''; apply(); },
              child: const Text('Clear'),
            ),
          ]),
          const SizedBox(height: 8),
        ],
      ),
      Padding(
        padding: const EdgeInsets.symmetric(horizontal: 12),
        child: Row(children: [
          OutlinedButton.icon(onPressed: pdf, icon: const Icon(Icons.picture_as_pdf), label: const Text('PDF statement')),
          const SizedBox(width: 8),
          OutlinedButton.icon(onPressed: csv, icon: const Icon(Icons.table_chart), label: const Text('Copy CSV')),
        ]),
      ),
      Expanded(
        child: Loader(
          key: ValueKey('$k$page'),
          path: '/api/history',
          params: params,
          builder: (c, d, reload) {
            final items = L(d['items']);
            final pages = (d['pages'] as num).toInt();
            return Column(children: [
              Expanded(
                child: items.isEmpty
                    ? const Center(child: Text('No transactions match'))
                    : ListView(children: items.map(txnTile).toList()),
              ),
              Row(mainAxisAlignment: MainAxisAlignment.center, children: [
                IconButton(onPressed: page > 1 ? () => setState(() => page--) : null, icon: const Icon(Icons.chevron_left)),
                Text('Page $page of $pages  (${d['total']} txns)'),
                IconButton(onPressed: page < pages ? () => setState(() => page++) : null, icon: const Icon(Icons.chevron_right)),
              ]),
            ]);
          },
        ),
      ),
    ]);
  }
}
