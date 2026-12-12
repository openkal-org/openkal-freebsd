// The operations every handle has, and every interface's properties (openkal 0.27): a handle's
// release and its stream dispatched on its kind, an interface's properties on its position, each to
// the unit that implements it. A kind or an interface this implementation does not have answers what
// nothing provided answers: no release, a stream every operation refuses, no property.
#include "general.h"
#include "common.h"
#include <openkal/event.h>

namespace okf {
// openkal.event (0.3.1): a source released completes what is submitted upon it, in every queue.
void event_forget(int fd, kal_uintptr process_word);
void event_close(kal_event q);
kal_uintptr event_props();
}

extern "C" {

void kal_close(kal_handle h) {
    // Before the descriptor goes: an operation a queue holds upon it completes with kal_err_closed
    // (clause 7.24), and the descriptor leaves the queue while it is still this one.
    switch (h.kind) {
        case KAL_KIND_STREAM_OWNED: case KAL_KIND_FILE:
            if (const int fd = okf::unpack(h.h); fd >= 0) okf::event_forget(fd, 0);
            break;
        case KAL_KIND_PROCESS: okf::event_forget(-1, h.h); break;
        default: break;
    }
    switch (h.kind) {
        case KAL_KIND_EVENT:        okf::event_close(kal_event{ h.h }); return;
        case KAL_KIND_DIR:          okf_fs_close_dir(kal_dir{ h.h }); return;
        case KAL_KIND_FILE:         okf_fs_close_file(kal_file{ h.h }); return;
        case KAL_KIND_PROCESS:      okf_process_close(kal_process{ h.h }); return;
        case KAL_KIND_JOB:          okf_job_close(kal_job{ h.h }); return;
        case KAL_KIND_STREAM_OWNED: okf_pipe_close(kal_stream{ h.h }); return;
        default: return;   // a borrowed stream, or a kind this implementation does not have
    }
}

kal_stream kal_stream_of(kal_handle h) {
    switch (h.kind) {
        case KAL_KIND_FILE:         return okf_fs_stream(kal_file{ h.h });
        case KAL_KIND_STREAM:
        case KAL_KIND_STREAM_OWNED: return kal_stream{ h.h };
        default:                    return kal_stream{ ~kal_uintptr{0} };   // every operation on it is invalid
    }
}

kal_uintptr kal_props(kal_u64 iface) {
    if (iface == KAL_IFACE_RANDOM)    return okf_random_props();
    if (iface == KAL_IFACE_TIME)      return okf_time_props();
    if (iface == KAL_IFACE_PROCESS)   return okf_process_props();
    if (iface == KAL_IFACE_TASK)      return okf_task_props();
    if (iface == KAL_IFACE_EXEC)      return okf_exec_props();
    if (iface == KAL_IFACE_REGION)    return okf_region_props();
    if (iface == KAL_IFACE_EVENT)     return okf::event_props();
    return 0;
}

// The terminal's foreground (openkal 0.26.3, clause 7.20) is not claimed here: KAL_PROCESS_PROP_FOREGROUND
// is clear, so a start never asks for it, and taking it back is refused.
int kal_process_job_foreground(kal_stream, const kal_job*) { return kal_err_not_supported; }

}  // extern "C"
