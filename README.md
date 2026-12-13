# openkal-freebsd

An implementation of [openkal](https://github.com/openkal-org/openkal) for FreeBSD, written on the
kernel's own system-call interface. FreeBSD's kernel interface is stable: a program built for
FreeBSD 14 runs on every later 14.x and, through `COMPAT_FREEBSD14`, on 15.

```toml
[dependencies]
openkal = "^0.27.1"

[target.'cfg(os = "freebsd")'.dependencies]
openkal-freebsd = "^0.3.1"
```

| | |
|---|---|
| Release | 0.3.1, for openkal 0.27.1 |
| Interfaces | fourteen, the same in the manifest's `provides-interfaces`, `kal_interfaces()` and the exported names; `openkal.event` over a kqueue (no connection, so neither connection shape) |
| Architectures | `amd64`, `arm64` |
| Dependencies | none: `src/sys.h` states FreeBSD 14's call numbers, flags and layouts, each size asserted |

## Two arrangements

- **Hosted**, above FreeBSD's C library (`x86_64-freebsd`, `aarch64-freebsd`, built on Linux with
  the base-system sysroots and run in a FreeBSD virtual machine).
- **Standalone**, beneath openkal-musl (`*-freebsd-musl`): every source compiles from openkal's
  headers alone, `-ffreestanding`, and the objects carry the brand (`tools/check-standalone.sh`).

## Build and test

```bash
mcpp build --target x86_64-freebsd
git clone https://github.com/openkal-org/openkal .spec
bash .spec/tools/run-conformance.sh openkal-freebsd . full,optional,event
```

The suite runs inside a FreeBSD machine: `tools/defer-runner` packs it for CI's VM, and
`tools/vm-runner` runs a program in a local image (`OKF_VM_IMAGE`) for development.

## Documentation

- [Design notes](docs/design.md): what it is, the two arrangements and their runner declaration,
  how it is examined.
- [Changes](docs/changes.md): what each release added, changed or fixed.
- The specification: [openkal](https://github.com/openkal-org/openkal).

## License

Apache-2.0.
