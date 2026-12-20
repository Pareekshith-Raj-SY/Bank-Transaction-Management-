/* MY BANK - Bank Transaction Management System (C backend)
 * Tiny HTTP/JSON server using linked lists, queues and stacks (see ds.h).
 * Build: make      Run: ./bank_server [port]
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <math.h>
#include <ctype.h>
#include <sys/time.h>
#include <stdarg.h>
#include <unistd.h>
#include <signal.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "sha256.h"
#include "ds.h"

#define DATA_FILE "bank.dat"
#define SESSION_IDLE 600          /* auto-logout after 10 min inactivity */
#define OTP_ENABLED 1             /* 2-step login (demo OTP is returned in the API response) */
#define FRAUD_LARGE 50000.0
#define NEW_PAYEE_LIMIT 10000.0
#define COOLING_SECS 120          /* cooling period for new beneficiaries (demo value) */
#define DEFAULT_DAILY_LIMIT 100000.0
#define BANK_NAME "MY BANK"
#define IFSC "MYBK0001234"
#define BRANCH "Bengaluru Main Branch"

/* ---------- global data (heads/tails of every list, queue and stack) ---------- */
static Counters C;
static User *users_h, *users_t;                 /* linked list */
static Txn *txns_h, *txns_t;                    /* linked list (oldest first) */
static Session *sessions;                       /* linked list */
static Budget *bud_h, *bud_t;                   /* linked list */
static Goal *goal_h, *goal_t;                   /* linked list */
static Benef *ben_h, *ben_t;                    /* linked list */
static Slip *slip_h, *slip_t;                   /* linked list */
static Sched *q_h, *q_t;                        /* QUEUE: scheduled payments */
static Notif *nq_h, *nq_t;                      /* QUEUE: notifications */
static Audit *audit_h, *audit_t;                /* STACK: audit trail */
static Login *login_h, *login_t;                /* STACK: login activity */

static void scpy(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s ? s : ""); }

/* ---------- growable string buffer + JSON helpers ---------- */
typedef struct { char *d; size_t n, cap; } SB;
static SB out;
static int http_status = 200;
static const char *out_ctype = "application/json";
static char out_extra[160];
static void sb_init(SB *s) { s->cap = 8192; s->n = 0; s->d = malloc(s->cap); s->d[0] = 0; }
static void sb_reset(SB *s) { s->n = 0; s->d[0] = 0; }
static void sb_add(SB *s, const char *fmt, ...) {
    va_list a, b; va_start(a, fmt); va_copy(b, a);
    int need = vsnprintf(NULL, 0, fmt, a); va_end(a);
    if (need < 0) { va_end(b); return; }
    while (s->n + need + 1 > s->cap) { s->cap *= 2; s->d = realloc(s->d, s->cap); }
    vsnprintf(s->d + s->n, need + 1, fmt, b); va_end(b); s->n += need;
}
static void sb_jstr(SB *s, const char *v) {
    sb_add(s, "\"");
    for (; *v; v++) {
        unsigned char c = *v;
        if (c == '"' || c == '\\') sb_add(s, "\\%c", c);
        else if (c < 32) sb_add(s, " ");
        else sb_add(s, "%c", c);
    }
    sb_add(s, "\"");
}
static void jerr(int code, const char *msg) {
    http_status = code; out_ctype = "application/json"; out_extra[0] = 0; sb_reset(&out);
    sb_add(&out, "{\"ok\":false,\"error\":"); sb_jstr(&out, msg); sb_add(&out, "}");
}
static void jstart(void) { sb_add(&out, "{\"ok\":true"); }
static void jend(void) { sb_add(&out, "}"); }
static void kv_s(const char *k, const char *v) { sb_add(&out, ",\"%s\":", k); sb_jstr(&out, v); }
static void kv_d(const char *k, double v) { sb_add(&out, ",\"%s\":%.2f", k, v); }
static void kv_i(const char *k, long v) { sb_add(&out, ",\"%s\":%ld", k, v); }
static void kv_b(const char *k, int v) { sb_add(&out, ",\"%s\":%s", k, v ? "true" : "false"); }

/* ---------- request parameters ---------- */
typedef struct { char k[24]; char v[200]; } Param;
static Param P[40]; static int NP;
static char hdr_auth[80], hdr_ua[64], client_ip[20];
static const char *gp(const char *k) { for (int i = 0; i < NP; i++) if (!strcmp(P[i].k, k)) return P[i].v; return ""; }
static double gd(const char *k) { return atof(gp(k)); }
static void urldecode(char *dst, const char *src, size_t max) {
    size_t j = 0;
    for (; *src && j + 1 < max; src++) {
        if (*src == '+') dst[j++] = ' ';
        else if (*src == '%' && isxdigit((unsigned char)src[1]) && isxdigit((unsigned char)src[2])) {
            char h[3] = {src[1], src[2], 0}; dst[j++] = (char)strtol(h, NULL, 16); src += 2;
        } else dst[j++] = *src;
    }
    dst[j] = 0;
}
static void parse_kv(char *s) {
    char *save, *tok = strtok_r(s, "&", &save);
    while (tok && NP < 40) {
        char *eq = strchr(tok, '=');
        if (eq) { *eq = 0; urldecode(P[NP].k, tok, sizeof P[NP].k); urldecode(P[NP].v, eq + 1, sizeof P[NP].v); NP++; }
        tok = strtok_r(NULL, "&", &save);
    }
}

/* ---------- utilities ---------- */
static void fmt_time(time_t t, char *b) { struct tm tm; localtime_r(&t, &tm); strftime(b, 32, "%d-%m-%Y %H:%M:%S", &tm); }
static int month_index(time_t t) { struct tm tm; localtime_r(&t, &tm); return tm.tm_year * 12 + tm.tm_mon; }
static int same_day(time_t a, time_t b) {
    struct tm x, y; localtime_r(&a, &x); localtime_r(&b, &y);
    return x.tm_year == y.tm_year && x.tm_yday == y.tm_yday;
}
static void rand_hex(char *o, int n) {
    FILE *f = fopen("/dev/urandom", "rb"); unsigned char b[32];
    if (f && fread(b, 1, (n + 1) / 2, f) == (size_t)((n + 1) / 2)) { for (int i = 0; i < n; i++) sprintf(o + i, "%x", (i % 2 ? b[i/2] & 15 : b[i/2] >> 4)); }
    else for (int i = 0; i < n; i++) sprintf(o + i, "%x", rand() & 15);
    if (f) fclose(f);
    o[n] = 0;
}
static void hash_pw(const User *u, const char *pw, char *o) { char b[200]; snprintf(b, sizeof b, "%s|pw|%s", u->salt, pw); sha256_hex(b, o); }
static void hash_pin(const char *salt, const char *pin, char *o) { char b[200]; snprintf(b, sizeof b, "%s|pin|%s", salt, pin); sha256_hex(b, o); }
static int pin_ok(const User *u, const char *pin) { char h[65]; hash_pin(u->salt, pin, h); return !strcmp(h, u->pin_hash); }
static int ci_has(const char *h, const char *n) {
    size_t ln = strlen(n); if (!ln) return 1;
    for (; *h; h++) if (strncasecmp(h, n, ln) == 0) return 1;
    return 0;
}
static time_t parse_date(const char *s, int end) {
    struct tm tm; memset(&tm, 0, sizeof tm);
    if (!*s || !strptime(s, "%Y-%m-%d", &tm)) return 0;
    tm.tm_isdst = -1; if (end) { tm.tm_hour = 23; tm.tm_min = 59; tm.tm_sec = 59; }
    return mktime(&tm);
}
static void mask_acct(const User *u, char *o, size_t n) { size_t l = strlen(u->acct); snprintf(o, n, "XXXXXXXX%s", u->acct + (l > 4 ? l - 4 : 0)); }

/* ---------- list lookups (linked-list traversal) ---------- */
static User *find_user_id(int id) { for (User *u = users_h; u; u = u->next) if (u->id == id) return u; return NULL; }
static User *find_user_email(const char *e) { for (User *u = users_h; u; u = u->next) if (!strcasecmp(u->email, e)) return u; return NULL; }
static User *find_user_acct(const char *a) { for (User *u = users_h; u; u = u->next) if (!strcmp(u->acct, a)) return u; return NULL; }
static Benef *find_benef(int uid, const char *acct) { for (Benef *b = ben_h; b; b = b->next) if (b->uid == uid && !strcmp(b->acct, acct)) return b; return NULL; }

/* ---------- queue / stack users ---------- */
static void notify(int uid, const char *msg) {                       /* QUEUE: enqueue */
    Notif *n = calloc(1, sizeof *n); n->id = C.nid++; n->uid = uid; scpy(n->msg, sizeof n->msg, msg); n->ts = time(NULL);
    ENQUEUE(nq_h, nq_t, n);
    int c = 0; for (Notif *p = nq_h; p; p = p->next) c++;
    if (c > 300) { Notif *o; DEQUEUE(nq_h, nq_t, o); free(o); }      /* QUEUE: dequeue oldest */
}
static void audit(int uid, const char *action, const char *detail) { /* STACK: push */
    Audit *a = calloc(1, sizeof *a); a->id = C.aid++; a->uid = uid; scpy(a->action, sizeof a->action, action);
    scpy(a->detail, sizeof a->detail, detail); a->ts = time(NULL);
    PUSH(audit_h, a); if (!audit_t) audit_t = a;
}
static void push_login(int uid, int ok) {                            /* STACK: push */
    Login *l = calloc(1, sizeof *l); l->uid = uid; l->ok = ok; l->ts = time(NULL);
    scpy(l->ip, sizeof l->ip, client_ip); scpy(l->device, sizeof l->device, hdr_ua[0] ? hdr_ua : "Unknown device");
    PUSH(login_h, l); if (!login_t) login_t = l;
}

/* ---------- transactions ---------- */
static int is_credit(const char *type) { return !strcmp(type, "DEPOSIT") || !strcmp(type, "TRANSFER_IN"); }
static void categorize(const char *desc, const char *type, char *cat) {
    static const char *rules[][2] = {
        {"swiggy","Food"},{"zomato","Food"},{"restaurant","Food"},{"cafe","Food"},{"grocery","Food"},{"dinner","Food"},
        {"rent","Rent"},{"uber","Travel"},{"ola ","Travel"},{"irctc","Travel"},{"flight","Travel"},{"petrol","Travel"},
        {"amazon","Shopping"},{"flipkart","Shopping"},{"myntra","Shopping"},{"shopping","Shopping"},
        {"netflix","Entertainment"},{"spotify","Entertainment"},{"movie","Entertainment"},{"subscription","Entertainment"},
        {"electricity","Bills"},{"bill","Bills"},{"recharge","Bills"},{"wifi","Bills"},{"savings","Savings"}};
    for (size_t i = 0; i < sizeof rules / sizeof rules[0]; i++) if (ci_has(desc, rules[i][0])) { scpy(cat, 16, rules[i][1]); return; }
    if (is_credit(type)) scpy(cat, 16, "Income");
    else if (!strcmp(type, "WITHDRAW")) scpy(cat, 16, "Cash");
    else scpy(cat, 16, "Transfer");
}
/* record a transaction in the linked list (balance already updated by caller) */
static Txn *log_txn(User *u, const char *type, double amt, const char *desc, int other, time_t ts) {
    Txn *t = calloc(1, sizeof *t); t->id = C.tid++; t->uid = u->id; scpy(t->type, sizeof t->type, type);
    t->amount = amt; t->balance_after = u->balance; scpy(t->desc, sizeof t->desc, desc); t->other_uid = other; t->ts = ts;
    categorize(desc, type, t->cat);
    if (txns_t) txns_t->next = t; else txns_h = t; txns_t = t;
    return t;
}
static Txn *add_txn(User *u, const char *type, double amt, const char *desc, int other, time_t ts) {
    if (is_credit(type)) u->balance += amt; else u->balance -= amt;
    return log_txn(u, type, amt, desc, other, ts);
}
static double daily_out(const User *u) {
    double s = 0; time_t now = time(NULL);
    for (Txn *t = txns_h; t; t = t->next)
        if (t->uid == u->id && same_day(t->ts, now) && (!strcmp(t->type, "WITHDRAW") || !strcmp(t->type, "TRANSFER_OUT"))) s += t->amount;
    return s;
}
static double spent_month(int uid, const char *cat, time_t now) {
    double s = 0; int mi = month_index(now);
    for (Txn *t = txns_h; t; t = t->next)
        if (t->uid == uid && !is_credit(t->type) && month_index(t->ts) == mi && !strcmp(t->cat, cat)) s += t->amount;
    return s;
}
static void check_budget(User *u, const char *cat) {
    time_t now = time(NULL); char m[140];
    for (Budget *b = bud_h; b; b = b->next) if (b->uid == u->id && !strcmp(b->cat, cat)) {
        double pct = spent_month(u->id, cat, now) / b->limit * 100.0;
        if (pct >= 100) { snprintf(m, sizeof m, "Budget alert: you have EXCEEDED your %s budget (%.0f%%)", cat, pct); notify(u->id, m); audit(u->id, "BUDGET_ALERT", m); }
        else if (pct >= 80) { snprintf(m, sizeof m, "Budget warning: %.0f%% of your %s budget used", pct, cat); notify(u->id, m); }
    }
}
static void fraud_check(User *u, Txn *t) {                              /* rule-based fraud detection */
    const char *why = NULL; int recent = 0; time_t now = time(NULL);
    if (t->amount >= FRAUD_LARGE) why = "Unusually large amount";
    for (Txn *x = txns_h; x; x = x->next) if (x->uid == u->id && x != t && now - x->ts <= 60) recent++;
    if (recent >= 3) why = "Rapid repeated transactions";
    if (why) {
        char m[140]; t->flagged = 1; scpy(t->flag_reason, sizeof t->flag_reason, why);
        snprintf(m, sizeof m, "FRAUD ALERT: %s (Rs %.2f) flagged - %s", t->type, t->amount, why);
        notify(u->id, m); audit(u->id, "FRAUD_ALERT", m);
    }
}
/* Atomic transfer with rollback. Returns the debit Txn or NULL (+ *err). */
static Txn *do_transfer(User *from, User *to, double amt, const char *desc, int sim_fail, int skip_payee, const char **err) {
    time_t now = time(NULL);
    if (!to) { *err = "Recipient account not found"; return NULL; }
    if (from == to) { *err = "Cannot transfer to your own account"; return NULL; }
    if (from->frozen) { *err = "Your account is frozen"; return NULL; }
    if (to->frozen) { *err = "Recipient account is frozen"; return NULL; }
    if (amt <= 0 || amt > 10000000) { *err = "Invalid amount"; return NULL; }
    if (amt > from->balance) { *err = "Insufficient balance"; return NULL; }
    if (daily_out(from) + amt > from->daily_limit) { *err = "Daily transfer limit exceeded"; return NULL; }
    if (!skip_payee) {
        Benef *b = find_benef(from->id, to->acct);
        int trusted = b && (now - b->created >= COOLING_SECS);
        if (!trusted && amt > NEW_PAYEE_LIMIT) { *err = "New or unsaved payee limit is Rs 10000. Save the beneficiary and wait for the cooling period."; return NULL; }
    }
    double ob_f = from->balance, ob_t = to->balance;
    from->balance -= amt;                                               /* step 1: debit  */
    if (sim_fail) { from->balance = ob_f; to->balance = ob_t; *err = "Transfer failed midway - ROLLED BACK. No money was lost or duplicated."; return NULL; }
    to->balance += amt;                                                 /* step 2: credit */
    char d1[100], d2[100];
    snprintf(d1, sizeof d1, "To %s: %s", to->name, desc);
    snprintf(d2, sizeof d2, "From %s: %s", from->name, desc);
    Txn *o = log_txn(from, "TRANSFER_OUT", amt, d1, to->id, now);       /* step 3: log    */
    log_txn(to, "TRANSFER_IN", amt, d2, from->id, now);
    char m[140];
    snprintf(m, sizeof m, "Rs %.2f debited, sent to %s", amt, to->name); notify(from->id, m);
    snprintf(m, sizeof m, "Rs %.2f credited from %s", amt, from->name); notify(to->id, m);
    audit(from->id, "TRANSFER", d1);
    fraud_check(from, o);
    check_budget(from, o->cat);
    return o;
}

/* ---------- scheduled payments: a QUEUE that is drained on every request ---------- */
static void process_scheduled(void) {
    time_t now = time(NULL); int n = 0;
    for (Sched *s = q_h; s; s = s->next) n++;
    for (int i = 0; i < n; i++) {
        Sched *s; DEQUEUE(q_h, q_t, s); if (!s) break;
        if (s->due > now) { ENQUEUE(q_h, q_t, s); continue; }          /* not due: back to the tail */
        User *f = find_user_id(s->uid), *t = find_user_acct(s->to); const char *err = "User missing"; char d[100], m[140];
        snprintf(d, sizeof d, "[Scheduled] %s", s->desc);
        Txn *tx = (f && t) ? do_transfer(f, t, s->amount, d, 0, 1, &err) : NULL;
        if (tx) snprintf(m, sizeof m, "Scheduled payment of Rs %.2f executed", s->amount);
        else snprintf(m, sizeof m, "Scheduled payment of Rs %.2f FAILED: %s", s->amount, err);
        if (f) notify(f->id, m);
        if (s->repeat_mins > 0) { s->due += (time_t)s->repeat_mins * 60; ENQUEUE(q_h, q_t, s); } else free(s);
    }
}

/* ---------- auth ---------- */
static User *auth(void) {
    const char *tok = gp("token"); if (!*tok) tok = hdr_auth;
    time_t now = time(NULL);
    for (Session *s = sessions; s; s = s->next) if (!strcmp(s->token, tok)) {
        if (now - s->last > SESSION_IDLE) { jerr(401, "Session expired due to inactivity. Please login again."); return NULL; }
        s->last = now; User *u = find_user_id(s->uid); if (u) return u;
    }
    jerr(401, "Not logged in"); return NULL;
}
#define NEED_USER User *u = auth(); if (!u) return;
#define NEED_ADMIN NEED_USER if (!u->is_admin) { jerr(403, "Admin access only"); return; }
#define NEED_PIN if (!pin_ok(u, gp("pin"))) { audit(u->id, "WRONG_PIN", ""); jerr(403, "Wrong transaction PIN"); return; }

/* ---------- JSON writers ---------- */
static void txn_json(const Txn *t) {
    char tb[32]; fmt_time(t->ts, tb);
    sb_add(&out, "{\"id\":%d,\"type\":\"%s\",\"amount\":%.2f,\"balance_after\":%.2f,\"cat\":\"%s\",\"flagged\":%s,\"time\":\"%s\",\"desc\":",
           t->id, t->type, t->amount, t->balance_after, t->cat, t->flagged ? "true" : "false", tb);
    sb_jstr(&out, t->desc); sb_add(&out, ",\"reason\":"); sb_jstr(&out, t->flag_reason); sb_add(&out, "}");
}
/* last N transactions via a STACK: push every txn of the user, then pop N (newest first) */
static void last_n_json(const char *key, const User *u, int n) {
    TNode *top = NULL, *x;
    for (Txn *t = txns_h; t; t = t->next) if (t->uid == u->id) { x = malloc(sizeof *x); x->t = t; PUSH(top, x); }
    sb_add(&out, ",\"%s\":[", key);
    for (int k = 0; top && k < n; k++) { POP(top, x); if (k) sb_add(&out, ","); txn_json(x->t); free(x); }
    while (top) { POP(top, x); free(x); }
    sb_add(&out, "]");
}

/* ---------- handlers: account ---------- */
static void h_ping(void) { jstart(); kv_s("service", BANK_NAME); jend(); }

static void h_register(void) {
    const char *name = gp("name"), *email = gp("email"), *pw = gp("password"), *pin = gp("pin");
    if (strlen(name) < 2) return jerr(400, "Name is too short");
    if (!strchr(email, '@') || strlen(email) < 5) return jerr(400, "Invalid email");
    if (strlen(pw) < 6) return jerr(400, "Password must be at least 6 characters");
    if (strlen(pin) != 4 || strspn(pin, "0123456789") != 4) return jerr(400, "PIN must be exactly 4 digits");
    if (find_user_email(email)) return jerr(409, "Email already registered");
    User *u = calloc(1, sizeof *u); u->id = C.uid++;
    scpy(u->name, sizeof u->name, name); scpy(u->email, sizeof u->email, email);
    rand_hex(u->salt, 12); hash_pw(u, pw, u->pass_hash); hash_pin(u->salt, pin, u->pin_hash);
    snprintf(u->acct, sizeof u->acct, "5010%08d", u->id);
    u->daily_limit = DEFAULT_DAILY_LIMIT; u->created = time(NULL);
    if (users_t) users_t->next = u; else users_h = u; users_t = u;
    audit(u->id, "REGISTER", email); notify(u->id, "Welcome to MY BANK! Your account is ready.");
    jstart(); kv_s("acct", u->acct); jend();
}
static void finish_login(User *u) {
    Session *s = calloc(1, sizeof *s); rand_hex(s->token, 32); s->uid = u->id; s->last = time(NULL);
    s->next = sessions; sessions = s;
    jstart(); kv_s("token", s->token); kv_s("name", u->name); kv_b("is_admin", u->is_admin); jend();
}
static void h_login(void) {
    User *u = find_user_email(gp("email"));
    if (!u) { push_login(0, 0); return jerr(401, "Invalid email or password"); }
    if (u->locked) return jerr(403, "Account locked after too many failed attempts. Contact the admin.");
    char h[65]; hash_pw(u, gp("password"), h);
    if (strcmp(h, u->pass_hash)) {
        u->fail_count++; push_login(u->id, 0); audit(u->id, "LOGIN_FAILED", "bad password");
        if (u->fail_count >= 5) { u->locked = 1; notify(u->id, "Account locked after 5 failed logins."); audit(u->id, "ACCOUNT_LOCKED", ""); }
        return jerr(401, "Invalid email or password");
    }
    u->fail_count = 0; push_login(u->id, 1); audit(u->id, "LOGIN", "password verified");
    if (OTP_ENABLED) {
        snprintf(u->otp, sizeof u->otp, "%06d", rand() % 1000000); u->otp_exp = time(NULL) + 300;
        jstart(); kv_b("otp_required", 1); kv_i("uid", u->id); kv_s("demo_otp", u->otp); jend();
    } else finish_login(u);
}
static void h_verify_otp(void) {
    User *u = find_user_id(atoi(gp("uid")));
    if (!u || !u->otp[0] || time(NULL) > u->otp_exp || strcmp(u->otp, gp("otp"))) return jerr(401, "Invalid or expired OTP");
    u->otp[0] = 0; finish_login(u);
}
static void h_logout(void) {
    const char *tok = gp("token");
    for (Session **pp = &sessions; *pp; pp = &(*pp)->next) if (!strcmp((*pp)->token, tok)) { Session *d = *pp; *pp = d->next; free(d); break; }
    jstart(); jend();
}
static void h_dashboard(void) {
    NEED_USER char mk[24]; mask_acct(u, mk, sizeof mk); int unread = 0;
    for (Notif *n = nq_h; n; n = n->next) if (n->uid == u->id) unread++;
    jstart(); kv_s("name", u->name); kv_s("email", u->email); kv_s("acct", u->acct); kv_s("masked", mk);
    kv_s("type", "Savings Account"); kv_s("ifsc", IFSC); kv_s("branch", BRANCH);
    kv_d("balance", u->balance); kv_d("daily_limit", u->daily_limit); kv_d("daily_used", daily_out(u));
    kv_b("frozen", u->frozen); kv_i("unread", unread); last_n_json("recent", u, 5); jend();
}

/* ---------- handlers: money ---------- */
static void h_deposit(void) {
    NEED_USER if (u->frozen) return jerr(403, "Account is frozen");
    double a = gd("amount"); if (a <= 0 || a > 1000000) return jerr(400, "Enter an amount between 1 and 10,00,000");
    const char *d = *gp("desc") ? gp("desc") : "Cash deposit";
    Txn *t = add_txn(u, "DEPOSIT", a, d, 0, time(NULL)); char m[140];
    snprintf(m, sizeof m, "Rs %.2f deposited", a); notify(u->id, m); audit(u->id, "DEPOSIT", m); fraud_check(u, t);
    jstart(); kv_d("balance", u->balance); jend();
}
static void h_withdraw(void) {
    NEED_USER if (u->frozen) return jerr(403, "Account is frozen");
    NEED_PIN double a = gd("amount");
    if (a <= 0) return jerr(400, "Invalid amount");
    if (a > u->balance) return jerr(400, "Insufficient balance");
    if (daily_out(u) + a > u->daily_limit) return jerr(400, "Daily limit exceeded");
    const char *d = *gp("desc") ? gp("desc") : "Cash withdrawal";
    Txn *t = add_txn(u, "WITHDRAW", a, d, 0, time(NULL)); char m[140];
    snprintf(m, sizeof m, "Rs %.2f withdrawn", a); notify(u->id, m); audit(u->id, "WITHDRAW", m);
    fraud_check(u, t); check_budget(u, t->cat);
    jstart(); kv_d("balance", u->balance); jend();
}
static void h_transfer(void) {
    NEED_USER NEED_PIN const char *err = "Failed";
    Txn *t = do_transfer(u, find_user_acct(gp("to")), gd("amount"), *gp("desc") ? gp("desc") : "Fund transfer", !strcmp(gp("fail"), "1"), 0, &err);
    if (!t) { audit(u->id, "TRANSFER_FAILED", err); return jerr(400, err); }
    jstart(); kv_d("balance", u->balance); kv_b("flagged", t->flagged); kv_s("reason", t->flag_reason); jend();
}
static void h_history(void) {
    NEED_USER const char *q = gp("q"), *type = gp("type");
    time_t from = parse_date(gp("from"), 0), to = parse_date(gp("to"), 1);
    double mn = *gp("min") ? gd("min") : -1, mx = *gp("max") ? gd("max") : -1;
    int page = atoi(gp("page")), per = atoi(gp("per")); if (page < 1) page = 1; if (per < 1 || per > 1000) per = 10;
    int cnt = 0; for (Txn *t = txns_h; t; t = t->next) if (t->uid == u->id) cnt++;
    Txn **arr = malloc(sizeof(Txn *) * (cnt + 1)); int m = 0;
    for (Txn *t = txns_h; t; t = t->next) {
        if (t->uid != u->id) continue;
        if (*type && strcmp(type, "ALL") && strcmp(type, t->type)) continue;
        if (*q && !ci_has(t->desc, q) && !ci_has(t->cat, q)) continue;
        if (from && t->ts < from) continue; if (to && t->ts > to) continue;
        if (mn >= 0 && t->amount < mn) continue; if (mx >= 0 && t->amount > mx) continue;
        arr[m++] = t;
    }
    int pages = (m + per - 1) / per; if (!pages) pages = 1; if (page > pages) page = pages;
    jstart(); kv_i("total", m); kv_i("page", page); kv_i("pages", pages); sb_add(&out, ",\"items\":[");
    int start = (page - 1) * per;
    for (int i = start; i < m && i < start + per; i++) { if (i > start) sb_add(&out, ","); txn_json(arr[m - 1 - i]); }  /* newest first */
    sb_add(&out, "]"); jend(); free(arr);
}
static void h_statement(void) {
    NEED_USER sb_reset(&out);
    sb_add(&out, "id,time,type,amount,balance_after,category,description\n");
    for (Txn *t = txns_h; t; t = t->next) if (t->uid == u->id) {
        char tb[32], d[90]; fmt_time(t->ts, tb); scpy(d, sizeof d, t->desc); for (char *c = d; *c; c++) if (*c == '"' || *c == ',') *c = ' ';
        sb_add(&out, "%d,%s,%s,%.2f,%.2f,%s,%s\n", t->id, tb, t->type, t->amount, t->balance_after, t->cat, d);
    }
    out_ctype = "text/csv"; snprintf(out_extra, sizeof out_extra, "Content-Disposition: attachment; filename=statement.csv\r\n");
}

/* ---------- handlers: balance slip ---------- */
static void h_balance(void) {
    NEED_USER NEED_PIN time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm);
    Slip *s = calloc(1, sizeof *s); s->id = C.sid++; s->uid = u->id; s->balance = u->balance; s->ts = now;
    snprintf(s->ref, sizeof s->ref, "BAL-%04d%02d%02d-%06d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, s->id);
    if (slip_t) slip_t->next = s; else slip_h = s; slip_t = s;
    audit(u->id, "BALANCE_SLIP", s->ref);
    char tb[32], mk[24]; fmt_time(now, tb); mask_acct(u, mk, sizeof mk);
    jstart(); kv_s("bank", BANK_NAME); kv_s("ref", s->ref); kv_s("time", tb); kv_s("name", u->name); kv_s("masked", mk);
    kv_s("type", "Savings Account"); kv_s("ifsc", IFSC); kv_s("branch", BRANCH); kv_d("balance", u->balance);
    last_n_json("last", u, 5); jend();
}
static void h_slips(void) {
    NEED_USER jstart(); sb_add(&out, ",\"items\":["); int first = 1;
    for (Slip *s = slip_h; s; s = s->next) if (s->uid == u->id) {
        char tb[32]; fmt_time(s->ts, tb); if (!first) sb_add(&out, ","); first = 0;
        sb_add(&out, "{\"ref\":\"%s\",\"balance\":%.2f,\"time\":\"%s\"}", s->ref, s->balance, tb);
    }
    sb_add(&out, "]"); jend();
}
static void h_verify_slip(void) {                                       /* public: balance is hidden */
    for (Slip *s = slip_h; s; s = s->next) if (!strcmp(s->ref, gp("ref"))) {
        User *u = find_user_id(s->uid); char tb[32], mk[24]; fmt_time(s->ts, tb); mask_acct(u, mk, sizeof mk);
        jstart(); kv_b("valid", 1); kv_s("ref", s->ref); kv_s("time", tb); kv_s("masked", mk); kv_s("holder", u->name); jend(); return;
    }
    jstart(); kv_b("valid", 0); jend();
}

/* ---------- handlers: insights ---------- */
static void h_analytics(void) {
    NEED_USER time_t now = time(NULL); int mi = month_index(now); char cn[24][16]; double cs[24]; int nc = 0; double tot = 0;
    double inc[6] = {0}, exp_[6] = {0};
    for (Txn *t = txns_h; t; t = t->next) {
        if (t->uid != u->id) continue; int ago = mi - month_index(t->ts);
        if (ago >= 0 && ago < 6) { if (is_credit(t->type)) inc[5 - ago] += t->amount; else exp_[5 - ago] += t->amount; }
        if (ago == 0 && !is_credit(t->type)) {
            int k; for (k = 0; k < nc; k++) if (!strcmp(cn[k], t->cat)) break;
            if (k == nc && nc < 24) { scpy(cn[nc], 16, t->cat); cs[nc++] = 0; }
            if (k < 24) { cs[k] += t->amount; tot += t->amount; }
        }
    }
    static const char *mn[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    struct tm tm; localtime_r(&now, &tm);
    jstart(); kv_d("month_total", tot); sb_add(&out, ",\"categories\":[");
    for (int i = 0; i < nc; i++) sb_add(&out, "%s{\"cat\":\"%s\",\"amount\":%.2f}", i ? "," : "", cn[i], cs[i]);
    sb_add(&out, "],\"trend\":[");
    for (int i = 0; i < 6; i++) sb_add(&out, "%s{\"label\":\"%s\",\"income\":%.2f,\"expense\":%.2f}", i ? "," : "", mn[((tm.tm_mon - (5 - i)) % 12 + 12) % 12], inc[i], exp_[i]);
    sb_add(&out, "]"); jend();
}
static void h_budget_set(void) {
    NEED_USER const char *cat = gp("cat"); double lim = gd("limit");
    if (!*cat || lim <= 0) return jerr(400, "Category and a positive limit are required");
    Budget *b; for (b = bud_h; b; b = b->next) if (b->uid == u->id && !strcasecmp(b->cat, cat)) break;
    if (!b) { b = calloc(1, sizeof *b); b->id = C.bid++; b->uid = u->id; scpy(b->cat, sizeof b->cat, cat); if (bud_t) bud_t->next = b; else bud_h = b; bud_t = b; }
    b->limit = lim; jstart(); jend();
}
static void h_budgets(void) {
    NEED_USER time_t now = time(NULL); jstart(); sb_add(&out, ",\"items\":["); int first = 1;
    for (Budget *b = bud_h; b; b = b->next) if (b->uid == u->id) {
        double sp = spent_month(u->id, b->cat, now); if (!first) sb_add(&out, ","); first = 0;
        sb_add(&out, "{\"cat\":\"%s\",\"limit\":%.2f,\"spent\":%.2f,\"pct\":%.1f}", b->cat, b->limit, sp, sp / b->limit * 100.0);
    }
    sb_add(&out, "]"); jend();
}
static void h_goal_add(void) {
    NEED_USER double t = gd("target"); int mo = atoi(gp("months"));
    if (!*gp("name") || t <= 0 || mo < 1) return jerr(400, "Name, target and months are required");
    Goal *g = calloc(1, sizeof *g); g->id = C.gid++; g->uid = u->id; scpy(g->name, sizeof g->name, gp("name")); g->target = t; g->months = mo;
    if (goal_t) goal_t->next = g; else goal_h = g; goal_t = g; jstart(); jend();
}
static void h_goals(void) {
    NEED_USER jstart(); sb_add(&out, ",\"items\":["); int first = 1;
    for (Goal *g = goal_h; g; g = g->next) if (g->uid == u->id) {
        double rem = g->target - g->saved; if (rem < 0) rem = 0; if (!first) sb_add(&out, ","); first = 0;
        sb_add(&out, "{\"id\":%d,\"target\":%.2f,\"saved\":%.2f,\"months\":%d,\"monthly\":%.2f,\"name\":", g->id, g->target, g->saved, g->months, rem / g->months);
        sb_jstr(&out, g->name); sb_add(&out, "}");
    }
    sb_add(&out, "]"); jend();
}
static void h_goal_fund(void) {
    NEED_USER if (u->frozen) return jerr(403, "Account is frozen");
    double a = gd("amount"); Goal *g; for (g = goal_h; g; g = g->next) if (g->id == atoi(gp("id")) && g->uid == u->id) break;
    if (!g) return jerr(404, "Goal not found"); if (a <= 0 || a > u->balance) return jerr(400, "Invalid amount or insufficient balance");
    char d[90]; snprintf(d, sizeof d, "Savings goal: %s", g->name); add_txn(u, "WITHDRAW", a, d, 0, time(NULL)); g->saved += a;
    notify(u->id, "Money moved to your savings goal"); jstart(); kv_d("balance", u->balance); jend();
}

/* ---------- handlers: payees, scheduled payments, notifications ---------- */
static void h_benef_add(void) {
    NEED_USER User *t = find_user_acct(gp("acct"));
    if (!t || t == u) return jerr(400, "Valid account number of another customer required");
    if (find_benef(u->id, t->acct)) return jerr(409, "Already saved");
    Benef *b = calloc(1, sizeof *b); b->id = C.fid++; b->uid = u->id; scpy(b->acct, sizeof b->acct, t->acct);
    scpy(b->nick, sizeof b->nick, *gp("nick") ? gp("nick") : t->name); b->created = time(NULL);
    if (ben_t) ben_t->next = b; else ben_h = b; ben_t = b; audit(u->id, "BENEFICIARY_ADDED", t->acct);
    jstart(); kv_i("cooling_secs", COOLING_SECS); jend();
}
static void h_benefs(void) {
    NEED_USER time_t now = time(NULL); jstart(); sb_add(&out, ",\"items\":["); int first = 1;
    for (Benef *b = ben_h; b; b = b->next) if (b->uid == u->id) {
        User *t = find_user_acct(b->acct); long left = COOLING_SECS - (long)(now - b->created); if (left < 0) left = 0;
        if (!first) sb_add(&out, ","); first = 0;
        sb_add(&out, "{\"id\":%d,\"acct\":\"%s\",\"active\":%s,\"cooling_left\":%ld,\"nick\":", b->id, b->acct, left == 0 ? "true" : "false", left);
        sb_jstr(&out, b->nick); sb_add(&out, ",\"name\":"); sb_jstr(&out, t ? t->name : "?"); sb_add(&out, "}");
    }
    sb_add(&out, "]"); jend();
}
static void h_benef_del(void) {
    NEED_USER for (Benef **pp = &ben_h; *pp; pp = &(*pp)->next) if ((*pp)->id == atoi(gp("id")) && (*pp)->uid == u->id) {
        Benef *d = *pp; *pp = d->next; if (ben_t == d) { ben_t = NULL; for (Benef *x = ben_h; x; x = x->next) ben_t = x; } free(d); break; }
    jstart(); jend();
}
static void h_sched_add(void) {
    NEED_USER NEED_PIN double a = gd("amount"); int mins = atoi(gp("mins")), rep = atoi(gp("repeat_mins"));
    if (!find_user_acct(gp("to")) || a <= 0 || mins < 0) return jerr(400, "Valid recipient account, amount and delay are required");
    Sched *s = calloc(1, sizeof *s); s->id = C.qid++; s->uid = u->id; scpy(s->to, sizeof s->to, gp("to")); s->amount = a;
    scpy(s->desc, sizeof s->desc, *gp("desc") ? gp("desc") : "Recurring payment"); s->due = time(NULL) + (time_t)mins * 60; s->repeat_mins = rep > 0 ? rep : 0;
    ENQUEUE(q_h, q_t, s); audit(u->id, "SCHEDULE_ADDED", s->desc); jstart(); kv_i("id", s->id); jend();
}
static void h_scheds(void) {
    NEED_USER jstart(); sb_add(&out, ",\"items\":["); int first = 1;
    for (Sched *s = q_h; s; s = s->next) if (s->uid == u->id) {
        char tb[32]; fmt_time(s->due, tb); if (!first) sb_add(&out, ","); first = 0;
        sb_add(&out, "{\"id\":%d,\"to\":\"%s\",\"amount\":%.2f,\"due\":\"%s\",\"repeat_mins\":%d,\"desc\":", s->id, s->to, s->amount, tb, s->repeat_mins);
        sb_jstr(&out, s->desc); sb_add(&out, "}");
    }
    sb_add(&out, "]"); jend();
}
static void h_sched_cancel(void) {
    NEED_USER int n = 0; for (Sched *s = q_h; s; s = s->next) n++;
    for (int i = 0; i < n; i++) { Sched *s; DEQUEUE(q_h, q_t, s); if (s->id == atoi(gp("id")) && s->uid == u->id) free(s); else ENQUEUE(q_h, q_t, s); }
    jstart(); jend();
}
static void h_notifs(void) {
    NEED_USER Notif *arr[300]; int m = 0;
    for (Notif *n = nq_h; n && m < 300; n = n->next) if (n->uid == u->id) arr[m++] = n;
    jstart(); sb_add(&out, ",\"items\":[");
    for (int i = m - 1; i >= 0 && i >= m - 40; i--) {
        char tb[32]; fmt_time(arr[i]->ts, tb); sb_add(&out, "%s{\"time\":\"%s\",\"msg\":", i < m - 1 ? "," : "", tb); sb_jstr(&out, arr[i]->msg); sb_add(&out, "}");
    }
    sb_add(&out, "]"); jend();
}
static void h_notifs_clear(void) {
    NEED_USER int n = 0; for (Notif *p = nq_h; p; p = p->next) n++;
    for (int i = 0; i < n; i++) { Notif *p; DEQUEUE(nq_h, nq_t, p); if (p->uid == u->id) free(p); else ENQUEUE(nq_h, nq_t, p); }
    jstart(); jend();
}

/* ---------- handlers: security ---------- */
static void h_set_limit(void) {
    NEED_USER NEED_PIN double l = gd("limit"); if (l < 100 || l > 10000000) return jerr(400, "Limit must be between 100 and 1,00,00,000");
    u->daily_limit = l; audit(u->id, "LIMIT_CHANGED", ""); jstart(); kv_d("daily_limit", l); jend();
}
static void h_change_pin(void) {
    NEED_USER NEED_PIN const char *np = gp("new_pin");
    if (strlen(np) != 4 || strspn(np, "0123456789") != 4) return jerr(400, "New PIN must be 4 digits");
    hash_pin(u->salt, np, u->pin_hash); audit(u->id, "PIN_CHANGED", ""); notify(u->id, "Your transaction PIN was changed"); jstart(); jend();
}
static void h_freeze(void) {
    NEED_USER int on = !strcmp(gp("on"), "1");
    if (!on) { NEED_PIN }
    u->frozen = on; audit(u->id, on ? "ACCOUNT_FROZEN" : "ACCOUNT_UNFROZEN", ""); notify(u->id, on ? "Account frozen. Transactions are blocked." : "Account unfrozen.");
    jstart(); kv_b("frozen", u->frozen); jend();
}
static void h_logins(void) {
    NEED_USER jstart(); sb_add(&out, ",\"items\":["); int k = 0;
    for (Login *l = login_h; l && k < 15; l = l->next) if (l->uid == u->id) {                  /* newest first = stack order */
        char tb[32]; fmt_time(l->ts, tb); sb_add(&out, "%s{\"time\":\"%s\",\"ip\":\"%s\",\"ok\":%s,\"device\":", k ? "," : "", tb, l->ip, l->ok ? "true" : "false");
        sb_jstr(&out, l->device); sb_add(&out, "}"); k++;
    }
    sb_add(&out, "]"); jend();
}

/* ---------- handlers: admin ---------- */
static void h_admin_users(void) {
    NEED_ADMIN jstart(); sb_add(&out, ",\"items\":["); int first = 1;
    for (User *x = users_h; x; x = x->next) {
        if (!first) sb_add(&out, ","); first = 0;
        sb_add(&out, "{\"id\":%d,\"acct\":\"%s\",\"balance\":%.2f,\"frozen\":%s,\"locked\":%s,\"admin\":%s,\"name\":", x->id, x->acct, x->balance,
               x->frozen ? "true" : "false", x->locked ? "true" : "false", x->is_admin ? "true" : "false");
        sb_jstr(&out, x->name); sb_add(&out, ",\"email\":"); sb_jstr(&out, x->email); sb_add(&out, "}");
    }
    sb_add(&out, "]"); jend();
}
static void h_admin_txns(void) {
    NEED_ADMIN int cnt = 0; for (Txn *t = txns_h; t; t = t->next) cnt++;
    Txn **arr = malloc(sizeof(Txn *) * (cnt + 1)); int m = 0; int only = !strcmp(gp("flagged"), "1");
    for (Txn *t = txns_h; t; t = t->next) if (!only || t->flagged) arr[m++] = t;
    jstart(); sb_add(&out, ",\"items\":[");
    for (int i = m - 1, k = 0; i >= 0 && k < 150; i--, k++) {
        User *x = find_user_id(arr[i]->uid); if (k) sb_add(&out, ",");
        sb_add(&out, "{\"user\":"); sb_jstr(&out, x ? x->name : "?"); sb_add(&out, ",\"txn\":"); txn_json(arr[i]); sb_add(&out, "}");
    }
    sb_add(&out, "]"); jend(); free(arr);
}
static void h_admin_audit(void) {
    NEED_ADMIN jstart(); sb_add(&out, ",\"items\":["); int k = 0;
    for (Audit *a = audit_h; a && k < 150; a = a->next, k++) {                                   /* stack order = newest first */
        char tb[32]; fmt_time(a->ts, tb); User *x = find_user_id(a->uid);
        sb_add(&out, "%s{\"time\":\"%s\",\"action\":\"%s\",\"user\":", k ? "," : "", tb, a->action); sb_jstr(&out, x ? x->name : "-");
        sb_add(&out, ",\"detail\":"); sb_jstr(&out, a->detail); sb_add(&out, "}");
    }
    sb_add(&out, "]"); jend();
}
static void h_admin_freeze(void) {
    NEED_ADMIN User *x = find_user_id(atoi(gp("uid"))); if (!x) return jerr(404, "User not found");
    int on = !strcmp(gp("on"), "1"); x->frozen = on; if (!on) { x->locked = 0; x->fail_count = 0; }
    audit(u->id, on ? "ADMIN_FREEZE" : "ADMIN_UNFREEZE", x->email); notify(x->id, on ? "Your account was frozen by the bank." : "Your account was unfrozen by the bank.");
    jstart(); jend();
}
static void h_admin_stats(void) {
    NEED_ADMIN int nu = 0, nt = 0, nf = 0, fr = 0; double tb = 0;
    for (User *x = users_h; x; x = x->next) { nu++; tb += x->balance; if (x->frozen || x->locked) fr++; }
    for (Txn *t = txns_h; t; t = t->next) { nt++; if (t->flagged) nf++; }
    jstart(); kv_i("users", nu); kv_i("transactions", nt); kv_i("flagged", nf); kv_i("frozen", fr); kv_d("total_balance", tb); jend();
}

/* ---------- Data Structures & Graph Traversal (/api/ds_overview) ---------- */
static GNode *graph_find(GNode *g, int uid) {
    for (; g; g = g->next) if (g->uid == uid) return g;
    return NULL;
}
static void graph_add_edge(GNode *g, int from_uid, int to_uid, double amount) {
    GNode *src = graph_find(g, from_uid);
    if (!src || from_uid == to_uid) return;
    for (GEdge *e = src->adj; e; e = e->next) {
        if (e->to_uid == to_uid) { e->total_amount += amount; e->txn_count++; return; }
    }
    GEdge *e = calloc(1, sizeof *e);
    e->to_uid = to_uid; e->total_amount = amount; e->txn_count = 1;
    e->next = src->adj; src->adj = e;
}
static void h_ds_overview(void) {
    User *u = need_auth(); if (!u) return;
    int ll_total = 0, ll_user = 0, st_audit = 0, st_login = 0, q_sched = 0, q_notif = 0;
    for (Txn *t = txns_h; t; t = t->next) { ll_total++; if (t->uid == u->id) ll_user++; }
    for (Audit *a = audit_h; a; a = a->next) if (u->is_admin || a->uid == u->id) st_audit++;
    for (Login *l = login_h; l; l = l->next) if (u->is_admin || l->uid == u->id) st_login++;
    for (Sched *s = q_h; s; s = s->next) if (u->is_admin || s->uid == u->id) q_sched++;
    for (Notif *n = nq_h; n; n = n->next) if (u->is_admin || n->uid == u->id) q_notif++;

    /* Build account graph from Users + Txns (and Beneficiaries) */
    GNode *g_head = NULL, *g_tail = NULL; int g_nodes = 0, g_edges = 0;
    for (User *p = users_h; p; p = p->next) {
        GNode *gn = calloc(1, sizeof *gn);
        gn->uid = p->id; scpy(gn->acct, sizeof gn->acct, p->acct); scpy(gn->name, sizeof gn->name, p->name);
        if (g_tail) g_tail->next = gn; else g_head = gn;
        g_tail = gn; g_nodes++;
    }
    for (Txn *t = txns_h; t; t = t->next) {
        if (t->other_uid > 0 && t->uid != t->other_uid) {
            if (!strcmp(t->type, "transfer_out") || !strcmp(t->type, "transfer"))
                graph_add_edge(g_head, t->uid, t->other_uid, t->amount);
            else if (!strcmp(t->type, "transfer_in"))
                graph_add_edge(g_head, t->other_uid, t->uid, t->amount);
        }
    }
    for (GNode *gn = g_head; gn; gn = gn->next) for (GEdge *e = gn->adj; e; e = e->next) g_edges++;

    /* BFS & DFS from current user */
    int max_id = C.uid + 4;
    int *vis_bfs = calloc((size_t)max_id, sizeof(int));
    int *bfs_q = calloc((size_t)max_id, sizeof(int));
    int *bfs_ord = calloc((size_t)max_id, sizeof(int));
    int qf = 0, qr = 0, bfs_n = 0;
    if (u->id < max_id) { vis_bfs[u->id] = 1; bfs_q[qr++] = u->id; }
    while (qf < qr) {
        int cur = bfs_q[qf++];
        bfs_ord[bfs_n++] = cur;
        GNode *gn = graph_find(g_head, cur);
        if (gn) for (GEdge *e = gn->adj; e; e = e->next) {
            if (e->to_uid < max_id && !vis_bfs[e->to_uid]) {
                vis_bfs[e->to_uid] = 1; bfs_q[qr++] = e->to_uid;
            }
        }
    }

    int *vis_dfs = calloc((size_t)max_id, sizeof(int));
    int *dfs_st = calloc((size_t)max_id, sizeof(int));
    int *dfs_ord = calloc((size_t)max_id, sizeof(int));
    int top = 0, dfs_n = 0;
    if (u->id < max_id) dfs_st[top++] = u->id;
    while (top > 0) {
        int cur = dfs_st[--top];
        if (cur >= max_id || vis_dfs[cur]) continue;
        vis_dfs[cur] = 1; dfs_ord[dfs_n++] = cur;
        GNode *gn = graph_find(g_head, cur);
        if (gn) for (GEdge *e = gn->adj; e; e = e->next) {
            if (e->to_uid < max_id && !vis_dfs[e->to_uid]) dfs_st[top++] = e->to_uid;
        }
    }

    sb_add(&out, "{\"counts\":{\"linked_list_txns\":%d,\"user_txns\":%d,\"stack_audit\":%d,\"stack_logins\":%d,\"queue_sched\":%d,\"queue_notifs\":%d,\"graph_nodes\":%d,\"graph_edges\":%d},",
           ll_total, ll_user, st_audit, st_login, q_sched, q_notif, g_nodes, g_edges);

    /* Linked List sample (latest 15 for user) */
    sb_add(&out, "\"linked_list\":[");
    int first = 1, cnt = 0;
    for (Txn *t = txns_h; t && cnt < 20; t = t->next) {
        if (!u->is_admin && t->uid != u->id) continue;
        if (!first) sb_add(&out, ",");
        first = 0; cnt++;
        sb_add(&out, "{\"id\":%d,\"type\":\"%s\",\"amount\":%.2f,\"balance_after\":%.2f,\"ts\":%ld}",
               t->id, t->type, t->amount, t->balance_after, (long)t->ts);
    }

    /* Stack (LIFO) - Audit trail top 15 */
    sb_add(&out, "],\"stack\":[");
    first = 1; cnt = 0;
    for (Audit *a = audit_h; a && cnt < 15; a = a->next) {
        if (!u->is_admin && a->uid != u->id) continue;
        if (!first) sb_add(&out, ",");
        first = 0; cnt++;
        sb_add(&out, "{\"id\":%d,\"action\":\"%s\",\"ts\":%ld}", a->id, a->action, (long)a->ts);
    }

    /* Queue (FIFO) - Scheduled payments + Notifications */
    sb_add(&out, "],\"queue\":[");
    first = 1; cnt = 0;
    for (Sched *s = q_h; s && cnt < 15; s = s->next) {
        if (!u->is_admin && s->uid != u->id) continue;
        if (!first) sb_add(&out, ",");
        first = 0; cnt++;
        sb_add(&out, "{\"kind\":\"sched\",\"id\":%d,\"to\":\"%s\",\"amount\":%.2f,\"due\":%ld}",
               s->id, s->to, s->amount, (long)s->due);
    }
    for (Notif *n = nq_h; n && cnt < 15; n = n->next) {
        if (!u->is_admin && n->uid != u->id) continue;
        if (!first) sb_add(&out, ",");
        first = 0; cnt++;
        sb_add(&out, "{\"kind\":\"notif\",\"id\":%d,\"ts\":%ld}", n->id, (long)n->ts);
    }

    /* Graph nodes, edges, BFS, DFS */
    sb_add(&out, "],\"graph\":{\"nodes\":[");
    first = 1;
    for (GNode *gn = g_head; gn; gn = gn->next) {
        if (!first) sb_add(&out, ",");
        first = 0;
        sb_add(&out, "{\"uid\":%d,\"acct\":\"%s\",\"name\":\"%s\"}", gn->uid, gn->acct, gn->name);
    }
    sb_add(&out, "],\"edges\":[");
    first = 1;
    for (GNode *gn = g_head; gn; gn = gn->next) {
        for (GEdge *e = gn->adj; e; e = e->next) {
            if (!first) sb_add(&out, ",");
            first = 0;
            sb_add(&out, "{\"from\":%d,\"to\":%d,\"amount\":%.2f,\"count\":%d}",
                   gn->uid, e->to_uid, e->total_amount, e->txn_count);
        }
    }
    sb_add(&out, "],\"bfs\":[");
    for (int i = 0; i < bfs_n; i++) sb_add(&out, "%s%d", i ? "," : "", bfs_ord[i]);
    sb_add(&out, "],\"dfs\":[");
    for (int i = 0; i < dfs_n; i++) sb_add(&out, "%s%d", i ? "," : "", dfs_ord[i]);
    sb_add(&out, "]}}");

    free(vis_bfs); free(bfs_q); free(bfs_ord);
    free(vis_dfs); free(dfs_st); free(dfs_ord);
    while (g_head) {
        GNode *nx = g_head->next;
        while (g_head->adj) { GEdge *ex = g_head->adj->next; free(g_head->adj); g_head->adj = ex; }
        free(g_head); g_head = nx;
    }
}

/* ---------- persistence ---------- */
static void save_all(void) {
    FILE *f = fopen(DATA_FILE, "wb"); if (!f) return;
    fwrite(&C, sizeof C, 1, f);
    SAVE_LIST(f, User, users_h); SAVE_LIST(f, Txn, txns_h); SAVE_LIST(f, Budget, bud_h); SAVE_LIST(f, Goal, goal_h);
    SAVE_LIST(f, Benef, ben_h); SAVE_LIST(f, Slip, slip_h); SAVE_LIST(f, Sched, q_h); SAVE_LIST(f, Notif, nq_h);
    SAVE_LIST(f, Audit, audit_h); SAVE_LIST(f, Login, login_h);
    fclose(f);
}
static int load_all(void) {
    FILE *f = fopen(DATA_FILE, "rb"); if (!f) return 0;
    if (fread(&C, sizeof C, 1, f) != 1) { fclose(f); return 0; }
    LOAD_LIST(f, User, users_h, users_t); LOAD_LIST(f, Txn, txns_h, txns_t); LOAD_LIST(f, Budget, bud_h, bud_t);
    LOAD_LIST(f, Goal, goal_h, goal_t); LOAD_LIST(f, Benef, ben_h, ben_t); LOAD_LIST(f, Slip, slip_h, slip_t);
    LOAD_LIST(f, Sched, q_h, q_t); LOAD_LIST(f, Notif, nq_h, nq_t); LOAD_LIST(f, Audit, audit_h, audit_t); LOAD_LIST(f, Login, login_h, login_t);
    fclose(f); return users_h != NULL;
}
static User *make_user(const char *name, const char *email, const char *pw, const char *pin, int admin) {
    User *u = calloc(1, sizeof *u); u->id = C.uid++; scpy(u->name, sizeof u->name, name); scpy(u->email, sizeof u->email, email);
    rand_hex(u->salt, 12); hash_pw(u, pw, u->pass_hash); hash_pin(u->salt, pin, u->pin_hash);
    snprintf(u->acct, sizeof u->acct, "5010%08d", u->id); u->daily_limit = DEFAULT_DAILY_LIMIT; u->is_admin = admin; u->created = time(NULL);
    if (users_t) users_t->next = u; else users_h = u; users_t = u; return u;
}
static void seed(void) {
    make_user("Bank Admin", "admin@bank.com", "admin123", "1234", 1);
    User *d = make_user("Rahul Demo", "demo@bank.com", "demo123", "1234", 0);
    User *f = make_user("Priya Friend", "friend@bank.com", "friend123", "1234", 0);
    time_t now = time(NULL);
    static const struct { const char *t; double a; const char *desc; int day; } T[] = {
        {"DEPOSIT",60000,"Salary credited",0},{"WITHDRAW",15000,"House rent",1},{"WITHDRAW",450,"Swiggy order",2},
        {"WITHDRAW",1200,"Amazon shopping",3},{"WITHDRAW",320,"Uber ride",4},{"WITHDRAW",649,"Netflix subscription",5},
        {"WITHDRAW",2300,"Electricity bill",6},{"WITHDRAW",780,"Zomato dinner",7},{"WITHDRAW",5000,"Flight booking IRCTC",8},{"DEPOSIT",2500,"Freelance payment",9}};
    for (int m = 5; m >= 0; m--) for (int i = 0; i < 10; i++) {
        double a = T[i].a; if (i > 0 && i != 1 && i != 9) a *= 1.0 + ((m * 7 + i * 3) % 5) * 0.06;
        a = floor(a + 0.5);
        add_txn(d, T[i].t, a, T[i].desc, 0, now - (time_t)(m * 30 + 11) * 86400 + (time_t)T[i].day * 86400);
    }
    add_txn(f, "DEPOSIT", 20000, "Opening deposit", 0, now - 20 * 86400);
    Budget *b = calloc(1, sizeof *b); b->id = C.bid++; b->uid = d->id; scpy(b->cat, 16, "Food"); b->limit = 3000; bud_h = bud_t = b;
    Budget *b2 = calloc(1, sizeof *b2); b2->id = C.bid++; b2->uid = d->id; scpy(b2->cat, 16, "Shopping"); b2->limit = 4000; bud_t->next = b2; bud_t = b2;
    Goal *g = calloc(1, sizeof *g); g->id = C.gid++; g->uid = d->id; scpy(g->name, 40, "Laptop"); g->target = 50000; g->saved = 8000; g->months = 6; goal_h = goal_t = g;
    Benef *bn = calloc(1, sizeof *bn); bn->id = C.fid++; bn->uid = d->id; scpy(bn->acct, 16, f->acct); scpy(bn->nick, 32, "Priya"); bn->created = now - 86400; ben_h = ben_t = bn;
    notify(d->id, "Welcome to MY BANK demo!"); audit(d->id, "SEED", "demo data loaded");
    printf("Seeded demo data.\n  admin@bank.com / admin123 (PIN 1234)\n  demo@bank.com / demo123 (PIN 1234)\n  friend@bank.com / friend123 (PIN 1234)\n");
}

/* ---------- HTTP server ---------- */
typedef struct { const char *path; void (*fn)(void); } Route;
static Route routes[] = {
    {"/api/ping", h_ping}, {"/api/register", h_register}, {"/api/login", h_login}, {"/api/verify_otp", h_verify_otp}, {"/api/logout", h_logout},
    {"/api/dashboard", h_dashboard}, {"/api/deposit", h_deposit}, {"/api/withdraw", h_withdraw}, {"/api/transfer", h_transfer},
    {"/api/history", h_history}, {"/api/statement", h_statement}, {"/api/balance", h_balance}, {"/api/slips", h_slips}, {"/api/verify_slip", h_verify_slip},
    {"/api/analytics", h_analytics}, {"/api/budget_set", h_budget_set}, {"/api/budgets", h_budgets},
    {"/api/goal_add", h_goal_add}, {"/api/goals", h_goals}, {"/api/goal_fund", h_goal_fund},
    {"/api/benef_add", h_benef_add}, {"/api/benefs", h_benefs}, {"/api/benef_del", h_benef_del},
    {"/api/sched_add", h_sched_add}, {"/api/scheds", h_scheds}, {"/api/sched_cancel", h_sched_cancel},
    {"/api/notifs", h_notifs}, {"/api/notifs_clear", h_notifs_clear},
    {"/api/set_limit", h_set_limit}, {"/api/change_pin", h_change_pin}, {"/api/freeze", h_freeze}, {"/api/logins", h_logins},
    {"/api/admin/users", h_admin_users}, {"/api/admin/txns", h_admin_txns}, {"/api/admin/audit", h_admin_audit},
    {"/api/admin/freeze", h_admin_freeze}, {"/api/admin/stats", h_admin_stats},
    {"/api/ds_overview", h_ds_overview}};

static void send_all(int c, const char *b, size_t n) { while (n) { ssize_t w = send(c, b, n, 0); if (w <= 0) return; b += w; n -= w; } }
static void handle(int c) {
    static char buf[32768]; int n = 0, hend = -1; long clen = 0;
    while (n < (int)sizeof buf - 1) {
        ssize_t r = recv(c, buf + n, sizeof buf - 1 - n, 0); if (r <= 0) break; n += r; buf[n] = 0;
        char *he = strstr(buf, "\r\n\r\n");
        if (he) {
            hend = (int)(he - buf) + 4; clen = 0;
            for (char *l = strstr(buf, "\r\n"); l && l < he; l = strstr(l + 2, "\r\n"))
                if (!strncasecmp(l + 2, "content-length:", 15)) clen = atol(l + 17);
            if (n >= hend + clen) break;
        }
    }
    if (hend < 0) return;
    hdr_auth[0] = hdr_ua[0] = 0;
    for (char *l = strstr(buf, "\r\n"); l && l + 2 < buf + hend - 2; l = strstr(l + 2, "\r\n")) {
        if (!strncasecmp(l + 2, "authorization:", 14)) { sscanf(l + 16, " %79[^\r]", hdr_auth); }
        if (!strncasecmp(l + 2, "user-agent:", 11)) { sscanf(l + 13, " %63[^\r]", hdr_ua); }
    }
    char method[8], target[512]; if (sscanf(buf, "%7s %511s", method, target) != 2) return;
    NP = 0; char *qs = strchr(target, '?'); if (qs) { *qs++ = 0; parse_kv(qs); }
    if (hend < n && !strcasecmp(method, "POST")) parse_kv(buf + hend);
    http_status = 200; out_ctype = "application/json"; out_extra[0] = 0; sb_reset(&out);
    if (!strcasecmp(method, "OPTIONS")) http_status = 204;
    else {
        process_scheduled();
        int found = 0;
        if (!strcasecmp(method, "GET") && (!strcmp(target, "/") || !strcmp(target, "/index.html"))) {
            FILE *wf = fopen("../web/index.html", "rb");
            if (wf) {
                char fbuf[4096]; size_t fr;
                out_ctype = "text/html; charset=utf-8";
                while ((fr = fread(fbuf, 1, sizeof fbuf, wf)) > 0) sb_addn(&out, fbuf, fr);
                fclose(wf);
                found = 1;
            }
        }
        if (!found) for (size_t i = 0; i < sizeof routes / sizeof routes[0]; i++) if (!strcmp(routes[i].path, target)) { routes[i].fn(); found = 1; break; }
        if (!found) jerr(404, "Unknown endpoint");
        if (!strcasecmp(method, "POST") && http_status == 200) save_all();
    }
    char head[512];
    int hl = snprintf(head, sizeof head, "HTTP/1.1 %d OK\r\nContent-Type: %s\r\nAccess-Control-Allow-Origin: *\r\nAccess-Control-Allow-Headers: *\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS\r\n%sContent-Length: %zu\r\nConnection: close\r\n\r\n",
                      http_status, out_ctype, out_extra, out.n);
    send_all(c, head, hl); send_all(c, out.d, out.n);
}
int main(int argc, char **argv) {
    int port = argc > 1 ? atoi(argv[1]) : 8080;
    signal(SIGPIPE, SIG_IGN); srand((unsigned)time(NULL) ^ getpid()); sb_init(&out);
    C = (Counters){1, 1, 1, 1, 1, 1, 1, 1, 1};
    if (!load_all()) { C = (Counters){1, 1, 1, 1, 1, 1, 1, 1, 1}; seed(); save_all(); }
    int s = socket(AF_INET, SOCK_STREAM, 0), one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_addr.s_addr = INADDR_ANY; a.sin_port = htons(port);
    if (bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 16) < 0) { perror("bind/listen"); return 1; }
    printf("MY BANK server running on http://localhost:%d\n", port);
    for (;;) {
        struct sockaddr_in ca; socklen_t cl = sizeof ca; int c = accept(s, (struct sockaddr *)&ca, &cl); if (c < 0) continue;
        struct timeval tv = {5, 0}; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        inet_ntop(AF_INET, &ca.sin_addr, client_ip, sizeof client_ip);
        handle(c); close(c);
    }
}
