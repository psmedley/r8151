/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * r8152_hw.c - Realtek RTL8156 / RTL8156A / RTL8156B / RTL8156BG (0bda:8156)
 * hardware initialization, PHY configuration, speed/duplex negotiation, MAC address,
 * RX filter / multicast hash, and up/down/enable/disable routines.
 *
 * Ported from Linux drivers/net/usb/r8152.c
 * (Copyright (c) 2014 Realtek Semiconductor Corp. All rights reserved.).
 */
#include "r8152.h"
#include "ndis.h"

#define ALIGN_UP(x, a)  (((ULONG)(x) + ((ULONG)(a) - 1UL)) & ~((ULONG)(a) - 1UL))

static ULONG r8152_swab32(ULONG x)
{
   return ((x & 0x000000FFUL) << 24) |
          ((x & 0x0000FF00UL) << 8)  |
          ((x & 0x00FF0000UL) >> 8)  |
          ((x & 0xFF000000UL) >> 24);
}

static ULONG r8152_bitrev32(ULONG x)
{
   ULONG r = 0;
   USHORT i;

   for (i = 0; i < 32; i++) {
      r = (r << 1) | (x & 1UL);
      x >>= 1;
   }
   return r;
}

/* IEEE 802.3 Ethernet CRC-32 matching Linux ether_crc() = bitrev32(crc32_le(~0, data, len)) */
static ULONG r8152_ether_crc(const UCHAR *data, USHORT len)
{
   ULONG crc = 0xFFFFFFFFUL;
   USHORT i, j;

   for (i = 0; i < len; i++) {
      crc ^= (ULONG)data[i];
      for (j = 0; j < 8; j++) {
         if (crc & 1UL)
            crc = (crc >> 1) ^ 0xEDB88320UL;
         else
            crc >>= 1;
      }
   }
   return r8152_bitrev32(crc);
}

const char *r8152_version_name(UCHAR ver)
{
   switch (ver) {
   case RTL_TEST_01: return "RTL8156 (TEST_01)";
   case RTL_VER_10:  return "RTL8156 (VER_10)";
   case RTL_VER_11:  return "RTL8156A (VER_11)";
   case RTL_VER_12:  return "RTL8156B (VER_12)";
   case RTL_VER_13:  return "RTL8156B (VER_13)";
   case RTL_VER_15:  return "RTL8156BG (VER_15)";
   default:          return "Unknown";
   }
}

/* Detect hardware revision from PLA_TCR0[31:16] & VERSION_MASK (3 retries) */
UCHAR r8152_detect_version(r8152_t *tp)
{
   ULONG tmp = 0;
   USHORT ocp_data = 0;
   int i, ret = -1;

   for (i = 0; i < 3; i++) {
      ret = get_registers(tp, PLA_TCR0, MCU_TYPE_PLA, (USHORT)sizeof(tmp), &tmp);
      if (ret >= 0) {
         ocp_data = (USHORT)((tmp >> 16) & VERSION_MASK);
         break;
      }
      usb_mdelay(10);
   }

   tp->hw_ver_reg = ocp_data;
   if (ret < 0)
      return RTL_VER_UNKNOWN;

   switch (ocp_data) {
   case 0x7010: return RTL_TEST_01;
   case 0x7020: return RTL_VER_10;
   case 0x7030: return RTL_VER_11;
   case 0x7400: return RTL_VER_12;
   case 0x7410: return RTL_VER_13;
   case 0x7420: return RTL_VER_15;
   default:     return RTL_VER_UNKNOWN;
   }
}

USHORT rtl8152_get_speed(r8152_t *tp)
{
   return ocp_read_word(tp, MCU_TYPE_PLA, PLA_PHYSTATUS);
}

static void rxdy_gated_en(r8152_t *tp, int enable)
{
   if (enable)
      ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_MISC_1, RXDY_GATED_EN);
   else
      ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_MISC_1, RXDY_GATED_EN);
}

static void r8152b_reset_packet_filter(r8152_t *tp)
{
   ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_FMC, FMC_FCR_MCU_EN);
   ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_FMC, FMC_FCR_MCU_EN);
}

static void rtl_reset_bmu(r8152_t *tp)
{
   ocp_byte_clr_bits(tp, MCU_TYPE_USB, USB_BMU_RESET,
                     BMU_RESET_EP_IN | BMU_RESET_EP_OUT);
   ocp_byte_set_bits(tp, MCU_TYPE_USB, USB_BMU_RESET,
                     BMU_RESET_EP_IN | BMU_RESET_EP_OUT);
}

static void rtl_tally_reset(r8152_t *tp)
{
   ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_RSTTALLY, TALLY_RESET);
}

static void r8153b_rx_agg_chg_indicate(r8152_t *tp)
{
   ocp_write_byte(tp, MCU_TYPE_USB, USB_UPT_RXDMA_OWN, OWN_UPDATE | OWN_CLEAR);
}

static void r8153b_u1u2en(r8152_t *tp, int enable)
{
   if (enable)
      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_LPM_CONFIG, LPM_U1U2_EN);
   else
      ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_LPM_CONFIG, LPM_U1U2_EN);
}

static void r8153_u2p3en(r8152_t *tp, int enable)
{
   if (enable)
      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_U2P3_CTRL, U2P3_ENABLE);
   else
      ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_U2P3_CTRL, U2P3_ENABLE);
}

static void r8153b_power_cut_en(r8152_t *tp, int enable)
{
   if (enable)
      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_POWER_CUT, PWR_EN | PHASE2_EN);
   else
      ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_POWER_CUT, PWR_EN);
   ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_MISC_0, PCUT_STATUS);
}

static void r8153_power_cut_en(r8152_t *tp, int enable)
{
   if (enable)
      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_POWER_CUT, PWR_EN | PHASE2_EN);
   else
      ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_POWER_CUT, PWR_EN | PHASE2_EN);
   ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_MISC_0, PCUT_STATUS);
}

static void r8153_queue_wake(r8152_t *tp, int enable)
{
   if (enable)
      ocp_byte_set_bits(tp, MCU_TYPE_PLA, PLA_INDICATE_FALG, UPCOMING_RUNTIME_D3);
   else
      ocp_byte_clr_bits(tp, MCU_TYPE_PLA, PLA_INDICATE_FALG, UPCOMING_RUNTIME_D3);
   ocp_byte_clr_bits(tp, MCU_TYPE_PLA, PLA_SUSPEND_FLAG, LINK_CHG_EVENT);
   ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_EXTRA_STATUS, LINK_CHANGE_FLAG);
}

static void rtl_set_wol_off(r8152_t *tp)
{
   ocp_write_byte(tp, MCU_TYPE_PLA, PLA_CRWECR, CRWECR_CONFIG);
   ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_CONFIG34, LINK_ON_WAKE_EN | LINK_OFF_WAKE_EN);
   ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_CONFIG5, UWF_EN | BWF_EN | MWF_EN);
   ocp_write_byte(tp, MCU_TYPE_PLA, PLA_CRWECR, CRWECR_NORAML);
   ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_CFG_WOL, MAGIC_EN);
}

static void r8153_teredo_off(r8152_t *tp)
{
   ocp_write_byte(tp, MCU_TYPE_PLA, PLA_TEREDO_CFG, 0xFF);
   ocp_write_word(tp, MCU_TYPE_PLA, PLA_WDT6_CTRL, WDT6_SET_MODE);
   ocp_write_word(tp, MCU_TYPE_PLA, PLA_REALWOW_TIMER, 0);
   ocp_write_dword(tp, MCU_TYPE_PLA, PLA_TEREDO_TIMER, 0);
}

static void rtl_rx_vlan_en(r8152_t *tp, int enable)
{
   if (enable)
      ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_RCR1, OUTER_VLAN | INNER_VLAN);
   else
      ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_RCR1, OUTER_VLAN | INNER_VLAN);
}

static void rtl8152_nic_reset(r8152_t *tp)
{
   int i;

   switch (tp->version) {
   case RTL_TEST_01:
   case RTL_VER_10:
   case RTL_VER_11:
      ocp_byte_clr_bits(tp, MCU_TYPE_PLA, PLA_CR, CR_TE);
      ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_BMU_RESET, BMU_RESET_EP_IN);
      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_USB_CTRL, CDC_ECM_EN);
      ocp_byte_clr_bits(tp, MCU_TYPE_PLA, PLA_CR, CR_RE);
      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_BMU_RESET, BMU_RESET_EP_IN);
      ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_USB_CTRL, CDC_ECM_EN);
      break;
   default:
      ocp_write_byte(tp, MCU_TYPE_PLA, PLA_CR, CR_RST);
      for (i = 0; i < 200; i++) {
         if (tp->inaccessible)
            break;
         if (!(ocp_read_byte(tp, MCU_TYPE_PLA, PLA_CR) & CR_RST))
            break;
         usb_mdelay(1);
      }
      break;
   }
}

static USHORT r8153_phy_status(r8152_t *tp, USHORT desired)
{
   USHORT data = 0;
   int i;

   for (i = 0; i < 200; i++) {
      data = (USHORT)(ocp_reg_read(tp, OCP_PHY_STATUS) & PHY_STAT_MASK);
      if (desired) {
         if (data == desired)
            break;
      } else if (data == PHY_STAT_LAN_ON || data == PHY_STAT_PWRDN ||
                 data == PHY_STAT_EXT_INIT) {
         break;
      }
      usb_mdelay(20);
      if (tp->inaccessible)
         break;
   }
   return data;
}

static void r8153_aldps_en(r8152_t *tp, int enable)
{
   if (enable) {
      ocp_reg_set_bits(tp, OCP_POWER_CFG, EN_ALDPS);
   } else {
      int i;

      ocp_reg_clr_bits(tp, OCP_POWER_CFG, EN_ALDPS);
      for (i = 0; i < 20; i++) {
         if (tp->inaccessible)
            return;
         usb_mdelay(2);
         if (ocp_read_word(tp, MCU_TYPE_PLA, 0xE000) & 0x0100U)
            break;
      }
   }
   tp->ups_info.aldps = enable ? 1 : 0;
}

static void rtl_green_en(r8152_t *tp, int enable)
{
   if (enable)
      sram_set_bits(tp, SRAM_GREEN_CFG, GREEN_ETH_EN);
   else
      sram_clr_bits(tp, SRAM_GREEN_CFG, GREEN_ETH_EN);
   tp->ups_info.green = enable ? 1 : 0;
}

static void r8153_eee_en(r8152_t *tp, int enable)
{
   if (enable) {
      ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_EEE_CR, EEE_RX_EN | EEE_TX_EN);
      ocp_reg_set_bits(tp, OCP_EEE_CFG, EEE10_EN);
   } else {
      ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_EEE_CR, EEE_RX_EN | EEE_TX_EN);
      ocp_reg_clr_bits(tp, OCP_EEE_CFG, EEE10_EN);
   }
   tp->ups_info.eee = enable ? 1 : 0;
}

static void r8156_eee_en(r8152_t *tp, int enable)
{
   USHORT config;

   r8153_eee_en(tp, enable);
   config = ocp_reg_read(tp, OCP_EEE_ADV2);
   if (enable && (tp->eee_adv2 & MDIO_EEE_2_5GT))
      config |= MDIO_EEE_2_5GT;
   else
      config &= (USHORT)~MDIO_EEE_2_5GT;
   config &= (USHORT)~MDIO_EEE_5GT;
   ocp_reg_write(tp, OCP_EEE_ADV2, config);
}

static void rtl_eee_enable(r8152_t *tp, int enable)
{
   if (enable) {
      r8156_eee_en(tp, 1);
      ocp_reg_write(tp, OCP_EEE_ADV, tp->eee_adv);
   } else {
      r8156_eee_en(tp, 0);
      ocp_reg_write(tp, OCP_EEE_ADV, 0);
   }
}

static void r8152b_enable_fc(r8152_t *tp)
{
   r8152_mdio_set_bit(tp, MII_ADVERTISE, ADVERTISE_PAUSE_CAP | ADVERTISE_PAUSE_ASYM);
   tp->ups_info.flow_control = 1;
}

static void r8156b_wait_loading_flash(r8152_t *tp)
{
   if ((ocp_read_word(tp, MCU_TYPE_PLA, PLA_GPHY_CTRL) & GPHY_FLASH) &&
       !(ocp_read_word(tp, MCU_TYPE_USB, USB_GPHY_CTRL) & BYPASS_FLASH)) {
      int i;

      for (i = 0; i < 100; i++) {
         if (tp->inaccessible)
            break;
         if (ocp_read_word(tp, MCU_TYPE_USB, USB_GPHY_CTRL) & GPHY_PATCH_DONE)
            break;
         usb_mdelay(2);
      }
   }
}

static int rtl_phy_patch_request(r8152_t *tp, int request, int wait)
{
   USHORT check;
   int i;

   if (request) {
      ocp_reg_set_bits(tp, OCP_PHY_PATCH_CMD, PATCH_REQUEST);
      check = 0;
   } else {
      ocp_reg_clr_bits(tp, OCP_PHY_PATCH_CMD, PATCH_REQUEST);
      check = PATCH_READY;
   }

   for (i = 0; wait && i < 1000; i++) {
      USHORT ocp_data;

      if (tp->inaccessible)
         return -1;
      usb_mdelay(2);
      ocp_data = ocp_reg_read(tp, OCP_PHY_PATCH_STAT);
      if ((ocp_data & PATCH_READY) ^ check)
         break;
   }

   if (request && wait && !(ocp_reg_read(tp, OCP_PHY_PATCH_STAT) & PATCH_READY)) {
      rtl_phy_patch_request(tp, 0, 0);
      return -1;
   }
   return 0;
}

static void r8156_mac_clk_spd(r8152_t *tp, int enable)
{
   if (enable) {
      ocp_write_word(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL, 0x0403U);
      ocp_word_w0w1(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL2,
                    EEE_SPDWN_RATIO_MASK, (USHORT)(MAC_CLK_SPDWN_EN | 0x03U));
   } else {
      ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL2, MAC_CLK_SPDWN_EN);
   }
}

static void r8156_mdio_force_mode(r8152_t *tp)
{
   USHORT data = ocp_reg_read(tp, 0xA5B4);

   if (data & (USHORT)BIT(15)) {
      data &= (USHORT)~BIT(15);
      ocp_reg_write(tp, 0xA5B4, data);
   }
}

static void r8156_ups_disable(r8152_t *tp)
{
   ocp_byte_clr_bits(tp, MCU_TYPE_USB, USB_POWER_CUT, (UCHAR)(UPS_EN | USP_PREWAKE));
   ocp_byte_clr_bits(tp, MCU_TYPE_USB, USB_MISC_2, (UCHAR)UPS_FORCE_PWR_DOWN);

   if (ocp_read_word(tp, MCU_TYPE_USB, USB_MISC_0) & PCUT_STATUS) {
      if (tp->version >= RTL_VER_12)
         r8156b_hw_phy_cfg(tp);
      else
         r8156_hw_phy_cfg(tp);
      r8152_set_speed(tp);
   }
}

static void rtl_eee_plus_en(r8152_t *tp, int enable)
{
   if (enable)
      ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_EEEP_CR, EEEP_CR_EEEP_TX);
   else
      ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_EEEP_CR, EEEP_CR_EEEP_TX);
}

static void rtl_set_ifg(r8152_t *tp, USHORT speed)
{
   if ((speed & (PHYSTAT_10BPS | PHYSTAT_100BPS)) && !(speed & PHYSTAT_FULL_DUP)) {
      ocp_word_w0w1(tp, MCU_TYPE_PLA, PLA_TCR1, (USHORT)IFG_MASK, (USHORT)IFG_144NS);
      ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL4, TX10MIDLE_EN);
   } else {
      ocp_word_w0w1(tp, MCU_TYPE_PLA, PLA_TCR1, (USHORT)IFG_MASK, (USHORT)IFG_96NS);
      ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL4, TX10MIDLE_EN);
   }
}

static void r8156_fc_parameter(r8152_t *tp)
{
   ULONG rx_sz     = MTU_TO_SIZE(ETH_DATA_LEN);
   ULONG pause_on  = ALIGN_UP(rx_sz, 1024UL) + 6UL * 1024UL;
   ULONG pause_off = ALIGN_UP(rx_sz, 1024UL) + 14UL * 1024UL;

   ocp_write_word(tp, MCU_TYPE_PLA, PLA_RX_FIFO_FULL, (USHORT)(pause_on / 16UL));
   ocp_write_word(tp, MCU_TYPE_PLA, PLA_RX_FIFO_EMPTY, (USHORT)(pause_off / 16UL));
}

static void rtl8156_change_mtu(r8152_t *tp)
{
   ULONG rx_max_size = MTU_TO_SIZE(ETH_DATA_LEN);

   ocp_write_word(tp, MCU_TYPE_PLA, PLA_RMS, (USHORT)rx_max_size);
   ocp_write_byte(tp, MCU_TYPE_PLA, PLA_MTPS, MTPS_JUMBO);
   r8156_fc_parameter(tp);

   ocp_write_word(tp, MCU_TYPE_PLA, PLA_TXFIFO_CTRL, 512 / 64);
   ocp_write_word(tp, MCU_TYPE_PLA, PLA_TXFIFO_FULL,
                  (USHORT)(ALIGN_UP(rx_max_size + (ULONG)sizeof(r8152_tx_desc_t), 1024UL) / 16UL));
}

static void r8153_set_rx_early_timeout(r8152_t *tp)
{
   USHORT ocp_data = (USHORT)(tp->coalesce / 8UL);

   ocp_write_word(tp, MCU_TYPE_USB, USB_RX_EARLY_TIMEOUT, 640 / 8);
   ocp_write_word(tp, MCU_TYPE_USB, USB_RX_EXTRA_AGGR_TMR, ocp_data);
}

static void r8153_set_rx_early_size(r8152_t *tp)
{
   ULONG reserved = MTU_TO_SIZE(ETH_DATA_LEN) + (ULONG)sizeof(r8152_rx_desc_t) + 8UL;
   ULONG ocp_data = (tp->rx_buf_sz > reserved) ? (tp->rx_buf_sz - reserved) : 1536UL;

   ocp_write_word(tp, MCU_TYPE_USB, USB_RX_EARLY_SIZE, (USHORT)(ocp_data / 8UL));
}

/* ---- Core RTL8156 initialization (ported from r8156_init in Linux r8152.c) ---------- */
void r8156_init(r8152_t *tp)
{
   USHORT data, ocp_data;
   int i;

   if (tp->inaccessible)
      return;

   ocp_byte_clr_bits(tp, MCU_TYPE_USB, USB_ECM_OP, (UCHAR)EN_ALL_SPEED);
   ocp_write_word(tp, MCU_TYPE_USB, USB_SPEED_OPTION, 0);
   ocp_word_set_bits(tp, MCU_TYPE_USB, USB_ECM_OPTION, (USHORT)BYPASS_MAC_RESET);

   if (tp->version >= RTL_VER_12 && tp->version <= RTL_VER_15)
      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_U2P3_CTRL, (USHORT)RX_DETECT8);

   r8153b_u1u2en(tp, 0);

   if (tp->version == RTL_VER_13 || tp->version == RTL_VER_15)
      r8156b_wait_loading_flash(tp);

   for (i = 0; i < 200; i++) {
      if (ocp_read_word(tp, MCU_TYPE_PLA, PLA_BOOT_CTRL) & AUTOLOAD_DONE)
         break;
      usb_mdelay(20);
      if (tp->inaccessible)
         return;
   }

   data = r8153_phy_status(tp, 0);
   if (data == PHY_STAT_EXT_INIT) {
      ocp_reg_clr_bits(tp, 0xA468, (USHORT)(BIT(3) | BIT(1)));
      if (tp->version >= RTL_VER_12)
         ocp_reg_clr_bits(tp, 0xA466, (USHORT)BIT(0));
   }

   data = r8152_mdio_read(tp, MII_BMCR);
   if (data & BMCR_PDOWN) {
      data &= (USHORT)~BMCR_PDOWN;
      r8152_mdio_write(tp, MII_BMCR, data);
   }

   r8153_phy_status(tp, PHY_STAT_LAN_ON);
   r8153_u2p3en(tp, 0);

   /* MSC timer = 0xfff * 8ms = 32760 ms; U1/U2/L1 idle timer = 500 us */
   ocp_write_word(tp, MCU_TYPE_USB, USB_MSC_TIMER, 0x0FFFU);
   ocp_write_word(tp, MCU_TYPE_USB, USB_U1U2_TIMER, 500U);

   r8153b_power_cut_en(tp, 0);
   r8156_ups_disable(tp);
   r8153_queue_wake(tp, 0);
   rtl_set_wol_off(tp);

   /* Keep USB 3.0 U1/U2 LPM disabled on OS/2 USBXHCD.SYS for transfer stability */
   r8153b_u1u2en(tp, 0);

   if (tp->version >= RTL_VER_12 && tp->version <= RTL_VER_15) {
      ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_RCR, (USHORT)SLOT_EN);
      ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_CPCR, (USHORT)FLOW_CTRL_EN);
      ocp_write_word(tp, MCU_TYPE_USB, USB_FC_TIMER, (USHORT)(CTRL_TIMER_EN | (600 / 8)));

      ocp_data = ocp_read_word(tp, MCU_TYPE_USB, USB_FW_CTRL);
      if (!(ocp_read_word(tp, MCU_TYPE_PLA, PLA_POL_GPIO_CTRL) & DACK_DET_EN))
         ocp_data |= (USHORT)FLOW_CTRL_PATCH_2;
      ocp_data &= (USHORT)~AUTO_SPEEDUP;
      ocp_write_word(tp, MCU_TYPE_USB, USB_FW_CTRL, ocp_data);

      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_FW_TASK, (USHORT)FC_PATCH_TASK);
   }

   r8156_mac_clk_spd(tp, 1);
   ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL3, (USHORT)PLA_MCU_SPDWN_EN);

   ocp_data = ocp_read_word(tp, MCU_TYPE_PLA, PLA_EXTRA_STATUS);
   if (rtl8152_get_speed(tp) & PHYSTAT_LINK_STATUS)
      ocp_data |= (USHORT)CUR_LINK_OK;
   else
      ocp_data &= (USHORT)~CUR_LINK_OK;
   ocp_data |= (USHORT)POLL_LINK_CHG;
   ocp_write_word(tp, MCU_TYPE_PLA, PLA_EXTRA_STATUS, ocp_data);

   tp->green_eth = 1;

   /* RX aggregation (honoring optional PROTOCOL.INI RXAGG=0) */
   if (g_cfg_rxagg)
      ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_USB_CTRL, RX_AGG_DISABLE | RX_ZERO_EN);
   else
      ocp_word_w0w1(tp, MCU_TYPE_USB, USB_USB_CTRL, RX_ZERO_EN, RX_AGG_DISABLE);

   if (tp->version < RTL_VER_12)
      ocp_byte_set_bits(tp, MCU_TYPE_USB, USB_BMU_CONFIG, (UCHAR)ACT_ODMA);

   r8156_mdio_force_mode(tp);
   rtl_tally_reset(tp);

   tp->coalesce = (tp->udev && tp->udev->usbSpeed >= R8152_USB_SPEED_SUPER) ? 85000UL : 15000UL;
}

/* ---- RTL8156 / RTL8156A (VER_10 / VER_11) PHY configuration ------------------------- */
void r8156_hw_phy_cfg(r8152_t *tp)
{
   USHORT data;

   ocp_word_test_and_clr_bits(tp, MCU_TYPE_USB, USB_MISC_0, PCUT_STATUS);

   data = r8153_phy_status(tp, 0);
   if (data == PHY_STAT_EXT_INIT)
      ocp_reg_clr_bits(tp, 0xA468, (USHORT)(BIT(3) | BIT(1)));

   r8153_aldps_en(tp, 0);
   rtl_eee_enable(tp, 0);
   r8153_phy_status(tp, PHY_STAT_LAN_ON);

   ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_PHY_PWR, PFM_PWM_SWITCH);

   switch (tp->version) {
   case RTL_VER_10:
      ocp_reg_w0w1(tp, 0xAD40, 0x03FFU, (USHORT)(BIT(7) | BIT(2)));
      ocp_reg_set_bits(tp, 0xAD4E, (USHORT)BIT(4));
      ocp_reg_w0w1(tp, 0xAD16, 0x03FFU, 0x0006U);
      ocp_reg_w0w1(tp, 0xAD32, 0x003FU, 0x0006U);
      ocp_reg_clr_bits(tp, 0xAC08, (USHORT)(BIT(12) | BIT(8)));
      ocp_reg_w0w1(tp, 0xAC8A, (USHORT)BIT(15), (USHORT)(BIT(12) | BIT(13) | BIT(14)));
      ocp_reg_set_bits(tp, 0xAD18, (USHORT)BIT(10));
      ocp_reg_set_bits(tp, 0xAD1A, 0x03FFU);
      ocp_reg_set_bits(tp, 0xAD1C, 0x03FFU);

      sram_write_w0w1(tp, 0x80EA, 0xFF00U, 0xC400U);
      sram_write_w0w1(tp, 0x80EB, 0x0700U, 0x0300U);
      sram_write_w0w1(tp, 0x80F8, 0xFF00U, 0x1C00U);
      sram_write_w0w1(tp, 0x80F1, 0xFF00U, 0x3000U);

      sram_write_w0w1(tp, 0x80FE, 0xFF00U, 0xA500U);
      sram_write_w0w1(tp, 0x8102, 0xFF00U, 0x5000U);
      sram_write_w0w1(tp, 0x8015, 0xFF00U, 0x3300U);
      sram_write_w0w1(tp, 0x8100, 0xFF00U, 0x7000U);
      sram_write_w0w1(tp, 0x8014, 0xFF00U, 0xF000U);
      sram_write_w0w1(tp, 0x8016, 0xFF00U, 0x6500U);
      sram_write_w0w1(tp, 0x80DC, 0xFF00U, 0xED00U);
      sram_set_bits(tp, 0x80DF, (USHORT)BIT(8));
      sram_clr_bits(tp, 0x80E1, (USHORT)BIT(8));

      ocp_reg_w0w1(tp, 0xBF06, 0x003FU, 0x0038U);
      sram_write(tp, 0x819F, 0xDDB6U);
      ocp_reg_write(tp, 0xBC34, 0x5555U);
      ocp_reg_w0w1(tp, 0xBF0A, 0x0E00U, 0x0A00U);
      ocp_reg_clr_bits(tp, 0xBD2C, (USHORT)BIT(13));
      break;

   case RTL_VER_11:
      ocp_reg_set_bits(tp, 0xAD16, 0x03FFU);
      ocp_reg_w0w1(tp, 0xAD32, 0x003FU, 0x0006U);
      ocp_reg_clr_bits(tp, 0xAC08, (USHORT)(BIT(12) | BIT(8)));
      ocp_reg_w0w1(tp, 0xACC0, 0x0003U, (USHORT)BIT(1));
      ocp_reg_w0w1(tp, 0xAD40, 0x00E7U, (USHORT)(BIT(6) | BIT(2)));
      ocp_reg_clr_bits(tp, 0xAC14, (USHORT)BIT(7));
      ocp_reg_clr_bits(tp, 0xAC80, (USHORT)(BIT(8) | BIT(9)));
      ocp_reg_w0w1(tp, 0xAC5E, 0x0007U, (USHORT)BIT(1));
      ocp_reg_write(tp, 0xAD4C, 0x00A8U);
      ocp_reg_write(tp, 0xAC5C, 0x01FFU);
      ocp_reg_w0w1(tp, 0xAC8A, 0x00F0U, (USHORT)(BIT(4) | BIT(5)));
      sram2_write_w0w1(tp, 0x8157, 0xFF00U, 0x0500U);
      sram2_write_w0w1(tp, 0x8159, 0xFF00U, 0x0700U);

      /* AAGC */
      sram2_write(tp, 0x80A2, 0x0153U);
      sram2_write(tp, 0x809C, 0x0153U);

      /* EEE parameter */
      ocp_write_word(tp, MCU_TYPE_PLA, PLA_EEE_TXTWSYS_2P5G, 0x0056U);
      ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_USB_CFG, (USHORT)(EN_XG_LIP | EN_G_LIP));

      sram_write(tp, 0x8257, 0x020FU);
      sram_write(tp, 0x80EA, 0x7843U);

      if (rtl_phy_patch_request(tp, 1, 1))
         return;

      ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL4, EEE_SPDWN_EN);
      ocp_reg_w0w1(tp, OCP_DOWN_SPEED, (USHORT)(EN_EEE_100 | EN_EEE_1000), (USHORT)EN_10M_CLKDIV);
      tp->ups_info._10m_ckdiv = 1;
      tp->ups_info.eee_plloff_100 = 0;
      tp->ups_info.eee_plloff_giga = 0;

      ocp_reg_clr_bits(tp, OCP_POWER_CFG, EEE_CLKDIV_EN);
      tp->ups_info.eee_ckdiv = 0;

      ocp_reg_write(tp, OCP_SYSCLK_CFG, 0);
      ocp_reg_write(tp, OCP_SYSCLK_CFG, sysclk_div_expo(5));
      tp->ups_info._250m_ckdiv = 0;

      rtl_phy_patch_request(tp, 0, 1);

      ocp_reg_set_bits(tp, 0xD068, (USHORT)BIT(13));
      sram_clr_bits(tp, 0x81A2, (USHORT)BIT(8));
      ocp_reg_w0w1(tp, 0xB54C, 0xFF00U, 0xDB00U);
      ocp_reg_clr_bits(tp, 0xA454, (USHORT)BIT(0));

      ocp_reg_set_bits(tp, OCP_10GBT_CTRL, (USHORT)RTL_ADV2_5G_F_R);
      ocp_reg_clr_bits(tp, 0xAD4E, (USHORT)BIT(4));
      ocp_reg_clr_bits(tp, 0xA86A, (USHORT)BIT(0));

      /* MDI SWAP */
      if ((ocp_read_word(tp, MCU_TYPE_USB, USB_UPS_CFG) & MID_REVERSE) &&
          (ocp_reg_read(tp, 0xD068) & (USHORT)BIT(1))) {
         USHORT swap_a, swap_b;

         data = ocp_reg_read(tp, 0xD068);
         data = (USHORT)((data & ~0x001FU) | 0x0001U);
         ocp_reg_write(tp, 0xD068, data);
         swap_a = ocp_reg_read(tp, 0xD06A);
         data = (USHORT)((data & ~0x0018U) | 0x0018U);
         ocp_reg_write(tp, 0xD068, data);
         swap_b = ocp_reg_read(tp, 0xD06A);
         data &= (USHORT)~0x0018U;
         ocp_reg_write(tp, 0xD068, data);
         ocp_reg_write(tp, 0xD06A, (USHORT)((swap_a & ~0x07FFU) | (swap_b & 0x07FFU)));
         data |= 0x0018U;
         ocp_reg_write(tp, 0xD068, data);
         ocp_reg_write(tp, 0xD06A, (USHORT)((swap_b & ~0x07FFU) | (swap_a & 0x07FFU)));
         data = (USHORT)((data & ~0x0018U) | 0x0008U);
         ocp_reg_write(tp, 0xD068, data);
         swap_a = ocp_reg_read(tp, 0xD06A);
         data = (USHORT)((data & ~0x0018U) | 0x0010U);
         ocp_reg_write(tp, 0xD068, data);
         swap_b = ocp_reg_read(tp, 0xD06A);
         data = (USHORT)((data & ~0x0018U) | 0x0008U);
         ocp_reg_write(tp, 0xD068, data);
         ocp_reg_write(tp, 0xD06A, (USHORT)((swap_a & ~0x07FFU) | (swap_b & 0x07FFU)));
         data = (USHORT)((data & ~0x0018U) | 0x0010U);
         ocp_reg_write(tp, 0xD068, data);
         ocp_reg_write(tp, 0xD06A, (USHORT)((swap_b & ~0x07FFU) | (swap_a & 0x07FFU)));
         swap_a = ocp_reg_read(tp, 0xBD5A);
         swap_b = ocp_reg_read(tp, 0xBD5C);
         ocp_reg_write(tp, 0xBD5A, (USHORT)((swap_a & ~0x1F1FU) | ((swap_b & 0x1FU) << 8) | ((swap_b >> 8) & 0x1FU)));
         ocp_reg_write(tp, 0xBD5C, (USHORT)((swap_b & ~0x1F1FU) | ((swap_a & 0x1FU) << 8) | ((swap_a >> 8) & 0x1FU)));
         swap_a = ocp_reg_read(tp, 0xBC18);
         swap_b = ocp_reg_read(tp, 0xBC1A);
         ocp_reg_write(tp, 0xBC18, (USHORT)((swap_a & ~0x1F1FU) | ((swap_b & 0x1FU) << 8) | ((swap_b >> 8) & 0x1FU)));
         ocp_reg_write(tp, 0xBC1A, (USHORT)((swap_b & ~0x1F1FU) | ((swap_a & 0x1FU) << 8) | ((swap_a >> 8) & 0x1FU)));
      }

      ocp_reg_set_bits(tp, OCP_INTR_EN, (USHORT)INTR_SPEED_FORCE);
      break;

   default:
      break;
   }

   rtl_green_en(tp, tp->green_eth);
   ocp_reg_clr_bits(tp, 0xA428, (USHORT)BIT(9));
   ocp_reg_clr_bits(tp, 0xA5EA, (USHORT)BIT(0));
   tp->ups_info.lite_mode = 0;

   if (tp->eee_en)
      rtl_eee_enable(tp, 1);

   r8153_aldps_en(tp, 1);
   r8152b_enable_fc(tp);
   tp->phy_reset = 1;
}

/* ---- RTL8156B / RTL8156BG (VER_12 / VER_13 / VER_15) PHY configuration -------------- */
void r8156b_hw_phy_cfg(r8152_t *tp)
{
   USHORT data;

   switch (tp->version) {
   case RTL_VER_12:
      ocp_reg_write(tp, 0xBF86, 0x9000U);
      ocp_reg_set_bits(tp, 0xC402, (USHORT)BIT(10));
      ocp_reg_clr_bits(tp, 0xC402, (USHORT)BIT(10));
      ocp_reg_write(tp, 0xBD86, 0x1010U);
      ocp_reg_write(tp, 0xBD88, 0x1010U);
      ocp_reg_w0w1(tp, 0xBD4E, (USHORT)(BIT(10) | BIT(11)), (USHORT)BIT(11));
      ocp_reg_w0w1(tp, 0xBF46, 0x0F00U, 0x0700U);
      break;
   case RTL_VER_13:
   case RTL_VER_15:
      r8156b_wait_loading_flash(tp);
      break;
   default:
      break;
   }

   ocp_word_test_and_clr_bits(tp, MCU_TYPE_USB, USB_MISC_0, PCUT_STATUS);

   data = r8153_phy_status(tp, 0);
   if (data == PHY_STAT_EXT_INIT) {
      ocp_reg_clr_bits(tp, 0xA466, (USHORT)BIT(0));
      ocp_reg_clr_bits(tp, 0xA468, (USHORT)(BIT(3) | BIT(1)));
   }

   r8152_mdio_test_and_clr_bit(tp, MII_BMCR, BMCR_PDOWN);
   r8153_aldps_en(tp, 0);
   rtl_eee_enable(tp, 0);
   r8153_phy_status(tp, PHY_STAT_LAN_ON);

   ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_PHY_PWR, PFM_PWM_SWITCH);

   switch (tp->version) {
   case RTL_VER_12:
      ocp_reg_set_bits(tp, 0xBC08, (USHORT)(BIT(3) | BIT(2)));
      sram_write_w0w1(tp, 0x8FFF, 0xFF00U, 0x0400U);

      ocp_reg_set_bits(tp, 0xACDA, 0xFF00U);
      ocp_reg_set_bits(tp, 0xACDE, 0xF000U);
      ocp_reg_write(tp, 0xAC8C, 0x0FFCU);
      ocp_reg_write(tp, 0xAC46, 0xB7B4U);
      ocp_reg_write(tp, 0xAC50, 0x0FBCU);
      ocp_reg_write(tp, 0xAC3C, 0x9240U);
      ocp_reg_write(tp, 0xAC4E, 0x0DB4U);
      ocp_reg_write(tp, 0xACC6, 0x0707U);
      ocp_reg_write(tp, 0xACC8, 0xA0D3U);
      ocp_reg_write(tp, 0xAD08, 0x0007U);

      sram2_write(tp, 0x8560, 0x19CCU);
      sram2_write(tp, 0x8562, 0x19CCU);
      sram2_write(tp, 0x8564, 0x19CCU);
      sram2_write(tp, 0x8566, 0x147DU);
      sram2_write(tp, 0x8568, 0x147DU);
      sram2_write(tp, 0x856A, 0x147DU);
      sram2_write(tp, 0x8FFE, 0x0907U);
      sram2_write(tp, 0x80D6, 0x2801U);
      sram2_write(tp, 0x80F2, 0x2801U);
      sram2_write(tp, 0x80F4, 0x6077U);
      ocp_reg_write(tp, 0xB506, 0x01E7U);

      sram2_write(tp, 0x8013, 0x0700U);
      sram2_write(tp, 0x8FB9, 0x2801U);
      sram2_write(tp, 0x8FBA, 0x0100U);
      sram2_write(tp, 0x8FBC, 0x1900U);
      sram2_write(tp, 0x8FBE, 0xE100U);
      sram2_write(tp, 0x8FC0, 0x0800U);
      sram2_write(tp, 0x8FC2, 0xE500U);
      sram2_write(tp, 0x8FC4, 0x0F00U);
      sram2_write(tp, 0x8FC6, 0xF100U);
      sram2_write(tp, 0x8FC8, 0x0400U);
      sram2_write(tp, 0x8FCA, 0xF300U);
      sram2_write(tp, 0x8FCC, 0xFD00U);
      sram2_write(tp, 0x8FCE, 0xFF00U);
      sram2_write(tp, 0x8FD0, 0xFB00U);
      sram2_write(tp, 0x8FD2, 0x0100U);
      sram2_write(tp, 0x8FD4, 0xF400U);
      sram2_write(tp, 0x8FD6, 0xFF00U);
      sram2_write(tp, 0x8FD8, 0xF600U);

      ocp_byte_set_bits(tp, MCU_TYPE_PLA, PLA_USB_CFG, (UCHAR)(EN_XG_LIP | EN_G_LIP));

      sram2_write(tp, 0x813D, 0x390EU);
      sram2_write(tp, 0x814F, 0x790EU);
      sram2_write(tp, 0x80B0, 0x0F31U);
      ocp_reg_set_bits(tp, 0xBF4C, (USHORT)BIT(1));
      ocp_reg_set_bits(tp, 0xBCCA, (USHORT)(BIT(9) | BIT(8)));
      sram2_write(tp, 0x8141, 0x320EU);
      sram2_write(tp, 0x8153, 0x720EU);
      sram2_write(tp, 0x8529, 0x050EU);
      ocp_reg_clr_bits(tp, OCP_EEE_CFG, CTAP_SHORT_EN);

      sram_write(tp, 0x816C, 0xC4A0U);
      sram_write(tp, 0x8170, 0xC4A0U);
      sram_write(tp, 0x8174, 0x04A0U);
      sram_write(tp, 0x8178, 0x04A0U);
      sram_write(tp, 0x817C, 0x0719U);
      sram_write(tp, 0x8FF4, 0x0400U);
      sram_write(tp, 0x8FF1, 0x0404U);

      ocp_reg_write(tp, 0xBF4A, 0x001BU);
      sram2_write(tp, 0x8033, 0x7C13U);
      sram2_write(tp, 0x8037, 0x7C13U);
      sram2_write(tp, 0x803B, 0xFC32U);
      sram2_write(tp, 0x803F, 0x7C13U);
      sram2_write(tp, 0x8043, 0x7C13U);
      sram2_write(tp, 0x8047, 0x7C13U);

      sram2_write(tp, 0x8145, 0x370EU);
      sram2_write(tp, 0x8157, 0x770EU);
      sram2_write(tp, 0x8169, 0x0D0AU);
      sram2_write(tp, 0x817B, 0x1D0AU);

      sram_write_w0w1(tp, 0x8217, 0xFF00U, 0x5000U);
      sram_write_w0w1(tp, 0x821A, 0xFF00U, 0x5000U);
      sram_write(tp, 0x80DA, 0x0403U);
      sram_write_w0w1(tp, 0x80DC, 0xFF00U, 0x1000U);
      sram_write(tp, 0x80B3, 0x0384U);
      sram_write(tp, 0x80B7, 0x2007U);
      sram_write_w0w1(tp, 0x80BA, 0xFF00U, 0x6C00U);
      sram_write(tp, 0x80B5, 0xF009U);
      sram_write_w0w1(tp, 0x80BD, 0xFF00U, 0x9F00U);
      sram_write(tp, 0x80C7, 0xF083U);
      sram_write(tp, 0x80DD, 0x03F0U);
      sram_write_w0w1(tp, 0x80DF, 0xFF00U, 0x1000U);
      sram_write(tp, 0x80CB, 0x2007U);
      sram_write_w0w1(tp, 0x80CE, 0xFF00U, 0x6C00U);
      sram_write(tp, 0x80C9, 0x8009U);
      sram_write_w0w1(tp, 0x80D1, 0xFF00U, 0x8000U);
      sram_write(tp, 0x80A3, 0x200AU);
      sram_write(tp, 0x80A5, 0xF0ADU);
      sram_write(tp, 0x809F, 0x6073U);
      sram_write(tp, 0x80A1, 0x000BU);
      sram_write_w0w1(tp, 0x80A9, 0xFF00U, 0xC000U);

      if (rtl_phy_patch_request(tp, 1, 1))
         return;

      ocp_reg_clr_bits(tp, 0xB896, (USHORT)BIT(0));
      ocp_reg_clr_bits(tp, 0xB892, 0xFF00U);
      ocp_reg_write(tp, 0xB88E, 0xC23EU);
      ocp_reg_write(tp, 0xB890, 0x0000U);
      ocp_reg_write(tp, 0xB88E, 0xC240U);
      ocp_reg_write(tp, 0xB890, 0x0103U);
      ocp_reg_write(tp, 0xB88E, 0xC242U);
      ocp_reg_write(tp, 0xB890, 0x0507U);
      ocp_reg_write(tp, 0xB88E, 0xC244U);
      ocp_reg_write(tp, 0xB890, 0x090BU);
      ocp_reg_write(tp, 0xB88E, 0xC246U);
      ocp_reg_write(tp, 0xB890, 0x0C0EU);
      ocp_reg_write(tp, 0xB88E, 0xC248U);
      ocp_reg_write(tp, 0xB890, 0x1012U);
      ocp_reg_write(tp, 0xB88E, 0xC24AU);
      ocp_reg_write(tp, 0xB890, 0x1416U);
      ocp_reg_set_bits(tp, 0xB896, (USHORT)BIT(0));

      rtl_phy_patch_request(tp, 0, 1);

      ocp_reg_set_bits(tp, 0xA86A, (USHORT)BIT(0));
      ocp_reg_set_bits(tp, 0xA6F0, (USHORT)BIT(0));

      ocp_reg_write(tp, 0xBFA0, 0xD70DU);
      ocp_reg_write(tp, 0xBFA2, 0x4100U);
      ocp_reg_write(tp, 0xBFA4, 0xE868U);
      ocp_reg_write(tp, 0xBFA6, 0xDC59U);
      ocp_reg_write(tp, 0xB54C, 0x3C18U);
      ocp_reg_clr_bits(tp, 0xBFA4, (USHORT)BIT(5));
      sram_set_bits(tp, 0x817D, (USHORT)BIT(12));
      break;

   case RTL_VER_13:
      /* 2.5G INRX */
      ocp_reg_w0w1(tp, 0xAC46, 0x00F0U, 0x0090U);
      ocp_reg_w0w1(tp, 0xAD30, 0x0003U, 0x0001U);
      /* fall through to VER_15 */
   case RTL_VER_15:
      /* EEE parameter */
      sram2_write(tp, 0x80F5, 0x760EU);
      sram2_write(tp, 0x8107, 0x360EU);
      sram2_write_w0w1(tp, 0x8551, 0xFF00U, 0x0800U);

      /* ADC_PGA parameter */
      ocp_reg_w0w1(tp, 0xBF00, 0xE000U, 0xA000U);
      ocp_reg_w0w1(tp, 0xBF46, 0x0F00U, 0x0300U);

      /* Green Table-PGA, 1G full viterbi */
      sram_write(tp, 0x8044, 0x2417U);
      sram_write(tp, 0x804A, 0x2417U);
      sram_write(tp, 0x8050, 0x2417U);
      sram_write(tp, 0x8056, 0x2417U);
      sram_write(tp, 0x805C, 0x2417U);
      sram_write(tp, 0x8062, 0x2417U);
      sram_write(tp, 0x8068, 0x2417U);
      sram_write(tp, 0x806E, 0x2417U);
      sram_write(tp, 0x8074, 0x2417U);
      sram_write(tp, 0x807A, 0x2417U);

      /* XG PLL */
      ocp_reg_w0w1(tp, 0xBF84, 0xE000U, 0xA000U);
      break;

   default:
      break;
   }

   ocp_reg_set_bits(tp, OCP_INTR_EN, (USHORT)INTR_SPEED_FORCE);

   if (rtl_phy_patch_request(tp, 1, 1))
      return;

   ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL4, EEE_SPDWN_EN);
   ocp_reg_w0w1(tp, OCP_DOWN_SPEED, (USHORT)(EN_EEE_100 | EN_EEE_1000), (USHORT)EN_10M_CLKDIV);
   tp->ups_info._10m_ckdiv = 1;
   tp->ups_info.eee_plloff_100 = 0;
   tp->ups_info.eee_plloff_giga = 0;

   ocp_reg_clr_bits(tp, OCP_POWER_CFG, EEE_CLKDIV_EN);
   tp->ups_info.eee_ckdiv = 0;

   rtl_phy_patch_request(tp, 0, 1);

   rtl_green_en(tp, tp->green_eth);
   ocp_reg_clr_bits(tp, 0xA428, (USHORT)BIT(9));
   ocp_reg_clr_bits(tp, 0xA5EA, (USHORT)BIT(0));
   tp->ups_info.lite_mode = 0;

   if (tp->eee_en)
      rtl_eee_enable(tp, 1);

   r8153_aldps_en(tp, 1);
   r8152b_enable_fc(tp);
   tp->phy_reset = 1;
}

/* ---- PHY speed / auto-negotiation --------------------------------------------------- */
int r8152_set_speed(r8152_t *tp)
{
   USHORT bmcr, orig, new1;
   ULONG adv = tp->advertising;
   int i;

   if (tp->inaccessible)
      return -1;

   orig = r8152_mdio_read(tp, MII_ADVERTISE);
   new1 = (USHORT)(orig & ~(ADVERTISE_10HALF | ADVERTISE_10FULL |
                            ADVERTISE_100HALF | ADVERTISE_100FULL));
   if (adv & RTL_ADVERTISED_10_HALF)  new1 |= ADVERTISE_10HALF;
   if (adv & RTL_ADVERTISED_10_FULL)  new1 |= ADVERTISE_10FULL;
   if (adv & RTL_ADVERTISED_100_HALF) new1 |= ADVERTISE_100HALF;
   if (adv & RTL_ADVERTISED_100_FULL) new1 |= ADVERTISE_100FULL;
   if (orig != new1)
      r8152_mdio_write(tp, MII_ADVERTISE, new1);

   orig = r8152_mdio_read(tp, MII_CTRL1000);
   new1 = (USHORT)(orig & ~(ADVERTISE_1000FULL | ADVERTISE_1000HALF));
   if (adv & RTL_ADVERTISED_1000_FULL)
      new1 |= ADVERTISE_1000FULL;
   if (orig != new1)
      r8152_mdio_write(tp, MII_CTRL1000, new1);

   if (tp->support_2500full) {
      orig = ocp_reg_read(tp, OCP_10GBT_CTRL);
      new1 = (USHORT)(orig & ~(MDIO_AN_10GBT_CTRL_ADV2_5G |
                               MDIO_AN_10GBT_CTRL_ADV5G |
                               MDIO_AN_10GBT_CTRL_ADV10G));
      if (adv & RTL_ADVERTISED_2500_FULL)
         new1 |= MDIO_AN_10GBT_CTRL_ADV2_5G;
      if (orig != new1)
         ocp_reg_write(tp, OCP_10GBT_CTRL, new1);
   }

   bmcr = BMCR_ANENABLE | BMCR_ANRESTART;
   if (tp->phy_reset) {
      tp->phy_reset = 0;
      bmcr |= BMCR_RESET;
   }
   r8152_mdio_write(tp, MII_BMCR, bmcr);

   if (bmcr & BMCR_RESET) {
      for (i = 0; i < 50; i++) {
         usb_mdelay(20);
         if ((r8152_mdio_read(tp, MII_BMCR) & BMCR_RESET) == 0)
            break;
      }
   }
   return 0;
}

/* ---- MAC address discovery and programming ------------------------------------------ */
static int mac_valid(const UCHAR *m)
{
   USHORT i;
   UCHAR z = 0, f = 0xFF;

   for (i = 0; i < 6; i++) {
      z |= m[i];
      f &= m[i];
   }
   return (z != 0 && f != 0xFF && !(m[0] & 1));
}

int r8152_determine_mac(r8152_t *tp, UCHAR *mac_out)
{
   UCHAR buf[8];

   if (g_cfg_mac_set && mac_valid(g_cfg_mac)) {
      rt_movmem(mac_out, g_cfg_mac, 6);
      return 0;
   }

   rt_setmem(buf, 0, sizeof(buf));
   if (pla_ocp_read(tp, PLA_BACKUP, 8, buf) >= 0 && mac_valid(buf)) {
      rt_movmem(mac_out, buf, 6);
      return 0;
   }

   rt_setmem(buf, 0, sizeof(buf));
   if (pla_ocp_read(tp, PLA_IDR, 8, buf) >= 0 && mac_valid(buf)) {
      rt_movmem(mac_out, buf, 6);
      return 0;
   }

   /* Deterministic locally-administered fallback if eFuse/backup is blank */
   mac_out[0] = 0x02;
   mac_out[1] = 0xE0;
   mac_out[2] = 0x4C;
   mac_out[3] = 0x81;
   mac_out[4] = 0x56;
   mac_out[5] = 0x01;
   return 0;
}

int r8152_hw_set_mac(r8152_t *tp, const UCHAR *mac)
{
   UCHAR tmp[8];

   if (tp->inaccessible || !mac_valid(mac))
      return -1;

   rt_setmem(tmp, 0, sizeof(tmp));
   rt_movmem(tmp, mac, 6);

   ocp_write_byte(tp, MCU_TYPE_PLA, PLA_CRWECR, CRWECR_CONFIG);
   pla_ocp_write(tp, PLA_IDR, BYTE_EN_SIX_BYTES, 8, tmp);
   ocp_write_byte(tp, MCU_TYPE_PLA, PLA_CRWECR, CRWECR_NORAML);
   return 0;
}

/* ---- RX filter and multicast hash table (PLA_MAR / PLA_RCR) ------------------------- */
void r8152_hw_set_rx_mode(r8152_t *tp)
{
   ULONG mc_filter[2];
   ULONG tmp[2];
   ULONG ocp_data;
   WORD  flt = ndis_get_filter();
   UCHAR mcs[MAX_MC_ADDRS][6];
   USHORT n_mc, i;

   if (tp->inaccessible)
      return;

   ocp_data = ocp_read_dword(tp, MCU_TYPE_PLA, PLA_RCR);
   ocp_data &= ~RCR_ACPT_ALL;

   mc_filter[0] = 0UL;
   mc_filter[1] = 0UL;

   if (flt & PACK_FILTER_PROMISCS) {
      ocp_data |= RCR_AAP | RCR_APM | RCR_AM | RCR_AB;
      mc_filter[0] = 0xFFFFFFFFUL;
      mc_filter[1] = 0xFFFFFFFFUL;
   } else {
      if (flt & PACK_FILTER_DIRECT_MC)
         ocp_data |= RCR_APM;
      if (flt & PACK_FILTER_BROADCAST)
         ocp_data |= RCR_AB;
      if (flt == 0)
         ocp_data |= RCR_APM | RCR_AB;

      n_mc = ndis_get_mclist(mcs, MAX_MC_ADDRS);
      if (n_mc > 0 && (flt & PACK_FILTER_DIRECT_MC)) {
         ocp_data |= RCR_AM;
         for (i = 0; i < n_mc; i++) {
            ULONG bit_nr = r8152_ether_crc(mcs[i], ETH_ALEN) >> 26;
            mc_filter[bit_nr >> 5] |= (1UL << (bit_nr & 31UL));
         }
      }
   }

   tmp[0] = r8152_swab32(mc_filter[1]);
   tmp[1] = r8152_swab32(mc_filter[0]);

   pla_ocp_write(tp, PLA_MAR, BYTE_EN_DWORD, (USHORT)sizeof(tmp), tmp);
   ocp_write_dword(tp, MCU_TYPE_PLA, PLA_RCR, ocp_data);
}

/* ---- Link-speed-dependent MAC register tuning --------------------------------------- */
void r8152_apply_link_speed(r8152_t *tp, USHORT speed)
{
   USHORT eff = (speed & PHYSTAT_LINK_STATUS) ? speed : (USHORT)(PHYSTAT_2500BPS | PHYSTAT_FULL_DUP);

   if (eff & PHYSTAT_10BPS)
      rtl_eee_plus_en(tp, 1);
   else
      rtl_eee_plus_en(tp, 0);

   rtl_set_ifg(tp, eff);

   if (eff & PHYSTAT_2500BPS)
      ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL4, IDLE_SPDWN_EN);
   else
      ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL4, IDLE_SPDWN_EN);

   if (tp->version < RTL_VER_12) {
      if (eff & PHYSTAT_1000BPS)
         ocp_write_word(tp, MCU_TYPE_PLA, PLA_EEE_TXTWSYS, 0x0011U);
      else if (eff & PHYSTAT_500BPS)
         ocp_write_word(tp, MCU_TYPE_PLA, PLA_EEE_TXTWSYS, 0x003DU);
   }

   if (tp->udev && tp->udev->usbSpeed == R8152_USB_SPEED_HIGH) {
      if (is_flow_control(eff))
         ocp_word_w0w1(tp, MCU_TYPE_USB, USB_L1_CTRL, 0x000FU, 0x000FU);
      else
         ocp_word_w0w1(tp, MCU_TYPE_USB, USB_L1_CTRL, 0x000FU, 0x0001U);
   }
}

/* ---- rtl8156_up / rtl8156_down / rtl8156_enable / rtl8156_disable ------------------- */
void rtl8156_up(r8152_t *tp)
{
   if (tp->inaccessible)
      return;

   r8153b_u1u2en(tp, 0);
   r8153_u2p3en(tp, 0);
   r8153_aldps_en(tp, 0);

   rxdy_gated_en(tp, 1);
   r8153_teredo_off(tp);

   ocp_dword_clr_bits(tp, MCU_TYPE_PLA, PLA_RCR, RCR_ACPT_ALL);

   rtl8152_nic_reset(tp);
   rtl_reset_bmu(tp);

   ocp_byte_clr_bits(tp, MCU_TYPE_PLA, PLA_OOB_CTRL, NOW_IS_OOB);
   ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_SFF_STS_7, MCU_BORW_EN);

   /* Disable hardware VLAN tag stripping so 802.1Q frames stay intact for OS/2 */
   rtl_rx_vlan_en(tp, 0);

   rtl8156_change_mtu(tp);

   if (tp->version == RTL_TEST_01 || tp->version == RTL_VER_10 || tp->version == RTL_VER_11)
      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_BMU_CONFIG, (USHORT)ACT_ODMA);

   /* Share FIFO settings */
   ocp_word_w0w1(tp, MCU_TYPE_PLA, PLA_RXFIFO_FULL, RXFIFO_FULL_MASK, 0x0008U);
   ocp_word_clr_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL3, (USHORT)PLA_MCU_SPDWN_EN);
   ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_SPEED_OPTION, (USHORT)(RG_PWRDN_EN | ALL_SPEED_OFF));

   ocp_write_dword(tp, MCU_TYPE_USB, USB_RX_BUF_TH, 0x00600400UL);

   r8153_aldps_en(tp, 1);
}

static int rtl_enable(r8152_t *tp)
{
   r8152b_reset_packet_filter(tp);
   ocp_byte_set_bits(tp, MCU_TYPE_PLA, PLA_CR, CR_RE | CR_TE);
   r8153b_rx_agg_chg_indicate(tp);
   rxdy_gated_en(tp, 0);
   return 0;
}

int rtl8156_enable(r8152_t *tp)
{
   USHORT speed;

   if (tp->inaccessible)
      return -1;

   if (tp->version < RTL_VER_12)
      r8156_fc_parameter(tp);

   if (tp->version >= RTL_VER_12 && tp->version <= RTL_VER_15)
      ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_RX_AGGR_NUM, RX_AGGR_NUM_MASK);

   r8153_set_rx_early_timeout(tp);
   r8153_set_rx_early_size(tp);

   speed = rtl8152_get_speed(tp);
   r8152_apply_link_speed(tp, speed);

   ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_FW_TASK, (USHORT)FC_PATCH_TASK);
   usb_mdelay(2);
   ocp_word_set_bits(tp, MCU_TYPE_USB, USB_FW_TASK, (USHORT)FC_PATCH_TASK);

   return rtl_enable(tp);
}

static void rtl_disable(r8152_t *tp)
{
   int i;

   if (tp->inaccessible)
      return;

   ocp_dword_clr_bits(tp, MCU_TYPE_PLA, PLA_RCR, RCR_ACPT_ALL);
   rxdy_gated_en(tp, 1);

   for (i = 0; i < 100; i++) {
      if (tp->inaccessible)
         break;
      if ((ocp_read_byte(tp, MCU_TYPE_PLA, PLA_OOB_CTRL) & FIFO_EMPTY) == FIFO_EMPTY)
         break;
      usb_mdelay(2);
   }

   for (i = 0; i < 100; i++) {
      if (tp->inaccessible)
         break;
      if (ocp_read_word(tp, MCU_TYPE_PLA, PLA_TCR0) & TCR0_TX_EMPTY)
         break;
      usb_mdelay(2);
   }

   usb_rx_cancel(tp->udev);
   rtl8152_nic_reset(tp);
}

void rtl8153_disable(r8152_t *tp)
{
   r8153_aldps_en(tp, 0);
   rtl_disable(tp);
   rtl_reset_bmu(tp);
   r8153_aldps_en(tp, 1);
}

void rtl8156_disable(r8152_t *tp)
{
   ocp_write_word(tp, MCU_TYPE_PLA, PLA_RX_FIFO_FULL, 0);
   ocp_write_word(tp, MCU_TYPE_PLA, PLA_RX_FIFO_EMPTY, 0);
   rtl8153_disable(tp);
}

void rtl8156_down(r8152_t *tp)
{
   if (tp->inaccessible)
      return;

   ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_MAC_PWR_CTRL3, (USHORT)PLA_MCU_SPDWN_EN);
   r8153b_u1u2en(tp, 0);
   r8153_u2p3en(tp, 0);
   r8153b_power_cut_en(tp, 0);
   r8153_aldps_en(tp, 0);

   ocp_byte_clr_bits(tp, MCU_TYPE_PLA, PLA_OOB_CTRL, NOW_IS_OOB);

   ocp_write_word(tp, MCU_TYPE_PLA, PLA_RXFIFO_FULL, 64 / 16);
   ocp_write_word(tp, MCU_TYPE_PLA, PLA_RX_FIFO_FULL, 1024 / 16);
   ocp_write_word(tp, MCU_TYPE_PLA, PLA_RX_FIFO_EMPTY, 4096 / 16);

   rtl_disable(tp);
   rtl_reset_bmu(tp);

   ocp_write_word(tp, MCU_TYPE_PLA, PLA_RMS, 1522);
   ocp_write_byte(tp, MCU_TYPE_PLA, PLA_MTPS, MTPS_DEFAULT);

   ocp_write_word(tp, MCU_TYPE_PLA, PLA_TEREDO_WAKE_BASE, 0x00FFU);
   ocp_byte_set_bits(tp, MCU_TYPE_PLA, PLA_OOB_CTRL, NOW_IS_OOB);
   ocp_word_set_bits(tp, MCU_TYPE_PLA, PLA_SFF_STS_7, MCU_BORW_EN);
   rtl_rx_vlan_en(tp, 1);
   rxdy_gated_en(tp, 0);
   ocp_dword_set_bits(tp, MCU_TYPE_PLA, PLA_RCR, RCR_APM | RCR_AM | RCR_AB);
   r8153_aldps_en(tp, 1);
}

void rtl8153_unload(r8152_t *tp)
{
   if (tp->inaccessible)
      return;
   r8153_power_cut_en(tp, 0);
}
