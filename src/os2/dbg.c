/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * dbg.c - Status readout (\DEV\R8152$ READ) and lightweight debug command channel
 * (\DEV\R8152$ WRITE) for the OS/2 Realtek RTL8156 USB Ethernet driver.
 *
 * Reading \DEV\R8152$ (e.g. "type \dev\r8152$") refreshes link status and outputs a
 * concise human-readable diagnostic summary (hardware revision, USB speed/endpoints,
 * MAC address, link speed/duplex, NDIS and USB packet counters).
 */
#include "drv.h"
#include "ndis.h"
#include "r8152.h"

static char g_out[2048];
static USHORT g_out_len;
static char g_cmd[72];

void dbg_init(void)
{
   g_out_len = 0;
}

static void putc_out(char c)
{
   if (g_out_len < sizeof(g_out) - 1)
      g_out[g_out_len++] = c;
}

static void puts_out(const char *s)
{
   while (*s)
      putc_out(*s++);
}

static void puthex_out(ULONG v, USHORT digits)
{
   static const char hx[] = "0123456789ABCDEF";
   USHORT i;

   for (i = digits; i > 0; i--)
      putc_out(hx[(v >> ((i - 1) * 4)) & 0x0FUL]);
}

static void putdec_out(ULONG v)
{
   char buf[12];
   USHORT n = 0;

   if (v == 0) {
      putc_out('0');
      return;
   }
   while (v && n < sizeof(buf)) {
      buf[n++] = (char)('0' + (v % 10UL));
      v /= 10UL;
   }
   while (n > 0)
      putc_out(buf[--n]);
}

static void putmac_out(const UCHAR *m)
{
   USHORT i;

   for (i = 0; i < 6; i++) {
      if (i) putc_out(':');
      puthex_out(m[i], 2);
   }
}

static const char *usb_speed_str(UCHAR spd)
{
   if (spd == R8152_USB_SPEED_SUPER) return "USB 3.0 SuperSpeed";
   if (spd == R8152_USB_SPEED_HIGH)  return "USB 2.0 High-Speed";
   return "USB 1.1 Full-Speed";
}

USHORT r8152_dbg_read(ULONG phys, USHORT max_len)
{
   ULONG rx_pkt, rx_bytes, tx_pkt, tx_bytes, rx_nobuf, tx_err;
   USHORT n;
   void *dst;

   if (max_len == 0)
      return 0;

   if (g_usbdev.attached) {
      if (!g_hw_ready && !g_hw_failed)
         r8152_open_adapter();
      else if (g_hw_ready)
         r8152_poll_link();
   }

   ndis_get_stats(&rx_pkt, &rx_bytes, &tx_pkt, &tx_bytes, &rx_nobuf, &tx_err);

   g_out_len = 0;
   puts_out("R8152 OS/2 Driver " DRV_VERSION " (" DRV_BUILD ")\r\n");
   puts_out("USB: ");
   if (!g_usbdev.attached) {
      puts_out("not attached\r\n");
   } else {
      puthex_out(g_usbdev.idVendor, 4); putc_out(':'); puthex_out(g_usbdev.idProduct, 4);
      puts_out(" ctrl="); putdec_out(g_usbdev.ctrlId);
      puts_out(" addr="); putdec_out(g_usbdev.devAddr);
      puts_out(" port="); putdec_out(g_usbdev.portNum);
      puts_out(" "); puts_out(usb_speed_str(g_usbdev.usbSpeed));
      puts_out(" (in="); putdec_out(g_usbdev.epBulkIn); putc_out('/'); putdec_out(g_usbdev.epBulkInMps);
      puts_out(" out="); putdec_out(g_usbdev.epBulkOut); putc_out('/'); putdec_out(g_usbdev.epBulkOutMps);
      puts_out(" cfg="); putdec_out(g_usbdev.configValue);
      puts_out(" alt="); putdec_out(g_usbdev.usbdAltIntf);
      puts_out(")\r\n");
   }

   puts_out("HW : ");
   puts_out(r8152_version_name(g_r8152.version));
   puts_out(" (ver_reg=0x"); puthex_out(g_r8152.hw_ver_reg, 4);
   puts_out(") ready="); putdec_out(g_hw_ready ? 1 : 0);
   puts_out(" fail="); putdec_out(g_hw_failed ? 1 : 0);
   puts_out(" MAC="); putmac_out(g_mymac);
   puts_out("\r\n");

   puts_out("LNK: ");
   if (g_r8152.link_up) {
      puts_out("UP ");
      putdec_out(g_r8152.link_speed_mbps);
      puts_out(" Mbps ");
      puts_out(g_r8152.full_duplex ? "Full-Duplex" : "Half-Duplex");
   } else {
      puts_out("DOWN");
   }
   puts_out(" (phystat=0x"); puthex_out(g_r8152.last_phystatus, 4);
   puts_out(" rx_run="); putdec_out(g_rx_run);
   puts_out(" rx_buf="); putdec_out(g_usb_rx_size / 1024UL); putc_out('K');
   puts_out(" filter=0x"); puthex_out(ndis_get_filter(), 4);
   puts_out(")\r\n");

   puts_out("RX : pkts="); putdec_out(rx_pkt);
   puts_out(" bytes="); putdec_out(rx_bytes);
   puts_out(" nobuf="); putdec_out(rx_nobuf);
   puts_out(" urb_done="); putdec_out(g_rx_done_cnt);
   puts_out(" urb_err="); putdec_out(g_rx_errtot);
   puts_out("\r\n");

   puts_out("TX : pkts="); putdec_out(tx_pkt);
   puts_out(" bytes="); putdec_out(tx_bytes);
   puts_out(" err="); putdec_out(tx_err);
   puts_out(" full="); putdec_out(ndis_stat(5));
   puts_out(" q="); putdec_out(usb_tx_qdepth());
   putc_out('/'); putdec_out(USB_TXQ_SLOTS);
   puts_out(" urb="); putdec_out(g_tx_busy);
   putc_out('/'); putdec_out(USB_TXAGG_SLOTS);
   puts_out(" sub="); putdec_out(g_tx_sub_cnt);
   puts_out(" cmp="); putdec_out(g_tx_cmp_cnt);
   puts_out(" reclaim="); putdec_out(g_tx_reclaims);
   puts_out("\r\n");

   /* Show extended USB/CHKSERV diagnostics automatically if not attached or bringup failed */
   if (!g_usbdev.attached || g_hw_failed || !g_rx_run) {
      puts_out("DBG: ic="); putdec_out(g_initcomplete_cnt);
      puts_out(" reg=0x"); puthex_out(g_usb_reg_rc, 4);
      puts_out(" cb="); putdec_out(usb_ep_info(64));
      puts_out(" chk="); putdec_out(g_usb_chk_cnt);
      puts_out(" det="); putdec_out(g_usb_det_cnt);
      puts_out(" ndis="); putdec_out(ndis_is_registered());
      putc_out('/'); puthex_out(ndis_get_status(), 2);
      puts_out("\r\n");

      puts_out("CFG: val="); putdec_out(g_usbdev.configValue);
      puts_out(" pcfg="); putdec_out(g_usb_probe_cfg);
      puts_out(" sc1=0x"); puthex_out(g_usb_setconf_rc, 4);
      puts_out(" sc3=0x"); puthex_out(g_usb_sc3_rc, 4);
      puts_out(" cb=0x"); puthex_out(g_usb_sc_cb, 2);
      puts_out(" ep0si=0x"); puthex_out(g_usb_ep0si_rc, 4);
      puts_out(" ep0sc=0x"); puthex_out(g_usb_ep0sc_rc, 4);
      puts_out(" step="); putdec_out(g_bringup_step);
      puts_out(" rx_rc=0x"); puthex_out(usb_ep_info(12), 4);
      puts_out(" tx_rc=0x"); puthex_out(g_tx_lastrc, 4);
      puts_out("\r\n");

      if (!g_usbdev.attached && g_usb_chk_logged > 0) {
         USHORT i;
         for (i = 0; i < g_usb_chk_logged && i < USB_CHK_LOG_MAX; i++) {
            const usb_chk_entry_t *e = &g_usb_chk_log[i];
            puts_out("CHK["); putdec_out(i); puts_out("]: ");
            puthex_out(e->vid, 4); putc_out(':'); puthex_out(e->pid, 4);
            puts_out(" bcd="); puthex_out(e->bcdUSB, 4);
            puts_out(" ncfg="); putdec_out(e->bNumCfg);
            puts_out(" di="); putdec_out(e->diCfg); putc_out('/'); putdec_out(e->diIf);
            puts_out(" desc="); puthex_out(e->descType, 2); putc_out('/'); putdec_out(e->descCfg);
            puts_out(" tot="); putdec_out(e->descTot);
            puts_out(" cls=0x"); puthex_out(e->firstCls, 2);
            puts_out(" fl="); puthex_out(e->flags, 2);
            puts_out("\r\n");
         }
      }
   }

   n = g_out_len;
   if (n > max_len)
      n = max_len;
   dst = phys_ioremap(phys, (ULONG)n);
   if (!dst)
      return 0;
   rt_movmem(dst, g_out, n);
   phys_iounmap(dst);
   return n;
}

static void d8(UCHAR b)
{
   static const char hx[] = "0123456789ABCDEF";
   tcom_always(hx[(b >> 4) & 0x0F]);
   tcom_always(hx[b & 0x0F]);
}

static void d16(USHORT v)
{
   d8((UCHAR)(v >> 8));
   d8((UCHAR)(v & 0xFF));
}

static USHORT hexval(const char **pp)
{
   USHORT v = 0;
   const char *p = *pp;

   while (*p == ' ') p++;
   for (;;) {
      char c = *p;
      if (c >= '0' && c <= '9')      v = (USHORT)((v << 4) | (c - '0'));
      else if (c >= 'a' && c <= 'f') v = (USHORT)((v << 4) | (c - 'a' + 10));
      else if (c >= 'A' && c <= 'F') v = (USHORT)((v << 4) | (c - 'A' + 10));
      else break;
      p++;
   }
   *pp = p;
   return v;
}

void r8152_dbg_write(ULONG phys, USHORT n)
{
   const char *p;
   USHORT a, i;
   void *src;

   if (n == 0)
      return;
   if (n > sizeof(g_cmd) - 1)
      n = sizeof(g_cmd) - 1;
   src = phys_ioremap(phys, (ULONG)n);
   if (!src)
      return;
   rt_movmem(g_cmd, src, n);
   phys_iounmap(src);
   g_cmd[n] = 0;
   for (i = 0; i < n; i++) {
      if (g_cmd[i] == '\r' || g_cmd[i] == '\n' || g_cmd[i] == 0x1A) {
         g_cmd[i] = 0;
         break;
      }
   }

   p = g_cmd;
   while (*p == ' ') p++;
   if (p[0] == 'l' && p[1] == 'i' && p[2] == 'n' && p[3] == 'k') {
      r8152_poll_link();
   } else if (p[0] == 'r' && p[1] == 'e' && p[2] == 'g') {
      usb_register_client();
   } else if (p[0] == 'r' && p[1] == 'e' && p[2] == 'i' && p[3] == 'n') {
      r8152_reset_mac();
   } else if (p[0] == 'r' && (p[1] == 'p' || p[1] == 'u' || p[1] == 'o' || p[1] == 'm')) {
      char kind = p[1];
      USHORT val = 0;
      p += 2;
      a = hexval(&p);
      if (g_usbdev.attached) {
         if (kind == 'p')      val = ocp_read_word(&g_r8152, MCU_TYPE_PLA, a);
         else if (kind == 'u') val = ocp_read_word(&g_r8152, MCU_TYPE_USB, a);
         else if (kind == 'o') val = ocp_reg_read(&g_r8152, a);
         else                  val = r8152_mdio_read(&g_r8152, a);
         tcom_always('R'); tcom_always(kind); d16(a); tcom_always('='); d16(val); tcom_always('\r'); tcom_always('\n');
      }
   }
#if DBG_ADMIN
   else if (p[0] == 'w' && (p[1] == 'p' || p[1] == 'u' || p[1] == 'o' || p[1] == 'm')) {
      char kind = p[1];
      USHORT v;
      p += 2;
      a = hexval(&p);
      v = hexval(&p);
      if (g_usbdev.attached) {
         if (kind == 'p')      ocp_write_word(&g_r8152, MCU_TYPE_PLA, a, v);
         else if (kind == 'u') ocp_write_word(&g_r8152, MCU_TYPE_USB, a, v);
         else if (kind == 'o') ocp_reg_write(&g_r8152, a, v);
         else                  r8152_mdio_write(&g_r8152, a, v);
      }
   }
#endif
}
