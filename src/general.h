// The operations of this implementation's units that openkal 0.27's general operations dispatch to
// (general.cpp): a release, a stream, an interface's properties. None begins with `kal_', so none is
// part of the surface (clause 9).
#pragma once
#include <openkal.h>

extern "C" {
void okf_fs_close_dir(kal_dir d);
void okf_fs_close_file(kal_file f);
kal_stream okf_fs_stream(kal_file f);
void okf_process_close(kal_process p);
void okf_job_close(kal_job j);
void okf_pipe_close(kal_stream s);
kal_uintptr okf_random_props(void);
kal_uintptr okf_time_props(void);
kal_uintptr okf_process_props(void);
kal_uintptr okf_task_props(void);
kal_uintptr okf_exec_props(void);
kal_uintptr okf_region_props(void);
}
