# R8152 — Native OS/2 / ArcaOS Driver for Realtek RTL8156 USB 2.5G Ethernet

Native mixed 16/32-bit OS/2 NDIS 2.0.1 Ethernet driver (`R8152.OS2`) for the **Realtek Semiconductor Corp. USB 10/100/1G/2.5G LAN (`0BDA:8156`)** adapter, ported from the Linux kernel `r8152` driver (`drivers/net/usb/r8152.c`).

## Architecture

* **Mixed 16/32-bit OS/2 LX `PHYSDEVICE`** modeled on [`psmedley/iwlwifi`](https://github.com/psmedley/iwlwifi): minimal 16-bit `DATA16`/`CODE16` shim for OS/2 PDD headers, `PROTMAN$` registration, NDIS 2.0.1 tables, and `USBD.SYS` IDC thunks; all driver logic runs in 32-bit flat `CODE32`/`DGROUP` permanently locked via `KernVMLock`.
* **OS/2 USB IDC transport** adapted from [`psmedley/DRV-NET-RTLUSBWifi`](https://github.com/psmedley/DRV-NET-RTLUSBWifi), extended for USB 3.0 SuperSpeed (`1024`-byte bulk MPS, `512`-byte EP0 MPS) as well as USB 2.0 High-Speed (`512`-byte bulk MPS) and USB 1.1 Full-Speed, with a dedicated 16 KB page-aligned low-memory Bulk-IN RX DMA buffer and 8 async Bulk-OUT TX slots.
* **Pure Ethernet NDIS 2.0.1 MAC** — no GenMAC (`WRND32$`) or WiFi components. Works directly with OS/2 MPTS, `PROTMAN$`, `TCPIP`, `DHCPSTRT`, and `IFCONFIG`.

## Supported Hardware

| USB VID:PID | Chip Revisions | Speeds |
|---|---|---|
| `0BDA:8156` | RTL8156 (`0x7010`/`0x7020`), RTL8156A (`0x7030`), RTL8156B (`0x7400`/`0x7410`), RTL8156BG (`0x7420`) | 10 / 100 / 1000 / 2500 Mbps (2.5G on USB 3.0 SuperSpeed) |

External firmware files are **not** required: the RTL8156/8156B hardware operates directly from its internal ROM/flash, matching Linux `r8152` when optional runtime patch files are absent.

## Installation (OS/2 / ArcaOS)

1. Copy `bin/R8152.OS2` (or your freshly built `src/R8152.OS2`) to `\IBMCOM\MACS\R8152.OS2`.
2. Copy `install/R8152.NIF` to `\IBMCOM\MACS\R8152.NIF`.
3. Configure the adapter in MPTS (Network Adapters and Protocol Services) and bind `IBM TCP/IP` to `Realtek RTL8156 USB 2.5G Ethernet (OS/2 native)`.
4. Ensure your USB stack (`USBD.SYS` and `USBXHCD.SYS` / `USBEHCD.SYS`) loads **before** `R8152.OS2` in `CONFIG.SYS`:
   ```
   BASEDEV=USBD.SYS
   BASEDEV=USBXHCD.SYS
   ...
   DEVICE=\IBMCOM\MACS\R8152.OS2 /V
   ```
5. Reboot and configure the interface with `DHCPSTRT` or `IFCONFIG` as usual.

### `CONFIG.SYS` Switches

* `/V` — Verbose boot banner
* `/Q` — Quiet (suppress boot messages)
* `/W` — Pause 30 seconds at `INITCOMPLETE` so boot messages can be read

### Optional `\IBMCOM\PROTOCOL.INI` Settings (`[R8152_NIF]`)

See [`install/PROTOCOL.INI.example`](install/PROTOCOL.INI.example):

* `NETADDRESS = "02E04C815601"` — Override station MAC address (12 hex digits)
* `SPEED = 10 | 100 | 1000 | 2500` — Cap maximum advertised link speed (default: auto)
* `EEE = 0 | 1` — Disable/enable Energy Efficient Ethernet (default: `1`)
* `RXAGG = 0 | 1` — Disable/enable USB RX frame aggregation (default: `1`)

## Diagnostics

Read `\DEV\R8152$` from a command prompt to refresh link status and view adapter/USB/NDIS counters:

```
type \dev\r8152$
```

You can also force a link poll or MAC re-initialization:

```
echo link > \dev\r8152$
echo reinit > \dev\r8152$
```

## Building

See [`BUILD.md`](BUILD.md). Cross-building on Linux or building natively on OS/2 requires only Open Watcom 2.0 (`wcc386`, `wasm`, `wlink`).
