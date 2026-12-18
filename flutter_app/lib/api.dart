import 'dart:convert';
import 'package:flutter/foundation.dart';
import 'package:http/http.dart' as http;

/// Talks to the C backend (bank_server). All calls return the decoded JSON map.
class Api {
  static String base = kIsWeb
      ? 'http://localhost:8080'
      : (defaultTargetPlatform == TargetPlatform.android ? 'http://10.0.2.2:8080' : 'http://localhost:8080');
  static String token = '';
  static bool isAdmin = false;
  static String userName = '';
  static void Function()? onLogout;

  static Future<Map<String, dynamic>> call(String path, {Map<String, String>? p, bool post = false}) async {
    final params = <String, String>{...?p};
    if (token.isNotEmpty) params['token'] = token;
    try {
      final uri = Uri.parse(base + path);
      final http.Response r = post
          ? await http.post(uri, body: params).timeout(const Duration(seconds: 10))
          : await http.get(uri.replace(queryParameters: params)).timeout(const Duration(seconds: 10));
      final d = jsonDecode(r.body) as Map<String, dynamic>;
      if (r.statusCode == 401 && token.isNotEmpty) {
        token = '';
        onLogout?.call();
      }
      return d;
    } catch (e) {
      return {'ok': false, 'error': 'Cannot reach the bank server at $base'};
    }
  }

  static Future<Map<String, dynamic>> get(String path, [Map<String, String>? p]) => call(path, p: p);
  static Future<Map<String, dynamic>> post(String path, [Map<String, String>? p]) => call(path, p: p, post: true);

  /// Plain-text download (CSV statement).
  static Future<String> raw(String path) async {
    try {
      final uri = Uri.parse(base + path).replace(queryParameters: {'token': token});
      return (await http.get(uri).timeout(const Duration(seconds: 10))).body;
    } catch (e) {
      return '';
    }
  }
}
