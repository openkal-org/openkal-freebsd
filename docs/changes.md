# openkal-freebsd: what each version changed

Newest first, as the README kept them before it was shortened; the README states the current release.

## What 0.3.1 adds (openkal 0.27.1)

**`openkal.event`** (`src/event.cpp`): many sources in one wait, over a kqueue, as openkal-macos
does it: the submitted operation is performed inside the caller's own `kal_event_wait` once its
filter reports, a regular file's at submission, and a program's end is its process filter
(`NOTE_EXIT`). Pipes, files, terminals and a program's end are stated; this implementation has no
connection, so neither shape is. Releasing a source (`kal_close`) completes what is submitted upon it
with `kal_err_closed`.

## What 0.3.0 changes (openkal 0.27)

openkal 0.27 converges the surface (its `docs/model.md` is the model, `docs/migration/0.27.md` the
names), and this implementation follows it: what it provided behaves as before under the new names, and what is
new is stated here. `src/general.cpp` holds the
general operations: `kal_close` and `kal_stream_of` dispatch on a handle's kind, `kal_props` on an
interface's position, to the unit that implements each. What 0.26.3 added to `openkal.process` and this
implementation does not claim --- the terminal's foreground --- is refused with `kal_err_not_supported`. A file with no name (`KAL_OPEN_ANONYMOUS`) is the kernel's anonymous shared memory object
(`SHM_ANON`), which no name reaches.

## What 0.2 changes (openkal 0.26)

**A start is bounded by the kernel alone** (clause 7.6). This implementation
kept no bound of its own: both vectors of a start are allocated at their
measured size, and a started program reads the vectors the kernel gave it where
they lie. What changes is the report of the kernel's refusal. A start whose
arguments and environment exceed what the kernel admits (`ARG_MAX`,
`kern.argmax`) is answered `E2BIG` by `fexecve`, and that is now
`kal_err_no_space`, where it was `kal_err_io`. The specification's suite starts
a copy with 2,000 arguments, with 2,000 variables and with one argument of
1 MiB, and holds where each reaches the copy or is refused with
`kal_err_no_space`. Measured in CI on FreeBSD 15.1 (amd64 and arm64, hosted):
the three hold, and the suite reports 326 observations held, none failed, and
13 not observed.

**Observable units are not claimed, as before** (clause 7.18).
`kal_process_props` does not state `KAL_PROCESS_PROP_JOB_OBSERVE`, and
`kal_process_job_create` answers `kal_err_not_supported`; openkal 0.26 requires
the two to agree, and they did.

The manifest declares `openkal = "^0.26.0"`.

## What 0.1.2 changes

**The runner is dirun.** `tools/vm-runner` boots the machine by dirun, the one
program that runs a command inside a booted disk image, with the image's profile
(`dirun.toml` beside the image, as the package `freebsd-disk-image` installs it,
else `tools/freebsd.toml`); `tools/vm-run.py`, a second implementation of the same
conversation, is removed. What it did is dirun's: the overlay, the program
delivered on a read-only FAT disk and run from its copy, `OPENKAL_*` and `KAL_*`
passed, and a test runner's events read back from the machine.

**The specification by its minor version.** The manifest declares `openkal =
"^0.25.0"`: an implementation written against a patch release conforms to every
later patch of that minor version (openkal clause 8), and a consumer that names
openkal 0.25.1 resolves with it.
