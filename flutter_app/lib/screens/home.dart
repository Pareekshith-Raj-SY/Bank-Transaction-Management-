import 'package:flutter/material.dart';
import '../api.dart';
import 'dashboard.dart';
import 'money.dart';
import 'history.dart';
import 'insights.dart';
import 'more.dart';
import 'admin.dart';

class HomeScreen extends StatefulWidget {
  final VoidCallback onLogout;
  const HomeScreen({super.key, required this.onLogout});
  @override
  State<HomeScreen> createState() => _HomeScreenState();
}

class _HomeScreenState extends State<HomeScreen> {
  int idx = 0;
  @override
  Widget build(BuildContext context) {
    final pages = <Widget>[
      const DashboardScreen(),
      const MoneyScreen(),
      const HistoryScreen(),
      const InsightsScreen(),
      MoreScreen(onLogout: widget.onLogout),
      if (Api.isAdmin) const AdminScreen(),
    ];
    final dests = <NavigationDestination>[
      const NavigationDestination(icon: Icon(Icons.home_outlined), selectedIcon: Icon(Icons.home), label: 'Home'),
      const NavigationDestination(icon: Icon(Icons.swap_horiz), label: 'Pay'),
      const NavigationDestination(icon: Icon(Icons.receipt_long_outlined), selectedIcon: Icon(Icons.receipt_long), label: 'History'),
      const NavigationDestination(icon: Icon(Icons.pie_chart_outline), selectedIcon: Icon(Icons.pie_chart), label: 'Insights'),
      const NavigationDestination(icon: Icon(Icons.menu), label: 'More'),
      if (Api.isAdmin) const NavigationDestination(icon: Icon(Icons.admin_panel_settings_outlined), selectedIcon: Icon(Icons.admin_panel_settings), label: 'Admin'),
    ];
    return Scaffold(
      appBar: AppBar(title: const Text('MY BANK'), centerTitle: false),
      body: SafeArea(child: IndexedStack(index: idx, children: pages)),
      bottomNavigationBar: NavigationBar(selectedIndex: idx, onDestinationSelected: (i) => setState(() => idx = i), destinations: dests),
    );
  }
}
