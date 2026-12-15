# A2EX 1.0 — HYPER executable package

**Status:** Experimental implementation. This document describes the package format and the HYPER loader/tooling currently present in ATL2S.

A2EX is a small container around an executable payload. In the current HYPER implementation, the payload is a little-endian, statically linked ELF64 executable for x86-64. A2EX is not currently a native machine-code format of its own, and the loader is not a general-purpose ELF runtime.

## Package layout

```text
+-------------------------------+
| 64-byte A2EX header           |
+-------------------------------+
| ELF64 payload                 |
| (payload_size bytes)          |
+-------------------------------+
```

The payload begins at byte offset 64 in the current version.

## Header

All multibyte values are little-endian. The packed header is 64 bytes.

| Offset | Size | Field | HYPER value / meaning |
|---:|---:|---|---|
| 0 | 4 | Magic | ASCII `A2EX` |
| 4 | 2 | Major version | 1 |
| 6 | 2 | Minor version | 0 |
| 8 | 4 | Header size | 64 |
| 12 | 2 | Architecture | 2 (`X86_64`) |
| 14 | 2 | ABI version | 1 |
| 16 | 4 | Flags | 0 in the current implementation |
| 20 | 8 | Payload offset | 64 |
| 28 | 8 | Payload size | Exact payload length in bytes |
| 36 | 4 | Payload CRC32C | CRC32C of the complete payload |
| 40 | 4 | Header CRC32C | CRC32C of all 64 header bytes with this field zeroed |
| 44 | 20 | Reserved | Must remain zero for this version |

The implementation's packed structure and constants are authoritative when investigating a particular revision. Do not change field order, widths, or checksum rules independently in the packer, inspector, and kernel loader.

## Supported HYPER payload

The current validator accepts a restricted executable:

- ELF class: ELF64.
- Byte order: little-endian.
- ELF type: `ET_EXEC`.
- Machine: `EM_X86_64`.
- A valid ELF header and complete program-header table.
- No `PT_DYNAMIC` segment.
- No `PT_INTERP` segment.

Build applications as freestanding, statically linked programs with their own entry point. Dynamic linking, an external ELF interpreter, and a conventional hosted C++ runtime are not supported by this initial execution path.

A package passing validation only means that the container and the validator's structural checks passed. It does not prove that the program uses the syscall interface correctly or stays within every runtime limit.

## Build the host utilities

From the root of ATL2S-Shared-Tools:

```bash
make -C formats/A2EX
```

The build produces `formats/A2EX/build/a2ex-pack` and `formats/A2EX/build/a2ex-inspect`.

The Makefile uses a C++17 compiler. The compiler can be overridden with `CXX`.

## Package and inspect

```bash
formats/A2EX/build/a2ex-pack --arch hyper app.elf app.a2ex
formats/A2EX/build/a2ex-inspect app.a2ex
```

Use the `hyper` architecture option for HYPER. Do not interpret the packer's other architecture options as proof that another edition has a compatible loader.

## Loader relationship

HYPER's shell contains the initial A2EX execution path. It checks the package header and CRC32C values, then passes the ELF payload to the x86-64 userspace loader. The loader and userspace ABI are experimental and may change.

For the userspace calling convention and current syscall table, see the [HYPER SDK guide](https://github.com/painispainyeah/ATL2S-Shared-Tools/blob/main/documentation/HYPER-SDK.md).

## Implementation locations

In ATL2S-Shared-Tools:

- `formats/A2EX/include/a2ex/a2ex.hpp`: shared definitions and declarations.
- `formats/A2EX/core/a2ex.cpp`: validation and CRC32C implementation.
- `formats/A2EX/tools/a2ex-pack.cpp`: package writer.
- `formats/A2EX/tools/a2ex-inspect.cpp`: package inspector.

In ATL2S-HYPER:

- `system/shell/shell.cpp`: package parsing and shell execution path.
- `kernel/arch/x86_64/ring3.cpp` and related architecture files: userspace transition and execution support.

## Compatibility and stability

A2EX 1.0 is a development format, not a frozen long-term ABI. Keep packages tied to the HYPER revision they were built for. Reserved fields, flags, architecture identifiers, and loader restrictions must be versioned deliberately. Never silently reinterpret an existing field.
