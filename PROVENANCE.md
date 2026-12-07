# Provenance and Licence

## Licence

**GNU General Public License, version 2 only** (`COPYING`; SPDX `GPL-2.0-only` in all source files).

## Component Provenance

| File(s) | Origin | Notes |
|---|---|---|
| `src/os2/segments.inc`, `startup16.asm`, `ndis16.asm`, `rt32.asm`, `end16.asm`, `kee.h`, `os2dd.h`, `ndis.h`, `usb16.h`, `mem.c`, `strat.c`, `usb.c`, `ndis.c` | Adapted from [`psmedley/iwlwifi`](https://github.com/psmedley/iwlwifi) and [`psmedley/DRV-NET-RTLUSBWifi`](https://github.com/psmedley/DRV-NET-RTLUSBWifi) (GPL-2.0-only) | Mixed 16/32-bit OS/2 LX `PHYSDEVICE` model, OS/2 `USBD.SYS` IDC transport (extended for USB 3.0 SuperSpeed 1024-byte bulk MPS, 512-byte EP0 MPS, and 16 KB Bulk-IN RX DMA), and pure Ethernet NDIS 2.0.1 MAC front-end (all GenMAC / WiFi components removed). |
| `src/rtl/r8152_regs.h`, `r8152.h`, `r8152_ocp.c`, `r8152_hw.c`, `r8152_data.c` | Ported from Linux kernel `drivers/net/usb/r8152.c` and `include/linux/usb/r8152.h` (Copyright (c) 2014-2020 Realtek Semiconductor Corp., GPL-2.0-only) | Control-endpoint PLA/USB/OCP/SRAM/MDIO register access, RTL8156/8156A/8156B/8156BG (`0BDA:8156`) init and PHY configuration, 10/100/1000/2500 Mbps auto-negotiation, MAC address handling, IEEE 802.3 CRC-32 multicast hash filtering, and TX/RX descriptor framing & aggregation. |
| `src/os2/dbg.c`, `install/R8152.NIF`, `install/PROTOCOL.INI.example`, `src/Makefile`, `src/r8152.lnk`, `src/r8152.mak`, `src/build.cmd` | Original (GPL-2.0-only) | Ethernet status readout (`\DEV\R8152$`), MPTS NIF, and Open Watcom 2.0 build scripts. |

## Runtime Imports

No IBM DDK libraries or headers and no Open Watcom C runtime are linked (`-zl`, `option nodefaultlibs`). The binary imports only 6 `DOSCALLS` ordinals (`DOS32FLATDS`, `DOSOPEN`, `DOSCLOSE`, `DOSREAD`, `DOSWRITE`, `DOSDEVIOCTL`) and 17 `KEE` ordinals (`KernBlock`, `KernWakeup`, `KernThunkStackTo16/32`, `KernSerialize/Unserialize16BitDD`, `KernArmHook`, `KernAllocateContextHook`, `KernCopyIn/Out`, `KernVMAlloc/Free/Lock/Unlock`, `KernLinToPageList`, `KernSelToFlat`, `_KernSISData`).
