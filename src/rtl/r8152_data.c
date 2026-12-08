/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * r8152_data.c - Lifecycle, link state management, and USB RX/TX Ethernet packet
 * framing for the OS/2 Realtek RTL8156 driver.
 */
#include "r8152.h"
#include "ndis.h"

/* Compile-time verification of RTL8152/RTL8156 hardware descriptor sizes */
typedef char r8152_chk_txdesc[(sizeof(r8152_tx_desc_t) == 8) ? 1 : -1];
typedef char r8152_chk_rxdesc[(sizeof(r8152_rx_desc_t) == 24) ? 1 : -1];

r8152_t g_r8152;
UCHAR   g_mymac[6] = { 0x02, 0xE0, 0x4C, 0x81, 0x56, 0x01 };
int     g_hw_ready;
int     g_hw_failed;
USHORT  g_bringup_step;

/* Task-time hardware control mutex (protects multi-step chip init/filter/link changes) */
#define EVT_CTRL_LOCK 0x52383105UL
static UCHAR  g_ctrl_lock;
static USHORT g_ctrl_wait;

static void ctrl_lock(void)
{
   while (rt_tas(&g_ctrl_lock)) {
      rt_atomic_inc(&g_ctrl_wait);
      KernBlock(EVT_CTRL_LOCK, 20UL, KEE_BLOCK_NOSIGNALS, NULL, NULL);
      rt_atomic_dec(&g_ctrl_wait);
   }
}

static void ctrl_unlock(void)
{
   g_ctrl_lock = 0;
   if (g_ctrl_wait)
      KernWakeup(EVT_CTRL_LOCK, 0UL, NULL, 0UL);
}

void r8152_init_state(void)
{
   rt_setmem(&g_r8152, 0, (USHORT)sizeof(g_r8152));
   g_r8152.ocp_base = 0xFFFFU;
   g_hw_ready  = 0;
   g_hw_failed = 0;
}

static void update_link_fields(r8152_t *tp, USHORT phystat)
{
   ULONG bps = 1000000000UL;

   tp->last_phystatus = phystat;
   tp->link_up        = (phystat & PHYSTAT_LINK_STATUS) ? 1 : 0;
   tp->full_duplex    = (phystat & PHYSTAT_FULL_DUP) ? 1 : 0;

   if (!tp->link_up) {
      tp->link_speed_mbps = 0;
      return;
   }

   if (phystat & PHYSTAT_2500BPS) {
      tp->link_speed_mbps = 2500;
      bps = 2500000000UL;
   } else if (phystat & PHYSTAT_1000BPS) {
      tp->link_speed_mbps = 1000;
      bps = 1000000000UL;
   } else if (phystat & PHYSTAT_100BPS) {
      tp->link_speed_mbps = 100;
      bps = 100000000UL;
   } else if (phystat & PHYSTAT_10BPS) {
      tp->link_speed_mbps = 10;
      bps = 10000000UL;
   } else {
      tp->link_speed_mbps = 1000;
      bps = 1000000000UL;
   }
   ndis_set_link_speed(bps);
}

static int bringup_locked(void)
{
   r8152_t *tp = &g_r8152;
   UCHAR ver;

   if (g_hw_ready)
      return 0;
   if (!g_usbdev.attached || g_hw_failed)
      return -1;

   rt_setmem(tp, 0, (USHORT)sizeof(*tp));
   tp->udev      = &g_usbdev;
   tp->ocp_base  = 0xFFFFU;
   tp->rx_buf_sz = g_usb_rx_size ? g_usb_rx_size : USB_RXBUF;

   g_bringup_step = 1;
   usb_probe_vendor_config(&g_usbdev);

   g_bringup_step = 2;
   if (usb_set_configuration(&g_usbdev, g_usbdev.configValue) != 0) {
      g_hw_failed = 1;
      return -1;
   }
   usb_mdelay(10);

   g_bringup_step = 3;
   ver = r8152_detect_version(tp);
   if (ver == RTL_VER_UNKNOWN) {
      g_hw_failed = 1;
      return -1;
   }
   tp->version = ver;

   /* Capabilities per Linux rtl_ops_init() */
   switch (ver) {
   case RTL_TEST_01:
   case RTL_VER_10:
      tp->support_2500full = 1;
      tp->eee_en           = 0;
      break;
   case RTL_VER_11:
      tp->support_2500full = 1;
      tp->eee_en           = g_cfg_eee ? 1 : 0;
      tp->eee_adv          = MDIO_EEE_1000T | MDIO_EEE_100TX;
      tp->eee_adv2         = MDIO_EEE_2_5GT;
      break;
   case RTL_VER_12:
   case RTL_VER_13:
      tp->support_2500full = 1;
      tp->eee_en           = g_cfg_eee ? 1 : 0;
      tp->eee_adv          = MDIO_EEE_1000T | MDIO_EEE_100TX;
      tp->eee_adv2         = MDIO_EEE_2_5GT;
      break;
   case RTL_VER_15:
      tp->support_2500full = 0;
      tp->eee_en           = g_cfg_eee ? 1 : 0;
      tp->eee_adv          = MDIO_EEE_1000T | MDIO_EEE_100TX;
      tp->eee_adv2         = MDIO_EEE_2_5GT;
      break;
   default:
      g_hw_failed = 1;
      return -1;
   }

   /* Configure advertised speeds (honoring optional PROTOCOL.INI SPEED=) */
   tp->advertising = RTL_ADVERTISED_10_HALF | RTL_ADVERTISED_10_FULL |
                     RTL_ADVERTISED_100_HALF | RTL_ADVERTISED_100_FULL |
                     RTL_ADVERTISED_1000_FULL;
   if (tp->support_2500full && g_usbdev.usbSpeed >= R8152_USB_SPEED_SUPER)
      tp->advertising |= RTL_ADVERTISED_2500_FULL;

   if (g_cfg_speed == 10)
      tp->advertising = RTL_ADVERTISED_10_HALF | RTL_ADVERTISED_10_FULL;
   else if (g_cfg_speed == 100)
      tp->advertising = RTL_ADVERTISED_10_HALF | RTL_ADVERTISED_10_FULL |
                        RTL_ADVERTISED_100_HALF | RTL_ADVERTISED_100_FULL;
   else if (g_cfg_speed == 1000)
      tp->advertising &= ~RTL_ADVERTISED_2500_FULL;

   /* Run Linux probe init sequence: init -> hw_phy_cfg -> set_speed -> mac -> up */
   g_bringup_step = 4;
   r8156_init(tp);
   if (tp->inaccessible) {
      g_hw_failed = 1;
      return -1;
   }

   g_bringup_step = 5;
   if (ver >= RTL_VER_12)
      r8156b_hw_phy_cfg(tp);
   else
      r8156_hw_phy_cfg(tp);

   r8152_set_speed(tp);

   r8152_determine_mac(tp, g_mymac);
   r8152_hw_set_mac(tp, g_mymac);
   ndis_set_mac(g_mymac);

   g_bringup_step = 6;
   rtl8156_up(tp);
   if (tp->inaccessible) {
      g_hw_failed = 1;
      return -1;
   }

   tp->mac_up      = 1;
   tp->mac_enabled = 0;
   g_hw_ready      = 1;
   g_bringup_step  = 7;
   return 0;
}

int r8152_early_bringup(void)
{
   int rc;

   ctrl_lock();
   rc = bringup_locked();
   ctrl_unlock();
   return rc;
}

int r8152_open_adapter(void)
{
   r8152_t *tp = &g_r8152;
   USHORT bmsr, phystat;
   int i;

   ctrl_lock();
   if (!g_usbdev.attached) {
      ctrl_unlock();
      return -1;
   }
   if (!g_hw_ready) {
      if (bringup_locked() != 0) {
         ctrl_unlock();
         return -1;
      }
   }
   if (!tp->mac_up) {
      rtl8156_up(tp);
      tp->mac_up = 1;
   }
   if (!tp->mac_enabled) {
      /* Wait briefly (up to 2 s) for PHY auto-negotiation if link is coming up */
      for (i = 0; i < 20; i++) {
         bmsr = r8152_mdio_read(tp, MII_BMSR);
         if (bmsr & BMSR_LSTATUS)
            break;
         if (!g_usbdev.attached || tp->inaccessible)
            break;
         usb_mdelay(100);
      }
      phystat = rtl8152_get_speed(tp);
      update_link_fields(tp, phystat);

      rtl8156_enable(tp);
      r8152_hw_set_rx_mode(tp);
      tp->mac_enabled = 1;
   }
   if (!g_rx_run && g_usbdev.attached) {
      g_rx_err = 0;
      usb_rx_start(&g_usbdev, g_usbdev.epBulkIn);
   }
   ctrl_unlock();
   return 0;
}

void r8152_close_adapter(void)
{
   r8152_t *tp = &g_r8152;

   ctrl_lock();
   usb_rx_cancel(&g_usbdev);
   if (g_hw_ready && g_usbdev.attached && !tp->inaccessible) {
      if (tp->mac_enabled) {
         if (tp->version < RTL_VER_12)
            rtl8156_disable(tp);
         else
            rtl8153_disable(tp);
         tp->mac_enabled = 0;
      }
      if (tp->mac_up) {
         rtl8156_down(tp);
         tp->mac_up = 0;
      }
   }
   tp->link_up = 0;
   tp->link_speed_mbps = 0;
   ctrl_unlock();
}

void r8152_reset_mac(void)
{
   ctrl_lock();
   usb_rx_cancel(&g_usbdev);
   usb_tx_reset();
   g_hw_ready  = 0;
   g_hw_failed = 0;
   g_r8152.mac_up = 0;
   g_r8152.mac_enabled = 0;
   g_r8152.inaccessible = 0;
   ctrl_unlock();

   if (g_usbdev.attached && ndis_is_open())
      r8152_open_adapter();
}

/* Called from USBD DETDEV callback (must NOT block!) */
void r8152_on_detach(void)
{
   g_r8152.inaccessible = 1;
   g_r8152.mac_up       = 0;
   g_r8152.mac_enabled  = 0;
   g_r8152.link_up      = 0;
   g_r8152.link_speed_mbps = 0;
   g_hw_ready           = 0;
   g_hw_failed          = 0;
}

void r8152_shutdown(void)
{
   r8152_t *tp = &g_r8152;

   ctrl_lock();
   usb_rx_cancel(&g_usbdev);
   if (g_hw_ready && g_usbdev.attached && !tp->inaccessible) {
      if (tp->mac_up) {
         rtl8156_down(tp);
         tp->mac_up = 0;
         tp->mac_enabled = 0;
      }
      rtl8153_unload(tp);
   }
   usb_unregister_client();
   ctrl_unlock();
}

int r8152_set_station_addr(const UCHAR *mac)
{
   int rc = 0;

   ctrl_lock();
   if (g_hw_ready && g_usbdev.attached && !g_r8152.inaccessible)
      rc = r8152_hw_set_mac(&g_r8152, mac);
   ctrl_unlock();
   return rc;
}

void r8152_update_rx_mode(void)
{
   ctrl_lock();
   if (g_hw_ready && g_usbdev.attached && !g_r8152.inaccessible)
      r8152_hw_set_rx_mode(&g_r8152);
   ctrl_unlock();
}

void r8152_poll_link(void)
{
   r8152_t *tp = &g_r8152;
   USHORT old_stat, new_stat;

   if (!g_usbdev.attached)
      return;

   usb_tx_reclaim();

   ctrl_lock();
   if (!g_hw_ready && !g_hw_failed) {
      ctrl_unlock();
      r8152_open_adapter();
      return;
   }
   if (!g_hw_ready || tp->inaccessible) {
      ctrl_unlock();
      return;
   }

   old_stat = tp->last_phystatus;
   new_stat = rtl8152_get_speed(tp);
   update_link_fields(tp, new_stat);

   if (new_stat != old_stat && (new_stat & PHYSTAT_LINK_STATUS)) {
      r8152_apply_link_speed(tp, new_stat);
      ocp_word_clr_bits(tp, MCU_TYPE_USB, USB_FW_TASK, (USHORT)FC_PATCH_TASK);
      usb_mdelay(2);
      ocp_word_set_bits(tp, MCU_TYPE_USB, USB_FW_TASK, (USHORT)FC_PATCH_TASK);
   }
   if (!g_rx_run && tp->mac_enabled && g_usbdev.attached) {
      g_rx_err = 0;
      usb_rx_start(&g_usbdev, g_usbdev.epBulkIn);
   }
   ctrl_unlock();
}

/* ---- Fast path: TX and RX framing --------------------------------------------------- */
int r8152_tx_ready(void)
{
   return (g_usbdev.attached && g_hw_ready && g_r8152.mac_enabled && !g_r8152.inaccessible);
}

int r8152_tx_slot(USHORT slot, USHORT eth_len)
{
   UCHAR *buf = usb_tx_buf(slot);
   r8152_tx_desc_t *desc = (r8152_tx_desc_t *)buf;

   if (eth_len < ETH_ZLEN) {
      rt_setmem(buf + TX_ETH_OFF + eth_len, 0, (USHORT)(ETH_ZLEN - eth_len));
      eth_len = ETH_ZLEN;
   }

   desc->opts1 = (ULONG)eth_len | TX_FS | TX_LS;
   desc->opts2 = 0UL;

   return usb_tx_submit(&g_usbdev, g_usbdev.epBulkOut, slot, (USHORT)(sizeof(r8152_tx_desc_t) + eth_len));
}

/* Called in USBD PRCIRQ completion context (non-blocking) for each Bulk-IN transfer */
void r8152_rx_feed(const UCHAR *buf, USHORT len)
{
   ULONG offset = 0UL;

   while (offset + (ULONG)sizeof(r8152_rx_desc_t) <= (ULONG)len) {
      const r8152_rx_desc_t *desc = (const r8152_rx_desc_t *)(buf + offset);
      ULONG pkt_len = desc->opts1 & RX_LEN_MASK;
      ULONG frame_len;
      USHORT h;
      UCHAR *dst;

      if (pkt_len < ETH_ZLEN)
         break;
      if (offset + (ULONG)sizeof(r8152_rx_desc_t) + pkt_len > (ULONG)len)
         break;

      frame_len = pkt_len - ETH_FCS_LEN;
      if (frame_len >= ETH_HLEN && frame_len <= MAX_FRAME_SIZE) {
         dst = ndis_rx_get(&h);
         if (dst) {
            rt_movmem(dst, buf + offset + sizeof(r8152_rx_desc_t), (USHORT)frame_len);
            ndis_rx_put(h, (USHORT)frame_len);
         }
      }

      /* Next aggregated RX descriptor is 8-byte aligned after current frame + FCS */
      offset = (offset + (ULONG)sizeof(r8152_rx_desc_t) + pkt_len + 7UL) & ~7UL;
   }
   ndis_rx_flush();
}
