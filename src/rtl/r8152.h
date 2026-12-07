/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * r8152.h - Core data structures and internal interfaces for the OS/2 Realtek RTL8156
 * USB Ethernet driver (ported from Linux drivers/net/usb/r8152.c).
 */
#ifndef R8152_H
#define R8152_H

#include "drv.h"
#include "r8152_regs.h"

/* Hardware revisions supported for 0bda:8156 (RTL8156 / 8156A / 8156B / 8156BG) */
enum rtl_version {
   RTL_VER_UNKNOWN = 0,
   RTL_TEST_01,         /* 0x7010 */
   RTL_VER_10,          /* 0x7020 - RTL8156  */
   RTL_VER_11,          /* 0x7030 - RTL8156A */
   RTL_VER_12,          /* 0x7400 - RTL8156B */
   RTL_VER_13,          /* 0x7410 - RTL8156B */
   RTL_VER_15           /* 0x7420 - RTL8156BG */
};

enum spd_duplex {
   NWAY_10M_HALF = 0,
   NWAY_10M_FULL,
   NWAY_100M_HALF,
   NWAY_100M_FULL,
   NWAY_1000M_FULL,
   FORCE_10M_HALF,
   FORCE_10M_FULL,
   FORCE_100M_HALF,
   FORCE_100M_FULL,
   FORCE_1000M_FULL,
   NWAY_2500M_FULL
};

#pragma pack(push, 1)

typedef struct {
   ULONG opts1;
   ULONG opts2;
} r8152_tx_desc_t;

typedef struct {
   ULONG opts1;
   ULONG opts2;
   ULONG opts3;
   ULONG opts4;
   ULONG opts5;
   ULONG opts6;
} r8152_rx_desc_t;

#pragma pack(pop)

struct r8152_ups_info {
   UCHAR _10m_ckdiv;
   UCHAR _250m_ckdiv;
   UCHAR aldps;
   UCHAR lite_mode;
   UCHAR speed_duplex;
   UCHAR eee;
   UCHAR eee_ckdiv;
   UCHAR eee_plloff_100;
   UCHAR eee_plloff_giga;
   UCHAR green;
   UCHAR flow_control;
};

typedef struct r8152_ctx {
   usb_dev_t *udev;
   UCHAR      version;
   USHORT     hw_ver_reg;
   USHORT     ocp_base;
   UCHAR      inaccessible;
   UCHAR      mac_up;
   UCHAR      mac_enabled;
   UCHAR      link_up;
   UCHAR      full_duplex;
   USHORT     link_speed_mbps;
   USHORT     last_phystatus;
   ULONG      rx_buf_sz;
   ULONG      coalesce;
   ULONG      advertising;
   UCHAR      autoneg;
   USHORT     speed_cfg;
   UCHAR      duplex_cfg;
   UCHAR      eee_en;
   USHORT     eee_adv;
   USHORT     eee_adv2;
   UCHAR      support_2500full;
   UCHAR      phy_reset;
   UCHAR      green_eth;
   ULONG      saved_wolopts;
   struct r8152_ups_info ups_info;
} r8152_t;

extern r8152_t g_r8152;

/* ---- rtl/r8152_ocp.c ---- */
int    get_registers(r8152_t *tp, USHORT value, USHORT index, USHORT size, void *data);
int    set_registers(r8152_t *tp, USHORT value, USHORT index, USHORT size, const void *data);
int    generic_ocp_read(r8152_t *tp, USHORT index, USHORT size, void *data, USHORT type);
int    generic_ocp_write(r8152_t *tp, USHORT index, USHORT byteen, USHORT size, const void *data, USHORT type);
int    pla_ocp_read(r8152_t *tp, USHORT index, USHORT size, void *data);
int    pla_ocp_write(r8152_t *tp, USHORT index, USHORT byteen, USHORT size, const void *data);
int    usb_ocp_write(r8152_t *tp, USHORT index, USHORT byteen, USHORT size, const void *data);

ULONG  ocp_read_dword(r8152_t *tp, USHORT type, USHORT index);
void   ocp_write_dword(r8152_t *tp, USHORT type, USHORT index, ULONG data);
USHORT ocp_read_word(r8152_t *tp, USHORT type, USHORT index);
void   ocp_write_word(r8152_t *tp, USHORT type, USHORT index, ULONG data);
UCHAR  ocp_read_byte(r8152_t *tp, USHORT type, USHORT index);
void   ocp_write_byte(r8152_t *tp, USHORT type, USHORT index, ULONG data);

void   ocp_dword_w0w1(r8152_t *tp, USHORT type, USHORT index, ULONG clear, ULONG set);
void   ocp_word_w0w1(r8152_t *tp, USHORT type, USHORT index, USHORT clear, USHORT set);
void   ocp_byte_w0w1(r8152_t *tp, USHORT type, USHORT index, UCHAR clear, UCHAR set);
void   ocp_dword_clr_bits(r8152_t *tp, USHORT type, USHORT index, ULONG clear);
void   ocp_dword_set_bits(r8152_t *tp, USHORT type, USHORT index, ULONG set);
void   ocp_word_clr_bits(r8152_t *tp, USHORT type, USHORT index, USHORT clear);
void   ocp_word_set_bits(r8152_t *tp, USHORT type, USHORT index, USHORT set);
int    ocp_word_test_and_clr_bits(r8152_t *tp, USHORT type, USHORT index, USHORT clear);
void   ocp_byte_clr_bits(r8152_t *tp, USHORT type, USHORT index, UCHAR clear);
void   ocp_byte_set_bits(r8152_t *tp, USHORT type, USHORT index, UCHAR set);

USHORT ocp_reg_read(r8152_t *tp, USHORT addr);
void   ocp_reg_write(r8152_t *tp, USHORT addr, USHORT data);
void   ocp_reg_w0w1(r8152_t *tp, USHORT addr, USHORT clear, USHORT set);
void   ocp_reg_clr_bits(r8152_t *tp, USHORT addr, USHORT clear);
void   ocp_reg_set_bits(r8152_t *tp, USHORT addr, USHORT set);

void   sram_write(r8152_t *tp, USHORT addr, USHORT data);
USHORT sram_read(r8152_t *tp, USHORT addr);
void   sram_write_w0w1(r8152_t *tp, USHORT addr, USHORT clear, USHORT set);
void   sram_clr_bits(r8152_t *tp, USHORT addr, USHORT clear);
void   sram_set_bits(r8152_t *tp, USHORT addr, USHORT set);

void   sram2_write(r8152_t *tp, USHORT addr, USHORT data);
USHORT sram2_read(r8152_t *tp, USHORT addr);
void   sram2_write_w0w1(r8152_t *tp, USHORT addr, USHORT clear, USHORT set);

USHORT r8152_mdio_read(r8152_t *tp, USHORT reg_addr);
void   r8152_mdio_write(r8152_t *tp, USHORT reg_addr, USHORT value);
void   r8152_mdio_clr_bit(r8152_t *tp, USHORT addr, USHORT clear);
void   r8152_mdio_set_bit(r8152_t *tp, USHORT addr, USHORT set);
int    r8152_mdio_test_and_clr_bit(r8152_t *tp, USHORT addr, USHORT clear);

/* ---- rtl/r8152_hw.c ---- */
const char *r8152_version_name(UCHAR ver);
UCHAR  r8152_detect_version(r8152_t *tp);
void   r8156_init(r8152_t *tp);
void   r8156_hw_phy_cfg(r8152_t *tp);
void   r8156b_hw_phy_cfg(r8152_t *tp);
int    r8152_set_speed(r8152_t *tp);
int    r8152_determine_mac(r8152_t *tp, UCHAR *mac_out);
int    r8152_hw_set_mac(r8152_t *tp, const UCHAR *mac);
void   rtl8156_up(r8152_t *tp);
void   rtl8156_down(r8152_t *tp);
int    rtl8156_enable(r8152_t *tp);
void   rtl8156_disable(r8152_t *tp);
void   rtl8153_disable(r8152_t *tp);
void   rtl8153_unload(r8152_t *tp);
void   r8152_hw_set_rx_mode(r8152_t *tp);
USHORT rtl8152_get_speed(r8152_t *tp);
void   r8152_apply_link_speed(r8152_t *tp, USHORT speed);

#endif
