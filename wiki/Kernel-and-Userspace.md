# HYPER Kernel and Userspace

## Kernel

HYPER uses a freestanding x86-64 C++ kernel with architecture-specific assembly. The kernel owns interrupt handling, memory setup, device access, the console, filesystem access, and the transition to Ring 3.

The current tree separates architecture code, core kernel code, storage drivers, and the shell. See the repository README and `kernel/` source tree for the exact file layout.

## Ring 3 execution

The initial userspace path runs applications outside kernel privilege level. The shell can launch A2EX packages. A2EX currently consists of a 64-byte header followed by an ELF64 payload.

The current supported payload is deliberately narrow:

- ELF64, little-endian.
- x86-64 machine type.
- `ET_EXEC`.
- Statically linked.
- No `PT_DYNAMIC` segment.
- No `PT_INTERP` segment.

This is not a general ELF runtime. Dynamic linking, an external interpreter, and a conventional hosted C++ runtime are outside the current loader's support.

## Syscall interface

The initial interface uses `int $0x80`.

| Register | Purpose |
|---|---|
| `RAX` | Syscall number and return value |
| `RDI` | Argument 1 |
| `RSI` | Argument 2 |
| `RDX` | Argument 3 |

Current syscall numbers documented by the HYPER SDK:

| Number | Operation |
|---:|---|
| 0 | Exit process |
| 1 | Write terminal |
| 2 | Read keyboard |
| 3 | Read A2FS file |
| 4 | Write A2FS file |
| 5 | Set terminal cursor |
| 6 | Clear terminal |
| 7 | Get terminal columns |
| 8 | Get terminal rows |

The table is an implementation reference, not a frozen ABI. Check the kernel handler and matching SDK source before relying on syscall numbers or semantics.

## Building applications

Userspace examples live in the separate [ATL2S Shared Tools repository](https://github.com/painispainyeah/ATL2S-Shared-Tools/tree/main/SDK/examples).

The programs are freestanding and do not target Linux or Windows. They use their own entry point and the HYPER syscall interface.

Typical package flow:

```bash
make -C formats/A2EX
make -C SDK/examples/hello
formats/A2EX/build/a2ex-pack --arch hyper \
  SDK/examples/hello/hello-hyper.elf \
  SDK/examples/hello/hello-hyper.a2ex
```

The commands above are run from the Shared Tools checkout, with the example paths adjusted to the actual workspace layout.

## ABI cautions

- The syscall interface is experimental.
- The A2EX loader supports only a subset of ELF64.
- No stable libc or C++ standard library is provided.
- Treat user programs as experimental code that may expose kernel defects.
- Keep applications tied to the HYPER revision they were built for.
