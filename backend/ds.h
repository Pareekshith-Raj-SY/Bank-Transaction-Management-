/* ds.h - record types and the three data-structure primitives used by the bank.
 *
 *  LINKED LIST : users, transactions, sessions, budgets, goals, beneficiaries, slips
 *  QUEUE (FIFO): scheduled payments, notifications          (ENQUEUE / DEQUEUE)
 *  STACK (LIFO): audit trail, login activity, "last 5 txns" (PUSH / POP)
 */
#ifndef DS_H
#define DS_H
#include <time.h>

typedef struct User {
    int id; char name[48], email[64], salt[20], pass_hash[65], pin_hash[65], acct[16];
    double balance, daily_limit;
    int is_admin, frozen, locked, fail_count;
    char otp[8]; time_t otp_exp, created;
    struct User *next;
} User;
typedef struct Txn {
    int id, uid; char type[14]; double amount, balance_after;
    char desc[80], cat[16]; int other_uid, flagged; char flag_reason[40]; time_t ts;
    struct Txn *next;
} Txn;
typedef struct Session { char token[33]; int uid; time_t last; struct Session *next; } Session;
typedef struct Budget  { int id, uid; char cat[16]; double limit; struct Budget *next; } Budget;
typedef struct Goal    { int id, uid; char name[40]; double target, saved; int months; struct Goal *next; } Goal;
typedef struct Benef   { int id, uid; char acct[16], nick[32]; time_t created; struct Benef *next; } Benef;
typedef struct Slip    { int id, uid; char ref[28]; double balance; time_t ts; struct Slip *next; } Slip;
/* queue nodes */
typedef struct Sched   { int id, uid; char to[16]; double amount; char desc[60]; time_t due; int repeat_mins; struct Sched *next; } Sched;
typedef struct Notif   { int id, uid; char msg[140]; time_t ts; struct Notif *next; } Notif;
/* stack nodes */
typedef struct Audit   { int id, uid; char action[32], detail[100]; time_t ts; struct Audit *next; } Audit;
typedef struct Login   { int uid; char ip[20], device[64]; int ok; time_t ts; struct Login *next; } Login;
typedef struct TNode   { Txn *t; struct TNode *next; } TNode;
/* graph (adjacency list) for account connections & traversal */
typedef struct GEdge   { int to_uid; double total_amount; int txn_count; struct GEdge *next; } GEdge;
typedef struct GNode   { int uid; char acct[16], name[48]; GEdge *adj; struct GNode *next; } GNode;
typedef struct Counters { int uid, tid, bid, gid, fid, sid, qid, nid, aid; } Counters;

/* ---- Queue (FIFO) : insert at tail, remove from head ---- */
#define ENQUEUE(h,t,n) do { (n)->next=NULL; if(t) (t)->next=(n); else (h)=(n); (t)=(n); } while(0)
#define DEQUEUE(h,t,out) do { (out)=(h); if(h){ (h)=(h)->next; if(!(h)) (t)=NULL; (out)->next=NULL; } } while(0)
/* ---- Stack (LIFO) : push and pop at head ---- */
#define PUSH(top,n) do { (n)->next=(top); (top)=(n); } while(0)
#define POP(top,out) do { (out)=(top); if(top) (top)=(top)->next; } while(0)
/* ---- Persistence helpers: dump / reload a whole list ---- */
#define SAVE_LIST(f,T,head) do { int n_=0; for(T*p_=(head);p_;p_=p_->next) n_++; fwrite(&n_,sizeof n_,1,f); \
    for(T*p_=(head);p_;p_=p_->next) fwrite(p_,sizeof(T),1,f); } while(0)
#define LOAD_LIST(f,T,head,tail) do { int n_=0; if(fread(&n_,sizeof n_,1,f)!=1) break; \
    for(int i_=0;i_<n_;i_++){ T*p_=malloc(sizeof(T)); if(fread(p_,sizeof(T),1,f)!=1){free(p_);break;} \
    p_->next=NULL; if(tail)(tail)->next=p_; else (head)=p_; (tail)=p_; } } while(0)
#endif
