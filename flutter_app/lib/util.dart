import 'package:flutter/material.dart';
import 'package:intl/intl.dart';
import 'api.dart';

final NumberFormat _inr = NumberFormat.currency(locale: 'en_IN', symbol: '\u20B9', decimalDigits: 2);
String money(num v) => _inr.format(v);
double n(dynamic x) => (x as num?)?.toDouble() ?? 0.0;
List<Map<String, dynamic>> L(dynamic x) => ((x as List?) ?? []).map((e) => Map<String, dynamic>.from(e as Map)).toList();

void snack(BuildContext c, String msg, {bool error = false}) {
  ScaffoldMessenger.of(c).hideCurrentSnackBar();
  ScaffoldMessenger.of(c).showSnackBar(SnackBar(
    content: Text(msg),
    backgroundColor: error ? Colors.red.shade700 : null,
    behavior: SnackBarBehavior.floating,
  ));
}

/// Shows a PIN dialog and returns the 4-digit PIN (or null if cancelled).
Future<String?> askPin(BuildContext c, {String title = 'Enter transaction PIN'}) {
  final ctl = TextEditingController();
  return showDialog<String>(
    context: c,
    builder: (_) => AlertDialog(
      title: Text(title),
      content: TextField(
        controller: ctl,
        autofocus: true,
        obscureText: true,
        keyboardType: TextInputType.number,
        maxLength: 4,
        decoration: const InputDecoration(labelText: '4-digit PIN', prefixIcon: Icon(Icons.lock)),
        onSubmitted: (v) => Navigator.pop(c, v),
      ),
      actions: [
        TextButton(onPressed: () => Navigator.pop(c), child: const Text('Cancel')),
        FilledButton(onPressed: () => Navigator.pop(c, ctl.text), child: const Text('Confirm')),
      ],
    ),
  );
}

/// Fetches [path] and rebuilds with [builder]; the builder receives a reload callback.
class Loader extends StatefulWidget {
  final String path;
  final Map<String, String>? params;
  final Widget Function(BuildContext, Map<String, dynamic>, VoidCallback reload) builder;
  const Loader({super.key, required this.path, this.params, required this.builder});
  @override
  State<Loader> createState() => _LoaderState();
}

class _LoaderState extends State<Loader> {
  late Future<Map<String, dynamic>> f;
  @override
  void initState() {
    super.initState();
    f = Api.get(widget.path, widget.params);
  }

  void reload() => setState(() => f = Api.get(widget.path, widget.params));

  @override
  Widget build(BuildContext context) {
    return FutureBuilder<Map<String, dynamic>>(
      future: f,
      builder: (c, s) {
        if (!s.hasData) return const Center(child: CircularProgressIndicator());
        final d = s.data!;
        if (d['ok'] != true) {
          return Center(
            child: Column(mainAxisSize: MainAxisSize.min, children: [
              Text(d['error']?.toString() ?? 'Error', textAlign: TextAlign.center),
              const SizedBox(height: 8),
              OutlinedButton(onPressed: reload, child: const Text('Retry')),
            ]),
          );
        }
        return widget.builder(c, d, reload);
      },
    );
  }
}

Widget txnTile(Map<String, dynamic> t) {
  final credit = t['type'] == 'DEPOSIT' || t['type'] == 'TRANSFER_IN';
  final flagged = t['flagged'] == true;
  return ListTile(
    dense: true,
    leading: CircleAvatar(
      backgroundColor: (credit ? Colors.green : Colors.red).withOpacity(0.12),
      child: Icon(credit ? Icons.south_west : Icons.north_east, color: credit ? Colors.green : Colors.red, size: 18),
    ),
    title: Text(t['desc'] ?? '', maxLines: 1, overflow: TextOverflow.ellipsis),
    subtitle: Text('${t['cat']} \u2022 ${t['time']}${flagged ? '\n\u26A0 ${t['reason']}' : ''}'),
    isThreeLine: flagged,
    trailing: Text('${credit ? '+' : '-'}${money(n(t['amount']))}',
        style: TextStyle(color: credit ? Colors.green : Colors.red, fontWeight: FontWeight.w600)),
  );
}

Widget section(String t) => Padding(
      padding: const EdgeInsets.fromLTRB(16, 16, 16, 6),
      child: Text(t, style: const TextStyle(fontSize: 16, fontWeight: FontWeight.bold)),
    );
