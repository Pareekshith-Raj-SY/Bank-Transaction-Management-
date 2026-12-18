import 'dart:async';
import 'package:flutter/material.dart';
import 'api.dart';
import 'util.dart';
import 'screens/home.dart';

final ValueNotifier<ThemeMode> themeMode = ValueNotifier(ThemeMode.system);

void main() => runApp(const BankApp());

class BankApp extends StatelessWidget {
  const BankApp({super.key});
  @override
  Widget build(BuildContext context) {
    return ValueListenableBuilder<ThemeMode>(
      valueListenable: themeMode,
      builder: (_, mode, __) => MaterialApp(
        title: 'MY BANK',
        debugShowCheckedModeBanner: false,
        themeMode: mode,
        theme: ThemeData(colorSchemeSeed: Colors.indigo, useMaterial3: true),
        darkTheme: ThemeData(colorSchemeSeed: Colors.indigo, brightness: Brightness.dark, useMaterial3: true),
        home: const Gate(),
      ),
    );
  }
}

class Gate extends StatefulWidget {
  const Gate({super.key});
  @override
  State<Gate> createState() => _GateState();
}

class _GateState extends State<Gate> {
  bool loggedIn = false;
  @override
  void initState() {
    super.initState();
    Api.onLogout = () {
      if (mounted) setState(() => loggedIn = false);
    };
  }

  @override
  Widget build(BuildContext context) {
    if (!loggedIn) return AuthScreen(onDone: () => setState(() => loggedIn = true));
    return Shell(onLogout: () async {
      await Api.post('/api/logout');
      Api.token = '';
      setState(() => loggedIn = false);
    });
  }
}

class AuthScreen extends StatefulWidget {
  final VoidCallback onDone;
  const AuthScreen({super.key, required this.onDone});
  @override
  State<AuthScreen> createState() => _AuthScreenState();
}

class _AuthScreenState extends State<AuthScreen> {
  final email = TextEditingController(), pass = TextEditingController();
  final name = TextEditingController(), pin = TextEditingController();
  final server = TextEditingController(text: Api.base);
  bool register = false, busy = false;

  Future<void> submit() async {
    Api.base = server.text.trim();
    setState(() => busy = true);
    if (register) {
      final r = await Api.post('/api/register', {'name': name.text, 'email': email.text, 'password': pass.text, 'pin': pin.text});
      setState(() => busy = false);
      if (!mounted) return;
      if (r['ok'] == true) {
        snack(context, 'Account created (A/C ${r['acct']}). Please log in.');
        setState(() => register = false);
      } else {
        snack(context, r['error'].toString(), error: true);
      }
      return;
    }
    final r = await Api.post('/api/login', {'email': email.text, 'password': pass.text});
    setState(() => busy = false);
    if (!mounted) return;
    if (r['ok'] != true) return snack(context, r['error'].toString(), error: true);
    if (r['otp_required'] == true) {
      final otp = await showDialog<String>(context: context, builder: (_) => OtpDialog(demoOtp: '${r['demo_otp']}'));
      if (otp == null) return;
      final v = await Api.post('/api/verify_otp', {'uid': '${r['uid']}', 'otp': otp});
      if (!mounted) return;
      if (v['ok'] != true) return snack(context, v['error'].toString(), error: true);
      _enter(v);
    } else {
      _enter(r);
    }
  }

  void _enter(Map<String, dynamic> v) {
    Api.token = v['token'];
    Api.isAdmin = v['is_admin'] == true;
    Api.userName = v['name'];
    widget.onDone();
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      body: Center(
        child: SingleChildScrollView(
          padding: const EdgeInsets.all(24),
          child: ConstrainedBox(
            constraints: const BoxConstraints(maxWidth: 400),
            child: Column(children: [
              const Icon(Icons.account_balance, size: 64),
              const SizedBox(height: 8),
              const Text('MY BANK', style: TextStyle(fontSize: 28, fontWeight: FontWeight.bold)),
              Text(register ? 'Create your account' : 'Secure login', style: Theme.of(context).textTheme.bodyMedium),
              const SizedBox(height: 20),
              if (register) ...[
                TextField(controller: name, decoration: const InputDecoration(labelText: 'Full name', border: OutlineInputBorder())),
                const SizedBox(height: 12),
              ],
              TextField(controller: email, keyboardType: TextInputType.emailAddress, decoration: const InputDecoration(labelText: 'Email', border: OutlineInputBorder())),
              const SizedBox(height: 12),
              TextField(controller: pass, obscureText: true, decoration: const InputDecoration(labelText: 'Password', border: OutlineInputBorder())),
              if (register) ...[
                const SizedBox(height: 12),
                TextField(controller: pin, obscureText: true, maxLength: 4, keyboardType: TextInputType.number, decoration: const InputDecoration(labelText: '4-digit transaction PIN', border: OutlineInputBorder())),
              ],
              const SizedBox(height: 12),
              SizedBox(width: double.infinity, child: FilledButton(onPressed: busy ? null : submit, child: Text(register ? 'Register' : 'Login'))),
              TextButton(onPressed: () => setState(() => register = !register), child: Text(register ? 'I already have an account' : 'Create new account')),
              if (!register)
                Wrap(spacing: 8, children: [
                  ActionChip(label: const Text('Demo user'), onPressed: () => setState(() { email.text = 'demo@bank.com'; pass.text = 'demo123'; })),
                  ActionChip(label: const Text('Admin'), onPressed: () => setState(() { email.text = 'admin@bank.com'; pass.text = 'admin123'; })),
                  ActionChip(label: const Text('Friend'), onPressed: () => setState(() { email.text = 'friend@bank.com'; pass.text = 'friend123'; })),
                ]),
              const SizedBox(height: 12),
              ExpansionTile(
                title: const Text('Server settings', style: TextStyle(fontSize: 13)),
                children: [
                  TextField(controller: server, decoration: const InputDecoration(labelText: 'Backend URL (e.g. http://192.168.1.5:8080)', border: OutlineInputBorder())),
                  const SizedBox(height: 8),
                ],
              ),
            ]),
          ),
        ),
      ),
    );
  }
}

class OtpDialog extends StatelessWidget {
  final String demoOtp;
  const OtpDialog({super.key, required this.demoOtp});
  @override
  Widget build(BuildContext context) {
    final ctl = TextEditingController();
    return AlertDialog(
      title: const Text('Two-step verification'),
      content: Column(mainAxisSize: MainAxisSize.min, children: [
        Container(
          padding: const EdgeInsets.all(8),
          decoration: BoxDecoration(color: Colors.amber.withOpacity(0.2), borderRadius: BorderRadius.circular(8)),
          child: Text('Demo mode: no SMS is sent.\nYour OTP is $demoOtp'),
        ),
        const SizedBox(height: 12),
        TextField(controller: ctl, keyboardType: TextInputType.number, maxLength: 6, decoration: const InputDecoration(labelText: 'Enter 6-digit OTP', border: OutlineInputBorder())),
      ]),
      actions: [
        TextButton(onPressed: () => Navigator.pop(context), child: const Text('Cancel')),
        FilledButton(onPressed: () => Navigator.pop(context, ctl.text), child: const Text('Verify')),
      ],
    );
  }
}

/// Wraps the app after login. Any touch resets the 5-minute inactivity timer (auto-logout).
class Shell extends StatefulWidget {
  final VoidCallback onLogout;
  const Shell({super.key, required this.onLogout});
  @override
  State<Shell> createState() => _ShellState();
}

class _ShellState extends State<Shell> {
  Timer? idle;
  void _reset() {
    idle?.cancel();
    idle = Timer(const Duration(minutes: 5), () {
      if (mounted) {
        snack(context, 'Logged out due to inactivity', error: true);
        widget.onLogout();
      }
    });
  }

  @override
  void initState() {
    super.initState();
    _reset();
  }

  @override
  void dispose() {
    idle?.cancel();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => Listener(onPointerDown: (_) => _reset(), child: HomeScreen(onLogout: widget.onLogout));
}
