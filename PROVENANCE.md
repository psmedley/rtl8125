# Provenance & Licensing

`RTL8125.OS2` is licensed under **GPL-2.0-only** (see `COPYING`).

* **OS/2 mixed 16/32-bit LX driver framework (`src/os2/`):**
  Derived from [psmedley/iwlwifi](https://github.com/psmedley/iwlwifi) (GPL-2.0-only),
  adapted for pure wired Ethernet NDIS 2.0.1 without GenMAC, with multi-BAR PCI MMIO
  discovery (supporting BAR2 MMIO on Realtek PCIe NICs).

* **Realtek RTL8125 hardware & PHY sequences (`src/rtl/`):**
  Derived from the mainline Linux kernel `r8169` Ethernet driver
  (`drivers/net/ethernet/realtek/r8169_main.c`, `r8169_phy_config.c`) and Realtek PHY driver
  (`drivers/net/phy/realtek/realtek_main.c`), both GPL-2.0-only.
