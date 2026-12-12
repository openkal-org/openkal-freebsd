# Changelog

## 0.3.1

- openkal 0.27.1: `openkal.event` over a kqueue (`src/event.cpp`) --- pipes, files, terminals and a
  program's end; the submitted operation is performed inside the caller's own wait.

## 0.3.0

- openkal 0.27: `kal_close`, `kal_stream_of` and `kal_props` (`src/general.cpp`) dispatch on a
  handle's kind and an interface's position; a pipe is `kal_process_pipe`, its ends released as
  owned streams. What the implementation provided behaves as before under the new names.
- A file with no name (`KAL_OPEN_ANONYMOUS`, clause 7.23): the kernel's anonymous shared memory
  object (`SHM_ANON`).
- The terminal's foreground and a start without a controlling terminal, which this
  implementation does not claim, are refused with `kal_err_not_supported`.
- The repository is github.com/openkal-org/openkal-freebsd; the standalone arrangement takes the
  specification, the C library and the C++ run-time from openkal-org.

## 0.2.0

- A start the kernel refuses for the size of its arguments and environment (`E2BIG`) is
  `kal_err_no_space`, where it was `kal_err_io` (openkal 0.26, clause 7.6). No bound of this
  implementation's own existed upon either vector.
- The specification is declared as `^0.26.0`. Observable units remain unclaimed, and
  `kal_process_job_create` answers `kal_err_not_supported` (clause 7.18).

## 0.1.2

- `tools/vm-runner` runs the program by dirun with the image's profile (beside the image, as
  `freebsd-disk-image` installs it, else `tools/freebsd.toml`); `tools/vm-run.py` is removed.
- The specification is declared as `^0.25.0` (openkal clause 8): a consumer that names a
  later patch release resolves with this implementation.

## 0.1.1

- `tools/vm-run.py` boots each run from a temporary overlay of the image
  (qemu-img), so the image is never written to and two runs at once do not
  meet; the overlay is discarded when the machine is shut down. The image is
  `--image` or `OKF_VM_IMAGE`, and KVM is used where the host has it.
- `tools/vm-runner` is a stable entry a runner declaration can name:
  `[target.x86_64-freebsd] runner = [".../tools/vm-runner", "{}"]` (README,
  "The runner declaration").

## 0.1.0

- openkal for FreeBSD, on the kernel's system-call interface: fourteen
  interfaces of openkal 0.25, hosted and standalone.
