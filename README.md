# RTL8125.OS2 — Realtek RTL8125 2.5GbE PCIe Ethernet Driver for OS/2 & ArcaOS

Native mixed 16/32-bit OS/2 LX NDIS 2.0.1 Ethernet MAC driver for the Realtek RTL8125
2.5 Gigabit PCIe Ethernet controller family. Built on the mixed 16/32-bit OS/2 driver
framework from [psmedley/iwlwifi](https://github.com/psmedley/iwlwifi), without GenMAC.

## Supported Hardware

| PCI ID | Chip / Family | XID (`TxConfig[31:20] & 0xFCF`) | Status |
| --- | --- | --- | --- |
| `10EC:8125` | Realtek RTL8125B / RTL8125BG | `0x641` | **Working** (tested rev `05`, MSI & INTx, 8+ GB zero-error soak, 40 MB/s wget) |
| `10EC:8125` | Realtek RTL8125A | `0x609` | Untested |
| `10EC:8125` | Realtek RTL8125D / RTL8125K / RTL9151A / RTL9151AS | `0x688`, `0x689`, `0x68A`, `0x68B`, `0x7C8` | Untested |
| `10EC:8125` | Realtek RTL8125CP | `0x708` | Untested |
| `10EC:8125` | Realtek RTL8125BP (incl. DASH start/stop handoff) | `0x681` | Untested |
| `10EC:3000` | Killer E3000 2.5GbE (RTL8125B) | `0x641` | Untested |
| `10EC:0E10` | Realtek RTL8125 OEM variant | `0x688`..`0x68B` | Untested |

No external firmware files are required — RTL8125 operates directly with its built-in ROM PHY code.

## Features

* Pure NDIS 2.0.1 Ethernet MAC (`DIX+802.3`) — no GenMAC wrapper required.
* 10 / 100 / 1000 / 2500 Mbps auto-negotiation (Full/Half Duplex) with dynamic NDIS link speed reporting.
* 256-entry TX and RX 16-byte DMA descriptor rings with pre-allocated physically contiguous DMA buffers.
* Automatic PCI Memory BAR discovery (locates BAR2 64 KB MMIO automatically on RTL8125).
* ACPI.PSD MSI interrupt support with automatic legacy INTx fallback, dynamic hardware timer interrupt coalescing (`COALESCE`), and 32 ms timer-tick fallback/link polling.
* OS/2 Resource Manager (`RESMGR$`) adapter and IRQ registration.
* Hardware multicast CRC32 hash filtering (`MAR0`/`MAR4`), promiscuous mode, and runtime station address changes.
* Live diagnostics via `\DEV\RTL8125$` (`type \dev\rtl8125$`).

## Installation

1. Copy `bin\RTL8125.OS2` to `\IBMCOM\MACS\RTL8125.OS2` and `install\RTL8125.NIF` to `\IBMCOM\MACS\RTL8125.NIF`.
2. Configure the adapter in MPTS / Network Adapters and Protocol Services (or add `[RTL8125_NIF]` manually to `\IBMCOM\PROTOCOL.INI` and bind `[TCPIP_NIF]` to `RTL8125_NIF` — see `install\PROTOCOL.INI.example`).
3. Ensure `CONFIG.SYS` loads the driver after `PROTMAN.OS2` (and `ACPI.PSD`):
   ```
   DEVICE=C:\IBMCOM\MACS\RTL8125.OS2 /V
   ```

### CONFIG.SYS Switches

* `/V` — Verbose boot banner
* `/Q` — Quiet (suppress boot messages)
* `/W` — Pause 30 seconds at `INITCOMPLETE`
* `/B` — PC speaker step beeps during INIT diagnostics
* `/S1`..`/S9` — Stop INIT at diagnostic step N

### Optional `PROTOCOL.INI` `[RTL8125_NIF]` Keys

* `NETADDRESS = "02E04C812501"` — Override hardware MAC address (12 hex digits)
* `SPEED = 10|100|1000|2500` — Cap maximum advertised link speed (default: auto up to 2500 Mbps)
* `EEE = 0|1` — Energy Efficient Ethernet (default: `0`, off)
* `COALESCE = 0|10..500` — Dynamic hardware timer interrupt coalescing in microseconds (default: `80`; `0` disables coalescing for immediate per-packet IRQs)
* `MSI = 0|1` — Use ACPI.PSD MSI interrupt when available (default: `1`, on)
* `IRQ = n` — Force legacy PCI IRQ number `n`
* `RM = 0|1` — Register with Resource Manager `RESMGR$` (default: `1`, on)

## Diagnostics

Run `type \dev\rtl8125$` from an OS/2 command prompt to refresh link status and view PCI/BAR/IRQ/MSI info, chip XID, MAC address, link speed/duplex, and TX/RX counters.

Commands can also be written to `\DEV\RTL8125$`:
* `echo link > \dev\rtl8125$` — refresh PHY link status
* `echo reset > \dev\rtl8125$` — reset and reinitialize the MAC/PHY
* `echo coal 80 > \dev\rtl8125$` — adjust dynamic interrupt coalescing live (`0` = off, `10`..`500` us)

## Building

See [BUILD.md](BUILD.md).
