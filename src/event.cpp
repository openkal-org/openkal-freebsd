// openkal.event upon kqueue(2) (openkal 0.27.1, clause 7.24), as openkal-macos implements it: the
// two kernels share the queue and differ in its numbers and its structure.
//
// A COMPLETION QUEUE OVER A READINESS ONE, WITH NOTHING WATCHING BETWEEN TWO WAITS. A kqueue
// reports that a descriptor would transfer without blocking, and that a program ended; the
// operation the caller submitted --- the read into its buffer, the receive, the accept, the wait
// for a program --- is performed inside the caller's own kal_event_wait once it is reported,
// which is the call the caller would have made then (clause 6.3). The queue keeps the submitted
// operations and their filters in the kqueue, and no context of its own. A post rings the
// queue's own user filter.
//
// WHAT IS PERFORMED NEVER BLOCKS. A read after readiness returns what is there. A write moves at
// most the room the filter reported (its `data') at each report and keeps its place, so it
// completes once with the whole buffer or with the condition that stopped it, as kal_stream_write
// does (clauses 7.4, 7.24). A regular file's filter reports only what lies before its end, so a read at
// the end would never be reported: a regular file's operation is performed at submission, which a
// disk transfer is in every environment.
//
// A PROGRAM'S END IS ITS PROCESS FILTER (NOTE_EXIT). The wait performed after the report collects
// a program that has ended, so it does not block; a program already collected is refused by the
// kernel (ESRCH) and is performed at submission, where its recorded end is answered
// (process.cpp).
//
// RELEASING A SOURCE CANCELS WHAT IS SUBMITTED UPON IT (clause 7.24): kal_close calls
// `okf::event_forget' with the descriptor before closing it, which removes it from every queue
// and completes its operations with kal_err_closed.
#include "common.h"
#include <openkal/event.h>

namespace okf { int process_pid(kal_process h); }

namespace {

constexpr unsigned kMagic = 0x6b65766eu;   // "kevn"

// This kernel's queue: its calls (the kevent of FreeBSD 12, whose `data' is 64 bits) and `struct
// kevent' as a 64-bit program sees it.
constexpr okf::word nr_kqueue = 362, nr_kevent = 560;
constexpr short filt_read = -1, filt_write = -2, filt_proc = -5, filt_user = -11;
constexpr unsigned short ev_add = 0x0001, ev_delete = 0x0002, ev_clear = 0x0020, ev_error = 0x4000;
constexpr okf::u32 note_trigger = 0x01000000u, note_exit = 0x80000000u;

struct kevent_t {
    kal_uintptr       ident;
    short          filter;
    unsigned short flags;
    okf::u32        fflags;
    okf::word       data;
    void*          udata;
    okf::u64       ext[4];
};
static_assert(sizeof(kevent_t) == 64, "struct kevent");

// FreeBSD writes a pipe of PIPE_MINDIRECT bytes or more directly into its reader (sys_pipe.c): a
// write performed here stays below it.
constexpr kal_uintptr kDirectBelow = 4096;

enum class op_kind : unsigned { read, write, recv, accept, exit };

struct op {
    bool          used = false;
    op_kind       kind = op_kind::read;
    kal_u64       tag = 0;
    int           ident = -1;     // the descriptor; the program's number for an end
    kal_uintptr   word = 0;       // the handle as the caller gave it
    void*         buf = nullptr;
    kal_uintptr   len = 0;
    kal_uintptr   moved = 0;      // a write's progress: what earlier reports moved
    kal_message*  msg = nullptr;
};

struct done { kal_u64 tag; kal_intptr result; kal_uintptr word, count; };

struct queue {
    unsigned     magic = kMagic;
    int          kq = -1;
    int          lock = 0;
    int          waiting = 0;
    op*          ops = nullptr;
    kal_uintptr  ops_cap = 0;
    done*        ready = nullptr;
    kal_uintptr  ready_n = 0, ready_cap = 0;
    queue*       next = nullptr;
};

// THE LOCKS ARE HELD FOR A FEW WORDS' WORK, NEVER ACROSS A WAIT: a spin is what they need.
void spin_lock(int& l) { while (__atomic_exchange_n(&l, 1, __ATOMIC_ACQUIRE)) {} }
void spin_unlock(int& l) { __atomic_store_n(&l, 0, __ATOMIC_RELEASE); }

// Every live queue, for a release of a source to find its operations.
int    g_lock = 0;
queue* g_queues = nullptr;

queue* of(kal_event q) {
    auto* p = reinterpret_cast<queue*>(q.h);
    return p && p->magic == kMagic ? p : nullptr;
}

template <class T>
bool grow(T*& a, kal_uintptr& cap, kal_uintptr want) {
    if (want <= cap) return true;
    kal_uintptr n = cap ? cap * 2 : 16;
    while (n < want) n *= 2;
    auto* b = static_cast<T*>(kal_alloc(n * sizeof(T), alignof(T)));
    if (!b) return false;
    for (kal_uintptr i = 0; i < n; ++i) b[i] = T{};
    for (kal_uintptr i = 0; i < cap; ++i) b[i] = a[i];
    if (a) kal_free(a, cap * sizeof(T), alignof(T));
    a = b;
    cap = n;
    return true;
}

short filter_of(op_kind k) {
    return k == op_kind::write ? filt_write : k == op_kind::exit ? filt_proc : filt_read;
}

okf::word change(int kq, kal_uintptr ident, short filter, unsigned short flags, okf::u32 fflags = 0) {
    kevent_t c{ ident, filter, flags, fflags, 0, nullptr, {} };
    return okf::sys(nr_kevent, kq, reinterpret_cast<okf::word>(&c), 1, 0, 0, 0);
}

void ring(queue* q) { change(q->kq, 0, filt_user, 0, note_trigger); }

// A completion handed back at the next wait; the caller holds the lock. False without room.
bool finish(queue* q, kal_u64 tag, kal_intptr result, kal_uintptr word = 0, kal_uintptr count = 0) {
    if (!grow(q->ready, q->ready_cap, q->ready_n + 1)) return false;
    q->ready[q->ready_n++] = done{ tag, result, word, count };
    return true;
}

// The slot leaves the kqueue: one filter per (descriptor, direction) and per program, so the
// filter is this operation's alone. A program's filter has gone with its report.
void drop(queue* q, op& o) {
    o.used = false;
    change(q->kq, static_cast<kal_uintptr>(o.ident), filter_of(o.kind), ev_delete);
}

bool regular(int fd) {
    okf::kstat st{};
    return !okf::failed(okf::fstat(fd, &st)) && okf::S_ISREG(st.st_mode);
}

// THE OPERATION, PERFORMED NOW THAT ITS FILTER REPORTED (or at submission, above). `room' is what
// a write's filter reported, ~0 where nothing bounds it. Completes it and releases its slot; the
// caller holds the lock.
void perform(queue* q, op& o, kal_uintptr room) {
    kal_intptr result = 0;
    kal_uintptr word = 0, count = 0;
    switch (o.kind) {
        case op_kind::read: {
            okf::word r;
            do r = okf::sys(okf::SYS_read, o.ident, reinterpret_cast<okf::word>(o.buf), static_cast<okf::word>(o.len));
            while (r == -okf::EINTR);
            result = okf::failed(r) ? okf::nfail(r) : static_cast<kal_intptr>(r);
            break;
        }
        case op_kind::write: {
            // The room reported now, in writes below PIPE_MINDIRECT (a blocking write of that much
            // to a pipe is a direct write, which waits for the reader to take it -- and the reader
            // may be this thread, in this queue); the rest at the next report (clause 7.4: the whole
            // buffer, or the condition that prevented it). A file, unbounded, is written whole.
            okf::word r = 0;
            kal_uintptr left = room;
            while (o.moved < o.len && left > 0) {
                const kal_uintptr want = o.len - o.moved;
                kal_uintptr n = want < left ? want : left;
                if (n > kDirectBelow) n = kDirectBelow;
                do r = okf::sys(okf::SYS_write, o.ident, reinterpret_cast<okf::word>(static_cast<const char*>(o.buf) + o.moved),
                                static_cast<okf::word>(n));
                while (r == -okf::EINTR);
                if (okf::failed(r)) break;
                o.moved += static_cast<kal_uintptr>(r);
                if (left != ~kal_uintptr{0}) left -= static_cast<kal_uintptr>(r) < left ? static_cast<kal_uintptr>(r) : left;
            }
            if (r == -okf::EAGAIN) return;            // full again: waits on with its place kept
            if (!okf::failed(r) && o.moved < o.len) return;   // the rest at the next report
            result = okf::failed(r) ? okf::nfail(r) : static_cast<kal_intptr>(o.len);
            break;
        }
        case op_kind::recv:
        case op_kind::accept:
            result = -kal_err_not_supported;   // never submitted here (below)
            break;
        case op_kind::exit: {
            int status = 0, terminated = 0;
            const int e = kal_process_wait(kal_process{ o.word }, &status, &terminated);
            result = e == kal_ok ? 0 : -e;
            word = static_cast<kal_uintptr>(status);
            count = static_cast<kal_uintptr>(terminated);
            break;
        }
    }
    const kal_u64 tag = o.tag;
    drop(q, o);
    finish(q, tag, result, word, count);
}

// One more operation. kal_err_again where one already waits upon the same source in the same
// direction.
int submit(kal_event qh, op o) {
    queue* q = of(qh);
    if (!q || o.ident < 0) return kal_err_invalid;
    spin_lock(q->lock);
    for (kal_uintptr i = 0; i < q->ops_cap; ++i) {
        const op& p = q->ops[i];
        if (p.used && p.ident == o.ident && filter_of(p.kind) == filter_of(o.kind)) {
            spin_unlock(q->lock);
            return kal_err_again;
        }
    }
    kal_uintptr slot = q->ops_cap;
    for (kal_uintptr i = 0; i < q->ops_cap; ++i)
        if (!q->ops[i].used) { slot = i; break; }
    if (slot == q->ops_cap && !grow(q->ops, q->ops_cap, q->ops_cap + 1)) {
        spin_unlock(q->lock);
        return kal_err_no_memory;
    }
    o.used = true;
    q->ops[slot] = o;
    // A regular file: its filter would not report the end. Performed now; its completion waits
    // for the next wait.
    if (o.kind != op_kind::exit && regular(o.ident)) {
        perform(q, q->ops[slot], ~kal_uintptr{0});
        spin_unlock(q->lock);
        ring(q);
        return kal_ok;
    }
    const okf::word r = change(q->kq, static_cast<kal_uintptr>(o.ident), filter_of(o.kind), ev_add,
                              o.kind == op_kind::exit ? note_exit : 0);
    if (r == -okf::ESRCH && o.kind == op_kind::exit) {
        // The program ended before its filter was added; its record is kept, so the wait is at once.
        perform(q, q->ops[slot], 0);
        spin_unlock(q->lock);
        ring(q);
        return kal_ok;
    }
    if (okf::failed(r)) {
        q->ops[slot].used = false;
        spin_unlock(q->lock);
        return okf::fail(r);
    }
    spin_unlock(q->lock);
    return kal_ok;
}

}  // namespace

namespace okf {

// Before a source is released: its operations, in every queue, complete with kal_err_closed.
// `fd' is the descriptor; for a program, `word' is its handle and `fd' is -1.
void event_forget(int fd, kal_uintptr process_word) {
    if (!__atomic_load_n(&g_queues, __ATOMIC_ACQUIRE)) return;   // no queue: every release pays one load
    spin_lock(g_lock);
    for (queue* q = g_queues; q; q = q->next) {
        spin_lock(q->lock);
        bool any = false;
        for (kal_uintptr i = 0; i < q->ops_cap; ++i) {
            op& o = q->ops[i];
            if (!o.used) continue;
            const bool match = process_word ? (o.kind == op_kind::exit && o.word == process_word)
                                            : (o.kind != op_kind::exit && o.ident == fd);
            if (!match) continue;
            const kal_u64 tag = o.tag;
            drop(q, o);
            finish(q, tag, -kal_err_closed);
            any = true;
        }
        spin_unlock(q->lock);
        if (any) ring(q);
    }
    spin_unlock(g_lock);
}

kal_uintptr event_props() {
    return KAL_EVENT_PROP_PIPE | KAL_EVENT_PROP_FILE | KAL_EVENT_PROP_TERMINAL | KAL_EVENT_PROP_EXIT;
}

void event_close(kal_event qh) {
    queue* q = of(qh);
    if (!q) return;
    spin_lock(g_lock);
    for (queue** p = &g_queues; *p; p = &(*p)->next)
        if (*p == q) { *p = q->next; break; }
    spin_unlock(g_lock);
    okf::sys(okf::SYS_close, q->kq);   // its filters go with it
    if (q->ops) kal_free(q->ops, q->ops_cap * sizeof(op), alignof(op));
    if (q->ready) kal_free(q->ready, q->ready_cap * sizeof(done), alignof(done));
    q->magic = 0;
    kal_free(q, sizeof(queue), alignof(queue));
}

}  // namespace okf

extern "C" {

int kal_event_open(kal_event* out) {
    if (!out) return kal_err_invalid;
    const okf::word kq = okf::sys(nr_kqueue);
    if (okf::failed(kq)) return okf::fail(kq);
    okf::fcntl(static_cast<int>(kq), okf::F_SETFD, okf::FD_CLOEXEC);
    if (okf::failed(change(static_cast<int>(kq), 0, filt_user, ev_add | ev_clear))) {
        okf::sys(okf::SYS_close, kq);
        return kal_err_not_supported;
    }
    void* mem = kal_alloc(sizeof(queue), alignof(queue));
    if (!mem) { okf::sys(okf::SYS_close, kq); return kal_err_no_memory; }
    auto* q = static_cast<queue*>(mem);
    *q = queue{};
    q->kq = static_cast<int>(kq);
    spin_lock(g_lock);
    q->next = g_queues;
    g_queues = q;
    spin_unlock(g_lock);
    out->h = reinterpret_cast<kal_uintptr>(q);
    return kal_ok;
}

int kal_event_read(kal_event q, kal_stream s, void* buf, kal_uintptr len, kal_u64 tag) {
    if (!buf && len) return kal_err_invalid;
    op o;
    o.kind = op_kind::read; o.tag = tag; o.ident = okf::unpack(s.h); o.word = s.h; o.buf = buf; o.len = len;
    return submit(q, o);
}

int kal_event_write(kal_event q, kal_stream s, const void* buf, kal_uintptr len, kal_u64 tag) {
    if (!buf && len) return kal_err_invalid;
    op o;
    o.kind = op_kind::write; o.tag = tag; o.ident = okf::unpack(s.h); o.word = s.h;
    o.buf = const_cast<void*>(buf); o.len = len;
    return submit(q, o);
}

// THIS IMPLEMENTATION HAS NO CONNECTION (openkal.conn is not provided), so there is nothing to
// receive upon or accept at: KAL_EVENT_PROP_CONN is not stated and both are refused.
int kal_event_recv(kal_event, kal_conn, kal_message*, kal_u64) { return kal_err_not_supported; }
int kal_event_accept(kal_event, kal_listener, kal_u64) { return kal_err_not_supported; }

int kal_event_exit(kal_event q, kal_process p, kal_u64 tag) {
    const int pid = okf::process_pid(p);
    if (pid < 0) return -pid;
    op o;
    o.kind = op_kind::exit; o.tag = tag; o.ident = pid; o.word = p.h;
    return submit(q, o);
}

int kal_event_post(kal_event qh, kal_u64 tag) {
    queue* q = of(qh);
    if (!q) return kal_err_invalid;
    spin_lock(q->lock);
    const bool ok = finish(q, tag, 0);
    spin_unlock(q->lock);
    if (!ok) return kal_err_no_memory;
    ring(q);
    return kal_ok;
}

int kal_event_cancel(kal_event qh, kal_u64 tag) {
    queue* q = of(qh);
    if (!q) return kal_err_invalid;
    spin_lock(q->lock);
    for (kal_uintptr i = 0; i < q->ops_cap; ++i) {
        op& o = q->ops[i];
        if (!o.used || o.tag != tag) continue;
        drop(q, o);
        finish(q, tag, -kal_err_closed);
        spin_unlock(q->lock);
        ring(q);
        return kal_ok;
    }
    spin_unlock(q->lock);
    return kal_err_not_found;
}

kal_intptr kal_event_wait(kal_event qh, kal_completion* out, kal_uintptr count, kal_u64 timeout_ns) {
    queue* q = of(qh);
    if (!q || (count && !out)) return -kal_err_invalid;
    for (kal_uintptr i = 0; i < count; ++i)
        if (out[i].size < sizeof(kal_completion)) return -kal_err_invalid;
    if (__atomic_exchange_n(&q->waiting, 1, __ATOMIC_ACQUIRE)) return -kal_err_again;
    const kal_u64 began = kal_time_monotonic();
    kal_intptr handed = 0;
    for (;;) {
        spin_lock(q->lock);
        if (q->ready_n) {
            const kal_uintptr n = q->ready_n < count ? q->ready_n : count;
            for (kal_uintptr i = 0; i < n; ++i) {
                out[i].tag = q->ready[i].tag;
                out[i].result = q->ready[i].result;
                out[i].word = q->ready[i].word;
                out[i].count = q->ready[i].count;
            }
            for (kal_uintptr i = n; i < q->ready_n; ++i) q->ready[i - n] = q->ready[i];
            q->ready_n -= n;
            handed = static_cast<kal_intptr>(n);
        }
        spin_unlock(q->lock);
        if (handed || count == 0) break;
        okf::ktimespec bound{ 0, 0 };
        okf::ktimespec* at = nullptr;
        if (timeout_ns != KAL_EVENT_FOREVER) {
            const kal_u64 spent = kal_time_monotonic() - began;
            if (spent >= timeout_ns && timeout_ns != 0) break;
            const kal_u64 left = timeout_ns == 0 ? 0 : timeout_ns - spent;
            bound.tv_sec = static_cast<okf::i64>(left / 1000000000ull);
            bound.tv_nsec = static_cast<long>(left % 1000000000ull);
            at = &bound;
        }
        kevent_t evs[16];
        okf::word r;
        do r = okf::sys(nr_kevent, q->kq, 0, 0, reinterpret_cast<okf::word>(evs), 16, reinterpret_cast<okf::word>(at));
        while (r == -okf::EINTR);
        if (okf::failed(r)) { __atomic_store_n(&q->waiting, 0, __ATOMIC_RELEASE); return okf::nfail(r); }
        for (okf::word i = 0; i < r; ++i) {
            const kevent_t& e = evs[i];
            if (e.filter == filt_user || (e.flags & ev_error)) continue;
            spin_lock(q->lock);
            for (kal_uintptr j = 0; j < q->ops_cap; ++j) {
                op& o = q->ops[j];
                if (!o.used || o.ident != static_cast<int>(e.ident) || filter_of(o.kind) != e.filter) continue;
                perform(q, o, e.filter == filt_write ? (e.data > 0 ? static_cast<kal_uintptr>(e.data) : 1) : ~kal_uintptr{0});
                break;
            }
            spin_unlock(q->lock);
        }
        if (r == 0 && timeout_ns == 0) break;
    }
    __atomic_store_n(&q->waiting, 0, __ATOMIC_RELEASE);
    return handed;
}

}  // extern "C"
