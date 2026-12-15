# ATL2S Boot Protocol (A2BP) 1.0 draft

Both edition folders carry the same packed `A2BootInfo` layout (72 bytes).

| Offset | Type | Field |
|---:|---|---|
| 0 | u32 | signature `0x54423241` (`A2BT`) |
| 4 | u32 | version (`1`) |
| 8 | u32 | platform (`1` SQUARE, `2` HYPER) |
| 12 | u32 | boot mode (`0` BIOS, `2` UEFI) |
| 16 | u64 | memory map physical address |
| 24 | u64 | memory map byte size |
| 32 | u64 | memory descriptor size |
| 40 | u32 | memory descriptor version |
| 44 | u32 | reserved |
| 48 | u64 | framebuffer physical address |
| 56 | u32 | framebuffer width |
| 60 | u32 | framebuffer height |
| 64 | u32 | framebuffer pitch in bytes |
| 68 | u32 | framebuffer format (`4` VGA text; UEFI GOP pixel format values otherwise) |

SQUARE currently supplies VGA text memory and no memory map. HYPER supplies the UEFI memory map and GOP framebuffer. ABI is a draft and must be frozen only after testing both loaders.
