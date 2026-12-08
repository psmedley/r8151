/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * strat.c - 32-bit strategy routine, Ring-0 INIT, KernVMLock segment locking, and clock
 * for the mixed 16/32-bit OS/2 Realtek RTL8156 USB Ethernet driver (R8152.OS2).
 *
 * Boot flow (mixed 16/32-bit LX PHYSDEVICE, modeled on iwlwifi and DRV-NET-RTLUSBWifi):
 *   1. R815HLP$ CMD_INIT (Ring 3, startup16.asm) saves DevHelpInit.
 *   2. R8152$ CMD_INIT (Ring 3, startup16.asm) opens R815HLP$ -> Ring 0 -> rt_init32().
 *      rt_init32() locks CODE32/DGROUP with KernVMLock, parses switches, runs mem_init()
 *      and AttachDD("USBD$   ").
 *   3. Back in Ring 3, startup16.asm registers with \DEV\PROTMAN$, reads \IBMCOM\PROTOCOL.INI
 *      in 256-byte chunks fed via R815HLP$ IOCtl -> ndis_pi_feed(), then closes R815HLP$ ->
 *      rt_init32_done() builds the /V boot banner in g_init16->msg_buf.
 *   4. Back in Ring 3, startup16.asm prints msg_buf via DosWrite(1, ...) and finishes INIT.
 *   5. CMD_INITCOMPLETE (Ring 0) registers as a USB client with USBD$.
 */
#include "drv.h"
#include "ndis.h"

/* Compile-time check matching init16_base in os2/startup16.asm (1348 bytes) */
typedef char chk_init16_sz[(sizeof(INIT16_SHARED) == 1348) ? 1 : -1];

INIT16_SHARED *g_init16;
USHORT         g_data16_sel;
ULONG          g_cs32_start, g_cs32_len;
ULONG          g_ds32_start, g_ds32_len;
USHORT         g_initcomplete_cnt;

static USHORT    g_rd_pending;
static USHORT    g_opt_v, g_opt_q, g_opt_w, g_opt_aa, g_opt_bad;
static KEEVMLock g_lock_code32, g_lock_data32;

static void say(const char *s)
{
   const char *p;

   if (g_opt_q || !s)
      return;
   for (p = s; *p; p++) {
      tcom(*p);
      if (g_init16 && g_init16->msg_len < INIT16_MBUF_SZ - 3)
         g_init16->msg_buf[g_init16->msg_len++] = *p;
   }
   tcom(13); tcom(10);
   if (g_init16 && g_init16->msg_len < INIT16_MBUF_SZ - 2) {
      g_init16->msg_buf[g_init16->msg_len++] = '\r';
      g_init16->msg_buf[g_init16->msg_len++] = '\n';
   }
}

/* ---- Lock 32-bit CODE32 and DGROUP permanently into physical RAM -------------------- */
static int lock_segments32(void)
{
   ULONG b, e, sz;

   b = ((ULONG)_OffBeginDS32) & ~0xFFFUL;
   e = ((ULONG)_OffFinalDS32 + 0xFFFUL) & ~0xFFFUL;
   sz = (e > b) ? (e - b) : 4096UL;
   g_ds32_start = b;
   g_ds32_len   = sz;
   if (KernVMLock(KEE_VML_LONGLOCK, (void *)b, sz, &g_lock_data32, (KEEVMPageList *)-1, NULL))
      return -1;

   b = ((ULONG)_OffBeginCS32) & ~0xFFFUL;
   e = ((ULONG)_OffFinalCS32 + 0xFFFUL) & ~0xFFFUL;
   sz = (e > b) ? (e - b) : 4096UL;
   g_cs32_start = b;
   g_cs32_len   = sz;
   if (KernVMLock(KEE_VML_LONGLOCK, (void *)b, sz, &g_lock_code32, (KEEVMPageList *)-1, NULL))
      return -2;

   return 0;
}

/* ---- clock (KEE Global Info Segment) ------------------------------------------------ */
ULONG dd_ms(void)
{
   volatile ULONG *sis = (volatile ULONG *)_KernSISData;
   return sis[1];                               /* SIS_MsCount at byte offset +4 */
}

/* ---- /W: timed pause at INIT COMPLETE ----------------------------------------------- */
#define WAIT_SECONDS  30
#define EVT_PAUSE     0x52383103UL

static void wait_pause(void)
{
   USHORT it;

   for (it = 0; it < WAIT_SECONDS * 20; it++)
      KernBlock(EVT_PAUSE, 50UL, KEE_BLOCK_NOSIGNALS, NULL, NULL);
}

/* ---- switches ----------------------------------------------------------------------- */
static void parse_args(const char *p)
{
   char c, d;

   if (!p)
      return;
   while (*p) {
      if (*p == '/') {
         c = (char)(p[1] & 0xDF);
         d = p[1] ? (char)(p[2] & 0xDF) : 0;
         if (c == 'V')                  g_opt_v = 1;
         else if (c == 'Q')             g_opt_q = 1;
         else if (c == 'W')             g_opt_w = 1;
         else if (c == 'A' && d == 'A') g_opt_aa = 1;
         else                           g_opt_bad = 1;
      }
      p++;
   }
}

/* ---- Ring-0 INIT phase 1 (called from startup16.asm -> rt32.asm:INIT32_) ------------ */
void __cdecl rt_init32(FARPTR16 rp_fp16, USHORT data16_sel, USHORT off_init16,
                       USHORT off_ndis16, USHORT off_usb16)
{
   RP_INIT *rp;
   const char *args = NULL;

   tcom('I'); tcom('0');
   g_data16_sel = data16_sel;
   g_init16 = (INIT16_SHARED *)rt_virt16_to_lin(MAKE_FP16(data16_sel, off_init16));
   ndis_setup_16(data16_sel, off_ndis16);
   usb_setup_16(data16_sel, off_usb16);

   if (lock_segments32()) {
      say(DRV_NAME ": could not be loaded: KernVMLock failed on 32-bit segments.");
      if (g_init16)
         g_init16->init_rc = STDON | STERR | ERROR_I24_GEN_FAILURE;
      return;
   }

   rp = (RP_INIT *)rt_virt16_to_lin(rp_fp16);
   if (rp && FP16_VALID(rp->Args))
      args = (const char *)rt_virt16_to_lin(rp->Args);
   parse_args(args);
   if (rp)
      rp->Data1 = 0;
   tcom('I'); tcom('1');

   if (mem_init()) {
      say(DRV_NAME ": could not be loaded: no memory for USB DMA buffers or selectors.");
      g_init16->init_rc = STDON | STERR | ERROR_I24_GEN_FAILURE;
      return;
   }

   if (rt_dh_attach_usbd()) {
      say(DRV_NAME ": could not be loaded: USB stack (USBD$) not found.");
      say(DRV_NAME ": load the USB drivers before " DRV_NAME ".OS2.");
      g_init16->init_rc = STDON | STERR | ERROR_I24_GEN_FAILURE;
      return;
   }
   tcom('I'); tcom('2');
   gpUSBDIDC  = MAKE_FP16(g_init16->usbd_idc[4], g_init16->usbd_idc[3]);
   gdsUSBDIDC = g_init16->usbd_idc[5];

   r8152_init_state();
   dbg_init();
}

/* ---- Ring-0 INIT phase 2 (called from R815HLP$ CMD_CLOSE after PROTMAN$/PROTOCOL.INI) */
void __cdecl rt_init32_done(void)
{
   USHORT nrc;

   if (!g_init16 || g_init16->init_rc || g_init16->init_stop)
      return;

   nrc = g_init16->ndis_reg_rc;
   ndis_set_registered((USHORT)(nrc == 0));
   ndis_pi_flush();

   if (g_opt_bad)
      say(DRV_NAME ": warning - unknown option ignored (valid: /V /Q /W /AA).");
   if (g_opt_v) {
      static char lanmsg[] = DRV_NAME ": TCP/IP interface: lan0.";

      say(DRV_NAME ": Realtek RTL8156 (0BDA:8156) mixed 16/32 USB 2.5G Ethernet driver for OS/2.");
      say(DRV_NAME ": Version " DRV_VERSION "  Build " DRV_BUILD "  Date " __DATE__ " " __TIME__ ".");
      say(DRV_NAME ": Supported device: Realtek USB 10/100/1G/2.5G LAN 0BDA:8156.");
      if (nrc == 0) {
         say(DRV_NAME ": NDIS 2.0.1 MAC registered with Protocol Manager (" DRV_NIF ").");
      } else {
         say(DRV_NAME ": NDIS MAC not registered (missing [" DRV_NIF "] in PROTOCOL.INI?).");
      }
      lanmsg[sizeof(lanmsg) - 3] = (char)(g_lannum < 10 ? '0' + g_lannum : '?');
      say(lanmsg);
      say(DRV_NAME ": Status/diagnostics device: \\DEV\\R8152$.");
   }
   if (g_opt_w) {
      say(DRV_NAME ": Pausing 30 seconds at INITCOMPLETE (/W).");
   }
}

/* ---- INIT COMPLETE: runs after every driver's INIT; register as a USB client -------- */
static void rt_initdone(RPH *rp)
{
   g_initcomplete_cnt++;
   if (g_opt_w && !g_opt_q)
      wait_pause();
   usb_register_client();
   rp->Status |= STDON;
}

/* ---- 32-bit post-INIT strategy routine (called from startup16.asm -> STRATEGY32_) ---- */
USHORT __cdecl rt_strategy32(FARPTR16 rp_fp16)
{
   USHORT sel = FP16_SEL(rp_fp16);
   USHORT off = FP16_OFF(rp_fp16);
   union {
      RPH          rph;
      RP_OPENCLOSE oc;
      RP_RW        rw;
      RP_GENIOCTL  io;
   } rp;

   if (!FP16_VALID(rp_fp16))
      return STDON | STERR | ERROR_I24_GEN_FAILURE;

   copy_from_sel16(&rp.rph, sel, off, (USHORT)sizeof(RPH));
   rp.rph.Status = 0;

   switch (rp.rph.Cmd) {
   case CMD_INITCOMPLETE:
      rt_initdone(&rp.rph);
      break;

   case CMD_OPEN:
      g_rd_pending = 1;
      rp.rph.Status |= STDON;
      break;

   case CMD_WRITE:
      copy_from_sel16(&rp.rw, sel, off, (USHORT)sizeof(RP_RW));
      rp.rph.Status = 0;
      r8152_dbg_write(rp.rw.Xfer, rp.rw.Count);
      rp.rph.Status |= STDON;
      break;

   case CMD_READ: {
      USHORT n = 0;

      copy_from_sel16(&rp.rw, sel, off, (USHORT)sizeof(RP_RW));
      rp.rph.Status = 0;
      if (g_rd_pending) {
         g_rd_pending = 0;
         n = r8152_dbg_read(rp.rw.Xfer, rp.rw.Count);
      }
      copy_to_sel16(sel, (USHORT)(off + 18), &n, (USHORT)sizeof(n));
      rp.rph.Status |= STDON;
      break;
   }

   case CMD_GENIOCTL:
      rp.rph.Status |= STDON | STERR | ERROR_I24_BAD_COMMAND;
      break;

   case CMD_SHUTDOWN:
      r8152_shutdown();
      rp.rph.Status |= STDON;
      break;

   case CMD_CLOSE:
      rp.rph.Status |= STDON;
      break;

   default:
      rp.rph.Status |= STDON | STERR | ERROR_I24_BAD_COMMAND;
      break;
   }

   return rp.rph.Status;
}
