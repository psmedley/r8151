# Building R8152.OS2 (Mixed 16/32-Bit OS/2 LX Driver)

Open Watcom C 2.0 (`wcc386`, `wasm`, `wlink`) is all that is required. Neither the IBM OS/2 DDK nor NASM is needed.

## Linux (cross build)

```sh
export WATCOM=/path/to/open-watcom-2
export PATH=$WATCOM/binl64:$WATCOM/binl:$PATH
export INCLUDE=
make -C src
```

The output is `src/R8152.OS2` (a mixed 16/32-bit OS/2 LX `PHYSDEVICE` module) and `src/R8152.map`.
Run `make -C src clean` to remove `src/obj/`, `src/R8152.OS2`, and `src/R8152.map`.

## OS/2 / ArcaOS (native build)

With Open Watcom 2.0 `binp` on `PATH`, `WATCOM` set, and `INCLUDE` empty, run either:

* `build.cmd` inside `src\`
* `wmake -f r8152.mak` inside `src\`

## LX Layout and Flags

```
wcc386 -bt=os2v2 -5r -omlinear -s -wx -ze -zl -zq -zdp -zff -zgf -mf -zp1 -j -nt=CODE32 -i=os2 -i=rtl
wasm   -5p -bt=os2 -zq -i=os2
```

* **Mixed 16/32-bit LX layout (`src/os2/segments.inc`, `src/r8152.lnk`):**
  * Object 1 (`DATA16`, `use16`, `SHARED`, `16:16_ALIAS`): chained PDD headers (`R815HLP$` -> `R8152$` with USB IDC entry), INIT shared block (`init16_base`, 1348 bytes), 16-bit USBD IDC request pool (`usb16_base`, 812 bytes), and NDIS 2.0.1 tables (`gCCT`, `gSCT`, `gSST`, `gUDT`, `gMCAL`, `g_rcb[128]`).
  * Object 2 (`CODE16`, `use16`, `16:16_ALIAS`): Ring-3 INIT helper bounce, strategy/USB-IDC/context-hook/NDIS 16-bit stubs, and 32->16 trampolines for `DevHlp`, `USBD.SYS` IDC, and NDIS protocol upcalls.
  * Object 3 (`CGROUP` / `CODE32`, `use32`, `BIG`): all 32-bit driver code, permanently locked at Ring-0 INIT via `KernVMLock`.
  * Object 4 (`DGROUP` / `DATA32` + `_BSS`, `use32`, `SHARED`, `BIG`): all 32-bit driver data/BSS, permanently locked via `KernVMLock`.
* **Linker options (`src/r8152.lnk`):** `system os2v2 physdevice` with `option int,tog` so `NO_INT_FIXUPS` is cleared in the LX header, and `option nodefaultlibs` (no C runtime linked). All `DOSCALLS` and `KEE` ordinals are imported directly.
* **DMA & pointer safety:**
  * All 16:16 pointers inside OS/2 request packets, USBD IDC blocks, and NDIS 2.0.1 wire structures are typed explicitly as `FARPTR16` (`ULONG`).
  * Control + 8 async Bulk-OUT TX slots live in one physically contiguous 16 KB low-memory `KernVMAlloc` block (`g_usb_buf_sel`).
  * Async Bulk-IN RX lives in a dedicated physically contiguous 16 KB page-aligned low-memory `KernVMAlloc` block (`g_usb_rx_sel`).
  * NDIS `ReceiveChain` buffers (`RXP_N = 128`) live in 4 low-memory fixed `KernVMAlloc` blocks mapped to GDT selectors `g_ndis_rx_sel[0..3]`.
* **`startup16.obj` must be linked first**, **`end16.obj` last**.
