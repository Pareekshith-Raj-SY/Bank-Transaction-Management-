# MY BANK - Bank Transaction Management System

| Field | Details |
| :--- | :--- |
| **Built by** | Pareekshith |
| **Project** | Data Structure Website |
| **Topic** | Bank Transaction Management System |

* **Live Website (Vercel):** https://bank-transaction-management.vercel.app/
* **Backend:** pure C (linked lists, queues, stacks) - a tiny HTTP/JSON server, no external libraries
* **Frontend:** Web (`web/index.html` with C Server + Supabase) & Flutter (Android, iOS, web, desktop)

```
bank_project/
  backend/       C server  (main.c, ds.h, sha256.h, Makefile)
  flutter_app/   Flutter app (lib/, pubspec.yaml)
```

## 1. Run the C backend

Needs `gcc` and `make` (Linux, macOS, or Windows via WSL / MSYS2-less WSL).

```bash
cd backend
make
./bank_server          # listens on http://localhost:8080  (or ./bank_server 9000)
```

On first start it creates `bank.dat` and seeds demo data (6 months of transactions):

| Role     | Email            | Password   | PIN  |
|----------|------------------|------------|------|
| Admin    | admin@bank.com   | admin123   | 1234 |
| Customer | demo@bank.com    | demo123    | 1234 |
| Customer | friend@bank.com  | friend123  | 1234 |

`make reset` deletes `bank.dat` so the data is re-seeded next start.

## 2. Run the Flutter app

```bash
cd flutter_app
flutter create .        # generates android/ ios/ web/ folders (keeps lib/ and pubspec.yaml)
flutter pub get
flutter run -d chrome   # or: flutter run   (Android emulator / phone / desktop)
```

* Android emulator reaches your PC at `http://10.0.2.2:8080` (already the default).
* Real phone: use your PC's LAN IP, e.g. `http://192.168.1.5:8080` - type it under **Server settings** on the login screen.
* Android release builds need `<uses-permission android:name="android.permission.INTERNET"/>` and `android:usesCleartextTraffic="true"` in `android/app/src/main/AndroidManifest.xml` (debug builds already allow it).

## 3. Where the data structures are used (for your viva)

| Structure | Where |
|-----------|-------|
| **Linked list** | users, transactions (oldest first), sessions, budgets, savings goals, beneficiaries, balance slips |
| **Queue (FIFO)** | scheduled / recurring payments (`ENQUEUE` at tail, `DEQUEUE` from head, due items run, others re-enqueue); notification queue (oldest dropped after 300) |
| **Stack (LIFO)** | audit trail (newest on top), login activity, "last 5 transactions" for the balance slip (push all, pop 5) |

All three are in `ds.h` (`ENQUEUE/DEQUEUE`, `PUSH/POP`) and used in `main.c`.
Data is saved to `bank.dat` after every write request.

### 3.1 Linked List (Complete C Program)

```c
#include <stdio.h>
#include <stdlib.h>

typedef struct Node {
    int id;
    double amount;
    struct Node *next;
} Node;

Node *head = NULL;

void insertEnd(int id, double amount) {
    Node *newNode = (Node *)malloc(sizeof(Node));
    newNode->id = id;
    newNode->amount = amount;
    newNode->next = NULL;

    if (head == NULL) {
        head = newNode;
        return;
    }
    Node *temp = head;
    while (temp->next != NULL) {
        temp = temp->next;
    }
    temp->next = newNode;
}

void displayList() {
    Node *temp = head;
    printf("Linked List (Transactions):\n");
    while (temp != NULL) {
        printf("  ID: %d | Amount: %.2f\n", temp->id, temp->amount);
        temp = temp->next;
    }
}

int main() {
    insertEnd(1, 5000.00);
    insertEnd(2, 1500.00);
    insertEnd(3, 2500.00);
    displayList();
    return 0;
}
```

### 3.2 Queue — FIFO (Complete C Program)

```c
#include <stdio.h>
#include <stdlib.h>

typedef struct QNode {
    int id;
    double amount;
    struct QNode *next;
} QNode;

QNode *front = NULL, *rear = NULL;

void enqueue(int id, double amount) {
    QNode *newNode = (QNode *)malloc(sizeof(QNode));
    newNode->id = id;
    newNode->amount = amount;
    newNode->next = NULL;

    if (rear == NULL) {
        front = rear = newNode;
        return;
    }
    rear->next = newNode;
    rear = newNode;
}

void dequeue() {
    if (front == NULL) {
        printf("Queue is empty\n");
        return;
    }
    QNode *temp = front;
    printf("Dequeued ID: %d | Amount: %.2f\n", temp->id, temp->amount);
    front = front->next;
    if (front == NULL) {
        rear = NULL;
    }
    free(temp);
}

int main() {
    enqueue(101, 1000.00);
    enqueue(102, 2000.00);
    enqueue(103, 3000.00);
    dequeue();
    dequeue();
    return 0;
}
```

### 3.3 Stack — LIFO (Complete C Program)

```c
#include <stdio.h>
#include <stdlib.h>

typedef struct SNode {
    int id;
    double amount;
    struct SNode *next;
} SNode;

SNode *top = NULL;

void push(int id, double amount) {
    SNode *newNode = (SNode *)malloc(sizeof(SNode));
    newNode->id = id;
    newNode->amount = amount;
    newNode->next = top;
    top = newNode;
}

void pop() {
    if (top == NULL) {
        printf("Stack is empty\n");
        return;
    }
    SNode *temp = top;
    printf("Popped ID: %d | Amount: %.2f\n", temp->id, temp->amount);
    top = top->next;
    free(temp);
}

int main() {
    push(1, 500.00);
    push(2, 1200.00);
    push(3, 3500.00);
    pop();
    pop();
    return 0;
}
```

## 4. Features

**Core** - register / login (SHA-256 + salt hashed passwords) with OTP two-step login, dashboard (balance hidden until tapped), deposit, withdraw, transfer, history with search + type/date/amount filters + pagination, PDF statement and CSV export, admin panel (users, all transactions, fraud-flagged filter, audit trail, freeze/unlock).

**Balance slip** - *Check balance* asks for the PIN, shows the balance and an ATM-style slip (ref no `BAL-YYYYMMDD-000001`, masked A/C, IFSC, last 5 txns from a stack, QR code of the ref no.), downloadable as an 80 mm PDF. Every slip is stored (slip history) and written to the audit log. Slips can be verified by reference number (balance hidden).

**Smart insights** - spending by category (auto-categorised from keywords like Swiggy, Uber, rent), 6-month income vs expense chart, monthly budgets with warnings at 80 % / 100 %, savings goals with suggested monthly amount.

**Security / fraud** - transaction PIN, adjustable daily limit, one-click account freeze (PIN to unfreeze), auto-logout (5 min in app, 10 min on server), account lock after 5 failed logins, login activity log, fraud rules (>= Rs 50,000 or 4+ transactions in 60 s are flagged + alert), full audit trail.

**Convenience** - beneficiaries with a cooling period (new/unsaved payees limited to Rs 10,000), scheduled & recurring payments (queue), in-app notifications, EMI calculator, split-bill tracker, dark mode.

**ACID demo** - on the Transfer tab switch on *Simulate failure*: money is debited, the transfer "crashes" and everything is rolled back; balance is unchanged.

## 5. Suggested demo script

1. Log in as `demo@bank.com`, enter the OTP shown in the dialog.
2. Home -> *Check balance + get slip* -> PIN 1234 -> Download PDF. Open More -> Balance slips -> verify the ref no.
3. Pay -> Transfer 500 to Priya (`501000000003`), then repeat 4 times quickly -> fraud alert appears in Notifications.
4. Transfer with *Simulate failure* on -> rollback message.
5. Insights -> show charts, add a Food budget, watch the 80 % warning after a Swiggy withdrawal.
6. Log in as admin in a second window -> Admin -> Audit trail and Transactions (flagged rows in red).

## 6. API (all POST bodies are form-encoded; `token` is sent with every call)

`/api/register /login /verify_otp /logout /dashboard /deposit /withdraw /transfer /history /statement /balance /slips /verify_slip /analytics /budget_set /budgets /goal_add /goals /goal_fund /benef_add /benefs /benef_del /sched_add /scheds /sched_cancel /notifs /notifs_clear /set_limit /change_pin /freeze /logins /admin/users /admin/txns /admin/audit /admin/freeze /admin/stats`

## 7. Honest limitations (good to mention in your report)

* Educational project: single-threaded server, plain HTTP, money stored as `double` (a real bank uses integer paise / decimal).
* The OTP is returned to the app in demo mode instead of being sent by SMS/email.
* Not included: QR scan-to-pay, email/SMS delivery, multi-language UI, chatbot, receipt upload, live exchange rates, loan approval workflow, credit-score estimator (only the EMI calculator).
* The Flutter code was written without a Flutter SDK available to compile it, so if `flutter pub get` / `flutter run` reports a small version-related error, tell me the message and I will fix it. The C backend was compiled and tested with curl.
