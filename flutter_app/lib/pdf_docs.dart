import 'dart:typed_data';
import 'package:pdf/pdf.dart';
import 'package:pdf/widgets.dart' as pw;
import 'package:printing/printing.dart';
import 'util.dart';

/// ATM-style balance slip (80mm roll) with a QR code holding the reference number.
Future<Uint8List> buildSlipPdf(Map<String, dynamic> s) async {
  final doc = pw.Document();
  final last = L(s['last']);
  pw.Widget row(String a, String b) => pw.Padding(
      padding: const pw.EdgeInsets.symmetric(vertical: 1.5),
      child: pw.Row(mainAxisAlignment: pw.MainAxisAlignment.spaceBetween, children: [
        pw.Text(a, style: const pw.TextStyle(fontSize: 8)),
        pw.Text(b, style: pw.TextStyle(fontSize: 8, fontWeight: pw.FontWeight.bold)),
      ]));
  doc.addPage(pw.Page(
    pageFormat: PdfPageFormat.roll80,
    margin: const pw.EdgeInsets.all(12),
    build: (_) => pw.Column(crossAxisAlignment: pw.CrossAxisAlignment.stretch, children: [
      pw.Center(child: pw.Text(s['bank'] ?? 'MY BANK', style: pw.TextStyle(fontSize: 16, fontWeight: pw.FontWeight.bold))),
      pw.Center(child: pw.Text('Balance Enquiry Slip', style: const pw.TextStyle(fontSize: 9))),
      pw.Divider(),
      row('Ref No', '${s['ref']}'),
      row('Date', '${s['time']}'),
      row('Name', '${s['name']}'),
      row('A/C No', '${s['masked']}'),
      row('Type', '${s['type']}'),
      row('IFSC', '${s['ifsc']}'),
      row('Branch', '${s['branch']}'),
      pw.Divider(),
      pw.Center(child: pw.Text('Available Balance', style: const pw.TextStyle(fontSize: 9))),
      pw.Center(child: pw.Text('Rs. ${n(s['balance']).toStringAsFixed(2)}', style: pw.TextStyle(fontSize: 15, fontWeight: pw.FontWeight.bold))),
      pw.Divider(),
      pw.Text('Last 5 transactions', style: pw.TextStyle(fontSize: 9, fontWeight: pw.FontWeight.bold)),
      pw.SizedBox(height: 3),
      ...last.map((t) => row('${t['time']}'.split(' ').first + ' ' + (t['type'] == 'DEPOSIT' || t['type'] == 'TRANSFER_IN' ? 'CR' : 'DR'),
          'Rs.${n(t['amount']).toStringAsFixed(2)}')),
      pw.SizedBox(height: 8),
      pw.Center(child: pw.BarcodeWidget(barcode: pw.Barcode.qrCode(), data: '${s['ref']}', width: 80, height: 80)),
      pw.SizedBox(height: 4),
      pw.Center(child: pw.Text('Scan / enter the ref no. on the Verify Slip page', style: const pw.TextStyle(fontSize: 6))),
      pw.Center(child: pw.Text('Computer-generated slip. No signature required.', style: const pw.TextStyle(fontSize: 6))),
      pw.Center(child: pw.Text('Generated on ${s['time']}', style: const pw.TextStyle(fontSize: 6))),
    ]),
  ));
  return doc.save();
}

Future<void> shareSlip(Map<String, dynamic> s) async =>
    Printing.sharePdf(bytes: await buildSlipPdf(s), filename: '${s['ref']}.pdf');

/// Full account statement as an A4 PDF table.
Future<void> shareStatement(String name, String acct, List<Map<String, dynamic>> items) async {
  final doc = pw.Document();
  doc.addPage(pw.MultiPage(
    pageFormat: PdfPageFormat.a4,
    build: (_) => [
      pw.Text('MY BANK - Account Statement', style: pw.TextStyle(fontSize: 18, fontWeight: pw.FontWeight.bold)),
      pw.Text('$name   |   A/C $acct'),
      pw.SizedBox(height: 10),
      pw.TableHelper.fromTextArray(
        headerStyle: pw.TextStyle(fontWeight: pw.FontWeight.bold, fontSize: 9),
        cellStyle: const pw.TextStyle(fontSize: 8),
        headers: ['Date', 'Type', 'Description', 'Amount', 'Balance'],
        data: items
            .map((t) => ['${t['time']}', '${t['type']}', '${t['desc']}', n(t['amount']).toStringAsFixed(2), n(t['balance_after']).toStringAsFixed(2)])
            .toList(),
      ),
    ],
  ));
  await Printing.sharePdf(bytes: await doc.save(), filename: 'statement.pdf');
}
