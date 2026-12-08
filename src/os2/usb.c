/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * usb.c - 32-bit USB transport for the Realtek RTL8156 Ethernet driver over OS/2's
 * 16-bit USBD.SYS IDC interface.
 *
 * Adapted from DRV-NET-RTLUSBWifi (mixed 16/32 LX model) with USB 3.0 SuperSpeed
 * (1024-byte bulk MPS, 512-byte EP0 MPS) and dedicated 16 KB Bulk-IN RX DMA buffer
 * support for 0bda:8156 (RTL8156/8156A/8156B/8156BG).
 */
#include "drv.h"

/* Compile-time ABI checks guaranteeing byte-for-byte agreement with USBD.SYS & startup16.asm */
#define USB_SIZE_IS(t, n)  typedef char usb_chk_##t[(sizeof(t) == (n)) ? 1 : -1]
typedef struct usb16_shared _t_usb16;
USB_SIZE_IS(RT_SETUP,      8);
USB_SIZE_IS(RT_DEVDESC,    18);
USB_SIZE_IS(RT_DEVINFO,    39);
USB_SIZE_IS(RT_USBRB,      55);
USB_SIZE_IS(RT_USBCANCEL,  3);
USB_SIZE_IS(RT_USBDETACH,  2);
USB_SIZE_IS(RT_USBSETCONF, 14);
USB_SIZE_IS(RT_USBCLASS,   6);
USB_SIZE_IS(RT_USBSERVE,   8);
USB_SIZE_IS(_t_usb16,      USB16_SHARED_SIZE);

usb_dev_t       g_usbdev;
FARPTR16        gpUSBDIDC;
USHORT          gdsUSBDIDC;
USHORT          g_usb_reg_rc     = 0xFFFF;
USHORT          g_usb_setconf_rc = 0xFFFF;
USHORT          g_usb_sc3_rc     = 0xFFFF;
USHORT          g_usb_ep0si_rc   = 0xFFFF;
UCHAR           g_usb_sc_cb      = 0xFF;
USHORT          g_usb_ep0sc_rc   = 0xFFFF;
UCHAR           g_usb_probe_cfg;
USHORT          g_rx_lastrc2;
USHORT          g_tx_lastrc;
USHORT          g_usb_chk_cnt;
USHORT          g_usb_det_cnt;
UCHAR           g_usb_last_fn;
USHORT          g_usb_chk_logged;
usb_chk_entry_t g_usb_chk_log[USB_CHK_LOG_MAX];

static struct usb16_shared *g_usb16;
static FARPTR16             g_usb16_fp16;

void usb_setup_16(USHORT data16_sel, USHORT off_usb16)
{
   g_usb16_fp16 = MAKE_FP16(data16_sel, off_usb16);
   g_usb16      = (struct usb16_shared *)rt_virt16_to_lin(g_usb16_fp16);
}

static FARPTR16 usb16_fp16(const void *p)
{
   return g_usb16_fp16 + (ULONG)((const UCHAR *)p - (const UCHAR *)g_usb16);
}

/* DMA buffer accessors inside the contiguous low-memory KernVMAlloc blocks */
static RT_SETUP *dma_setup_va(void)     { return (RT_SETUP *)(g_usb_buf_va + USBDMA_OFF_SETUP); }
static FARPTR16  dma_setup_fp16(void)   { return MAKE_FP16(g_usb_buf_sel, USBDMA_OFF_SETUP); }
static UCHAR    *dma_data_va(void)      { return g_usb_buf_va + USBDMA_OFF_DATABUF; }
static FARPTR16  dma_data_fp16(void)    { return MAKE_FP16(g_usb_buf_sel, USBDMA_OFF_DATABUF); }
static UCHAR    *dma_rx_va(void)        { return g_usb_rx_va; }
static FARPTR16  dma_rx_fp16(void)      { return MAKE_FP16(g_usb_rx_sel, 0); }
static UCHAR    *dma_txa_va(USHORT u)   { return g_usb_txa_va[u]; }
static FARPTR16  dma_txa_fp16(USHORT u) { return MAKE_FP16(g_usb_txa_sel[u], 0); }

/* Event ids for KernBlock/KernWakeup */
#define EVT_XFER    0x52383101UL
#define EVT_DELAY   0x52383102UL
#define EVT_XLOCK   0x52383104UL
#define EVT_SETCONF 0x52383106UL

void usb_mdelay(USHORT ms)
{
   if (ms == 0)
      return;
   KernBlock(EVT_DELAY, (ULONG)ms, KEE_BLOCK_NOSIGNALS, NULL, NULL);
}

/* ---- synchronous transfer state ----------------------------------------------------- */
static usb_xfer_t g_xfer;
USHORT            g_xfer_timeout_ms = 5000;
static ULONG      g_seq;
USHORT            g_stale;

#define TAG_SYNC    0x100UL
#define TAG_SETCONF 0x200UL

static volatile int g_sc_done;
static UCHAR        g_sc_status;

/* ---- locks -------------------------------------------------------------------------- */
static UCHAR   g_xlock;
static USHORT  g_xwait;

void usb_xfer_lock(void)
{
   while (rt_tas(&g_xlock)) {
      rt_atomic_inc(&g_xwait);
      KernBlock(EVT_XLOCK, 20UL, KEE_BLOCK_NOSIGNALS, NULL, NULL);
      rt_atomic_dec(&g_xwait);
   }
}

void usb_xfer_unlock(void)
{
   g_xlock = 0;
   if (g_xwait)
      KernWakeup(EVT_XLOCK, 0UL, NULL, 0UL);
}

static USHORT g_txq_owner;
USHORT        g_txq_reenter;
USHORT        g_txq_tmo;
USHORT        g_cpu_tx;

USHORT usb_txq_lock(void)
{
   USHORT id = (USHORT)(rt_cpu_id() + 1), i;

   g_cpu_tx |= (USHORT)(1U << ((id - 1) & 15));
   for (i = 0; i < 8; i++) {
      if (!rt_lock_try(&g_txq_owner, id))
         return 0;
      if (g_txq_owner == id) {
         g_txq_reenter++;
         return 0xFFFF;
      }
      rt_wait_zero(&g_txq_owner, 1);
   }
   g_txq_tmo++;
   return 0xFFFF;
}

void usb_txq_unlock(USHORT fl)
{
   (void)fl;
   rt_lock_release(&g_txq_owner);
}

/* ---- one IDC call to USBD ----------------------------------------------------------- */
static UCHAR  g_rpu[USB16_NRP];
USHORT        g_rp_none;
static USHORT g_cancel_rc;

static USHORT usbd_call(UCHAR function, FARPTR16 parm_fp16)
{
   USHORT       i, status;
   RP_GENIOCTL *rp;

   if (!g_usb16 || !gpUSBDIDC)
      return (USHORT)(STDON | STERR | USB_IDC_ALLOCERR);

   for (i = 0; i < USB16_NRP; i++)
      if (!rt_tas(&g_rpu[i]))
         break;
   if (i == USB16_NRP) {
      g_rp_none++;
      return (USHORT)(STDON | STERR | USB_IDC_ALLOCERR);
   }
   rp = &g_usb16->rp[i];
   rt_setmem(rp, 0, (USHORT)sizeof(RP_GENIOCTL));
   rp->rph.Cmd    = CMD_GENIOCTL;
   rp->Category   = USB_IDC_CATEGORY_USBD;
   rp->Function   = function;
   rp->ParmPacket = parm_fp16;

   rt_idc_call(gpUSBDIDC, gdsUSBDIDC, usb16_fp16(rp));
   status = rp->rph.Status;
   if (function == USB_IDC_FUNCTION_CANCEL)
      g_cancel_rc = status;
   g_rpu[i] = 0;
   return status;
}

static FARPTR16 idc_addr(void)
{
   return g_init16 ? g_init16->usbidc_fp16 : 0UL;
}

/* ---- client registration ------------------------------------------------------------ */
int usb_register_client(void)
{
   USHORT st;

   if (!g_usb16)
      return -1;
   g_usb16->reg_rd.usbIDC = idc_addr();
   g_usb16->reg_rd.usbDS  = g_data16_sel;

   st = usbd_call(USB_IDC_FUNCTION_REGISTER, usb16_fp16(&g_usb16->reg_rd));
   g_usb_reg_rc = st;
   return (st & STERR) ? -1 : 0;
}

void usb_unregister_client(void)
{
   if (!g_usb16)
      return;
   g_usb16->reg_rd.usbIDC = idc_addr();
   g_usb16->reg_rd.usbDS  = g_data16_sel;
   usbd_call(USB_IDC_FUNCTION_UNREGISTER, usb16_fp16(&g_usb16->reg_rd));
}

/* ---- completion plumbing (submit sync_rb, wait) ------------------------------------- */
static int usb_submit_wait(UCHAR *tgl, UCHAR flip)
{
   RT_USBRB *rb = &g_usb16->sync_rb;
   USHORT st, fl = 0xFFFF;

   g_xfer.done   = 0;
   g_xfer.status = 0;
   g_xfer.actual = 0;
   rb->requestData1 = TAG_SYNC;
   g_seq++;
   rb->requestData2 = g_seq;
   rb->usbIDC       = idc_addr();
   rb->usbDS        = g_data16_sel;
   rb->category     = USB_IDC_CATEGORY_CLIENT;

   if (tgl) {
      fl = usb_txq_lock();
      if (*tgl)
         rb->flags |= USRB_FLAGS_DET_DTGGLEON;
   }
   st = usbd_call(USB_IDC_FUNCTION_ACCIO, usb16_fp16(rb));
   if (tgl) {
      if (!(st & STERR))
         *tgl ^= flip;
      if (fl != 0xFFFF)
         usb_txq_unlock(fl);
   }
   if (st & STERR)
      return -1;

   if (!g_xfer.done)
      KernBlock(EVT_XFER, (ULONG)g_xfer_timeout_ms, 0UL, NULL, NULL);

   if (!g_xfer.done) {
      if (rb->endPointId != 0) {
         g_usb16->cancel_sync.controllerId  = rb->controllerId;
         g_usb16->cancel_sync.deviceAddress = rb->deviceAddress;
         g_usb16->cancel_sync.endPointId    = rb->endPointId;
         usbd_call(USB_IDC_FUNCTION_CANCEL, usb16_fp16(&g_usb16->cancel_sync));
         if (!g_xfer.done)
            KernBlock(EVT_XFER, 1000UL, 0UL, NULL, NULL);
      }
      return -1;
   }

   return (g_xfer.status == 0) ? 0 : -1;
}

/* ---- control transfer (caller holds usb_xfer_lock) ---------------------------------- */
int usb_ctrl_msg(usb_dev_t *dev, UCHAR bmRequestType, UCHAR bRequest,
                 USHORT wValue, USHORT wIndex, void *pData, USHORT len)
{
   RT_SETUP *setup;
   RT_USBRB *rb;
   int rc;

   if (!g_usb16 || !g_usb_buf_va || !dev->attached || len > USBDMA_DATABUF_SZ)
      return -1;

   setup = dma_setup_va();
   setup->bmRequestType = bmRequestType;
   setup->bRequest      = bRequest;
   setup->wValue        = wValue;
   setup->wIndex        = wIndex;
   setup->wLength       = len;

   if (!(bmRequestType & 0x80) && pData && len)
      rt_movmem(dma_data_va(), pData, len);

   rb = &g_usb16->sync_rb;
   rt_setmem(rb, 0, (USHORT)sizeof(*rb));
   rb->controllerId  = dev->ctrlId;
   rb->deviceAddress = dev->devAddr;
   rb->endPointId    = USB_DEFAULT_CTRL_ENDPT;
   rb->flags         = USRB_FLAGS_TTYPE_SETUP;
   rb->buffer1       = dma_setup_fp16();
   rb->buffer1Length = (USHORT)sizeof(RT_SETUP);
   rb->buffer2       = len ? dma_data_fp16() : 0UL;
   rb->buffer2Length = len;
   rb->serviceTime   = USB_DEFAULT_SRV_INTV;
   rb->maxPacketSize = dev->ep0Mps ? dev->ep0Mps : USB_DEFAULT_PKT_SIZE;
   rb->maxErrorCount = USB_MAX_ERROR_COUNT;

   rc = usb_submit_wait(NULL, 0);

   if (rc == 0 && (bmRequestType & 0x80) && pData && len)
      rt_movmem(pData, dma_data_va(), len);

   return rc;
}

/* ---- bulk data toggle & endpoint MPS ------------------------------------------------ */
static UCHAR  g_tgl_out[16], g_tgl_in[16];
static USHORT g_tgl_bad;
static USHORT g_tgl_ret, g_tgl_pred;

static USHORT tgl_packets(USHORT len, USHORT mps)
{
   if (mps == 0 || len == 0)
      return 1;
   return (USHORT)((len + mps - 1) / mps);
}

static USHORT ep_mps(usb_dev_t *dev, UCHAR num, UCHAR in)
{
   UCHAR *p;
   USHORT i, tot;

   if (in && num == dev->epBulkIn && dev->epBulkInMps)
      return dev->epBulkInMps;
   if (!in && num == dev->epBulkOut && dev->epBulkOutMps)
      return dev->epBulkOutMps;
   if (!dev->cfgDescLen)
      return 512;
   p   = dev->cfgDesc;
   tot = dev->cfgDescLen;
   i = 0;
   while ((USHORT)(i + 7) <= tot) {
      UCHAR len = p[i];
      if (len < 2)
         break;
      if (p[i + 1] == 0x05 && len >= 7 && (UCHAR)(p[i + 3] & 0x03) == 0x02 &&
          (UCHAR)(p[i + 2] & 0x0F) == num && (UCHAR)((p[i + 2] & 0x80) ? 1 : 0) == in) {
         USHORT mps = (USHORT)((USHORT)p[i + 4] | ((USHORT)p[i + 5] << 8));
         return (USHORT)(mps & 0x07FFU);
      }
      i = (USHORT)(i + len);
   }
   return 512;
}

/* Parse configuration descriptor for vendor-specific interface (0xFF) & endpoints */
static int parse_cfg_desc(usb_dev_t *dev)
{
   UCHAR *p = dev->cfgDesc;
   USHORT tot = dev->cfgDescLen, i = 0;
   USHORT def_mps = (dev->bcdUSB >= 0x0300) ? 1024U : 512U;
   int in_vendor_iface = 0, found_vendor = 0;

   dev->configValue    = 1;
   dev->ifaceNum       = 0;
   dev->epBulkIn       = 1;
   dev->epBulkOut      = 2;
   dev->epIntrIn       = 3;
   dev->epBulkInMps    = def_mps;
   dev->epBulkOutMps   = def_mps;
   dev->epIntrInMps    = 2;
   dev->epIntrInterval = 8;

   if (tot >= 9 && p[1] == 0x02)
      dev->configValue = p[5];

   while ((USHORT)(i + 2) <= tot) {
      UCHAR len = p[i];
      UCHAR type = p[i + 1];

      if (len < 2 || (USHORT)(i + len) > tot)
         break;
      if (type == 0x04 && len >= 9) {
         UCHAR alt = p[i + 3];
         UCHAR cls = p[i + 5];

         if (cls == 0xFF && alt == 0) {
            in_vendor_iface = 1;
            found_vendor    = 1;
            dev->ifaceNum   = p[i + 2];
         } else {
            in_vendor_iface = 0;
         }
      } else if (type == 0x05 && len >= 7 && in_vendor_iface) {
         UCHAR addr = p[i + 2];
         UCHAR attr = (UCHAR)(p[i + 3] & 0x03);
         USHORT mps = (USHORT)(((USHORT)p[i + 4] | ((USHORT)p[i + 5] << 8)) & 0x07FFU);

         if (attr == 0x02) {
            if (addr & 0x80) {
               dev->epBulkIn    = (UCHAR)(addr & 0x0F);
               dev->epBulkInMps = mps ? mps : def_mps;
            } else {
               dev->epBulkOut    = (UCHAR)(addr & 0x0F);
               dev->epBulkOutMps = mps ? mps : def_mps;
            }
         } else if (attr == 0x03 && (addr & 0x80)) {
            dev->epIntrIn       = (UCHAR)(addr & 0x0F);
            dev->epIntrInMps    = mps ? mps : 2;
            dev->epIntrInterval = p[i + 6];
         }
      }
      i = (USHORT)(i + len);
   }

   /*
    * Multi-configuration RTL8156 adapters (bNumConfigurations == 2 or 3) are often handed
    * to CHKSERV once by OS/2 USBD.SYS with their CDC-ECM/CDC-NCM configuration (e.g.
    * config 2 or 3, class 0x02). Accept the device anyway, default to config 1 (Realtek
    * vendor mode) and defer an EP0 GET_DESCRIPTOR scan to task-time bringup.
    */
   if (!found_vendor) {
      dev->configValue        = 1;
      dev->ifaceNum           = 0;
      dev->epBulkIn           = 1;
      dev->epBulkOut          = 2;
      dev->epIntrIn           = 3;
      dev->epBulkInMps        = def_mps;
      dev->epBulkOutMps       = def_mps;
      dev->needVendorCfgProbe = 1;
   } else {
      dev->needVendorCfgProbe = 0;
   }

   if (dev->epBulkInMps >= 1024 || dev->bcdUSB >= 0x0300)
      dev->usbSpeed = R8152_USB_SPEED_SUPER;
   else if (dev->epBulkInMps >= 512)
      dev->usbSpeed = R8152_USB_SPEED_HIGH;
   else
      dev->usbSpeed = R8152_USB_SPEED_FULL;

   return 0;
}

/* Task-time EP0 scan of all USB configurations to locate the vendor-specific (0xFF) config */
int usb_probe_vendor_config(usb_dev_t *dev)
{
   UCHAR buf[512];
   UCHAR idx, ncfg;

   if (!dev || !dev->attached)
      return -1;
   if (!dev->needVendorCfgProbe) {
      g_usb_probe_cfg = dev->configValue;
      return 0;
   }

   ncfg = dev->bNumConfigs;
   if (ncfg == 0)
      ncfg = 3;
   if (ncfg > 4)
      ncfg = 4;

   for (idx = 0; idx < ncfg; idx++) {
      UCHAR hdr[9];
      USHORT tot, i;
      int rc, found = 0;

      rt_setmem(hdr, 0, (USHORT)sizeof(hdr));
      usb_xfer_lock();
      rc = usb_ctrl_msg(dev, 0x80, 0x06, (USHORT)(0x0200U | idx), 0, hdr, 9);
      usb_xfer_unlock();
      if (rc != 0 || hdr[0] < 9 || hdr[1] != 0x02)
         continue;

      tot = (USHORT)((USHORT)hdr[2] | ((USHORT)hdr[3] << 8));
      if (tot < 9)
         continue;
      if (tot > sizeof(buf))
         tot = (USHORT)sizeof(buf);

      rt_setmem(buf, 0, tot);
      usb_xfer_lock();
      rc = usb_ctrl_msg(dev, 0x80, 0x06, (USHORT)(0x0200U | idx), 0, buf, tot);
      usb_xfer_unlock();
      if (rc != 0 || buf[1] != 0x02)
         continue;

      i = 0;
      while ((USHORT)(i + 2) <= tot) {
         UCHAR len = buf[i];
         UCHAR type = buf[i + 1];
         if (len < 2 || (USHORT)(i + len) > tot)
            break;
         if (type == 0x04 && len >= 9 && buf[i + 3] == 0 && buf[i + 5] == 0xFF) {
            found = 1;
            break;
         }
         i = (USHORT)(i + len);
      }

      if (found) {
         rt_movmem(dev->cfgDesc, buf, tot);
         dev->cfgDescLen = tot;
         parse_cfg_desc(dev);
         g_usb_probe_cfg = dev->configValue;
         return 0;
      }
   }

   /* Keep safe vendor defaults (configValue=1, EP1 IN / EP2 OUT) if scan couldn't read descriptors */
   dev->needVendorCfgProbe = 0;
   return 0;
}

/* ---- synchronous bulk transfer ------------------------------------------------------ */
int usb_bulk_msg(usb_dev_t *dev, UCHAR endpoint, int dir,
                 void *pData, USHORT len, USHORT *pActual)
{
   RT_USBRB *rb;
   int rc;

   if (!g_usb16 || !g_usb_buf_va || !dev->attached || len > USBDMA_DATABUF_SZ)
      return -1;

   usb_xfer_lock();
   if (dir == USB_DIR_OUT && pData && len)
      rt_movmem(dma_data_va(), pData, len);

   rb = &g_usb16->sync_rb;
   rt_setmem(rb, 0, (USHORT)sizeof(*rb));
   rb->controllerId  = dev->ctrlId;
   rb->deviceAddress = dev->devAddr;
   rb->endPointId    = endpoint;
   rb->flags         = (USHORT)(USRB_FLAGS_DET_BULK |
                                (dir == USB_DIR_IN ? USRB_FLAGS_TTYPE_IN
                                                   : USRB_FLAGS_TTYPE_OUT));
   if (dir == USB_DIR_IN && g_tgl_in[endpoint & 0x0F])
      rb->flags |= USRB_FLAGS_DET_DTGGLEON;
   rb->buffer1       = dma_data_fp16();
   rb->buffer1Length = len;
   rb->serviceTime   = USB_DEFAULT_SRV_INTV;
   rb->maxPacketSize = ep_mps(dev, (UCHAR)(endpoint & 0x0F), (UCHAR)(dir == USB_DIR_IN ? 1 : 0));
   rb->maxErrorCount = USB_MAX_ERROR_COUNT;

   if (dir == USB_DIR_OUT)
      rc = usb_submit_wait(&g_tgl_out[endpoint & 0x0F], (UCHAR)(tgl_packets(len, rb->maxPacketSize) & 1));
   else
      rc = usb_submit_wait(NULL, 0);

   if (dir == USB_DIR_IN && pData && len)
      rt_movmem(pData, dma_data_va(), len);
   if (pActual)
      *pActual = g_xfer.actual;
   usb_xfer_unlock();
   return rc;
}

/* ---- set configuration -------------------------------------------------------------- */
static USHORT usbd_setconf_once(usb_dev_t *dev, UCHAR func, UCHAR cfgVal,
                                UCHAR bmReqType, UCHAR bReq, USHORT wVal, USHORT wIdx)
{
   RT_SETUP *setup = dma_setup_va();
   USHORT st;

   setup->bmRequestType = bmReqType;
   setup->bRequest      = bReq;
   setup->wValue        = wVal;
   setup->wIndex        = wIdx;
   setup->wLength       = 0;

   rt_setmem(&g_usb16->setconf, 0, (USHORT)sizeof(g_usb16->setconf));
   g_usb16->setconf.controllerId       = dev->ctrlId;
   g_usb16->setconf.deviceAddress      = dev->devAddr;
   g_usb16->setconf.classDriverDS      = g_data16_sel;
   g_usb16->setconf.configurationValue = cfgVal;
   g_usb16->setconf.irqSwitchValue     = TAG_SETCONF;
   g_usb16->setconf.category           = USB_IDC_CATEGORY_CLIENT;
   g_usb16->setconf.setConfiguration   = dma_setup_fp16();

   g_sc_done   = 0;
   g_sc_status = 0xFF;
   st = usbd_call(func, usb16_fp16(&g_usb16->setconf));
   if (!(st & STERR)) {
      if (!g_sc_done)
         KernBlock(EVT_SETCONF, 300UL, 0UL, NULL, NULL);
      g_usb_sc_cb = g_sc_done ? g_sc_status : 0xFF;
   }
   return st;
}

int usb_set_configuration(usb_dev_t *dev, UCHAR configValue)
{
   USHORT st;

   if (!g_usb16 || !g_usb_buf_va || !dev->attached)
      return -1;

   usb_xfer_lock();
   g_usb_setconf_rc = 0xFFFF;
   g_usb_sc3_rc     = 0xFFFF;
   g_usb_ep0si_rc   = 0xFFFF;
   g_usb_ep0sc_rc   = 0xFFFF;
   g_usb_sc_cb      = 0xFF;
   dev->usbdAltIntf = 0;

   /* Ask USBD/HCD to select desired vendor configuration (e.g. Config 1) */
   st = usbd_setconf_once(dev, USB_IDC_FUNCTION_SETCONF, configValue,
                          0x00, 0x09, configValue, 0);
   g_usb_setconf_rc = st;

   if (st & STERR) {
      int rc;

      /*
       * OS/2 USBD.SYS only caches one configuration per multi-config device (e.g. Config 3
       * CDC-NCM on RTL8156B, where Interface 1 Alt 0 has 0 endpoints and Interface 1 Alt 1
       * has Bulk EP1 IN + EP2 OUT). Claim USBD's cached config via SETCONF, then issue
       * standard EP0 SET_INTERFACE(iface, alt) so USBD/USBXHCD configures Bulk EP1 IN and
       * EP2 OUT in xHCI, and finally send EP0 SET_CONFIGURATION(configValue) to switch the
       * RTL8156B hardware into vendor mode (which uses the exact same Bulk EP1 IN / EP2 OUT).
       */
      if (dev->origConfigValue && dev->origConfigValue != configValue) {
         g_usb_sc3_rc = usbd_setconf_once(dev, USB_IDC_FUNCTION_SETCONF, dev->origConfigValue,
                                          0x00, 0x09, dev->origConfigValue, 0);
         if (dev->origBulkAlt != 0xFF) {
            rc = usb_ctrl_msg(dev, 0x01, 0x0B, (USHORT)dev->origBulkAlt,
                              (USHORT)dev->origBulkIf, NULL, 0);
            g_usb_ep0si_rc = (USHORT)((rc == 0) ? 0 : 1);
            dev->usbdAltIntf = dev->origBulkAlt;
         }
      }

      rc = usb_ctrl_msg(dev, 0x00, 0x09, (USHORT)configValue, 0, NULL, 0);
      g_usb_ep0sc_rc = (USHORT)((rc == 0) ? 0 : 1);
      if (rc != 0) {
         usb_xfer_unlock();
         return -1;
      }
   }
   usb_xfer_unlock();

   dev->configValue = configValue;
   rt_setmem(g_tgl_out, 0, (USHORT)sizeof(g_tgl_out));
   rt_setmem(g_tgl_in,  0, (USHORT)sizeof(g_tgl_in));
   return 0;
}

static void async_complete(RT_USBRB *rb);

/* ---- 32-bit IDC callback invoked by USBD.SYS (via usb_idc_entry_16 -> USB_IDC32_) --- */
static USHORT g_cb_depth, g_cb_max, g_cb_rec, g_cb_tot, g_sp_min = 0xFFFF, g_sp_max, g_last_sp, g_last_ss;

static void idc_body(FARPTR16 rp_fp16)
{
   RP_GENIOCTL rp;
   USHORT rp_sel = FP16_SEL(rp_fp16);
   USHORT rp_off = FP16_OFF(rp_fp16);

   if (!FP16_VALID(rp_fp16))
      return;
   copy_from_sel16(&rp, rp_sel, rp_off, (USHORT)sizeof(rp));

   g_usb_last_fn = rp.Function;

   switch (rp.Function) {

   case USB_IDC_FUNCTION_PRCIRQ: {
      RT_USBRB rb;

      if (!FP16_VALID(rp.ParmPacket))
         break;
      copy_from_sel16(&rb, FP16_SEL(rp.ParmPacket), FP16_OFF(rp.ParmPacket), (USHORT)sizeof(rb));
      if (rb.requestData1 < 64UL) {
         async_complete(&rb);
         break;
      }
      if (rb.requestData1 == TAG_SETCONF) {
         g_sc_status = rb.status;
         g_sc_done   = 1;
         KernWakeup(EVT_SETCONF, 0UL, NULL, 0UL);
         break;
      }
      if (rb.requestData2 != g_seq) {
         g_stale++;
         break;
      }
      g_xfer.status = rb.status;
      g_xfer.actual = rb.buffer1Length;
      g_xfer.done   = 1;
      KernWakeup(EVT_XFER, 0UL, NULL, 0UL);
      break;
   }

   case USB_IDC_FUNCTION_CHKSERV: {
      RT_USBSERVE cd;
      RT_DEVINFO  di;
      USHORT st = USB_IDC_RC_SERVREJCTD;

      g_usb_chk_cnt++;
      if (FP16_VALID(rp.ParmPacket)) {
         copy_from_sel16(&cd, FP16_SEL(rp.ParmPacket), FP16_OFF(rp.ParmPacket), (USHORT)sizeof(cd));
         if (FP16_VALID(cd.pDeviceInfo)) {
            USHORT di_sel = FP16_SEL(cd.pDeviceInfo);
            USHORT cfg_off = (USHORT)(FP16_OFF(cd.pDeviceInfo) + (USHORT)(sizeof(RT_DEVINFO) - 1));
            UCHAR  probe[64];
            USHORT probe_tot, pi;
            UCHAR  first_cls = 0xFE, has_vend = 0, desc_type = 0, desc_cfg = 0;
            UCHAR  fl = 0;

            copy_from_sel16(&di, di_sel, FP16_OFF(cd.pDeviceInfo), (USHORT)sizeof(di));
            rt_setmem(probe, 0, (USHORT)sizeof(probe));
            copy_from_sel16(probe, di_sel, cfg_off, 9);
            desc_type = probe[1];
            probe_tot = (USHORT)((USHORT)probe[2] | ((USHORT)probe[3] << 8));
            if (desc_type == 0x02 && probe[0] >= 9)
               desc_cfg = probe[5];
            {
               USHORT plen = (probe_tot >= 9 && probe_tot <= sizeof(probe)) ? probe_tot : (USHORT)sizeof(probe);
               copy_from_sel16(probe, di_sel, cfg_off, plen);
               pi = 0;
               while ((USHORT)(pi + 2) <= plen) {
                  UCHAR dlen = probe[pi];
                  UCHAR dtype = probe[pi + 1];
                  if (dlen < 2 || (USHORT)(pi + dlen) > plen)
                     break;
                  if (dtype == 0x04 && dlen >= 9) {
                     if (first_cls == 0xFE)
                        first_cls = probe[pi + 5];
                     if (probe[pi + 5] == 0xFF)
                        has_vend = 1;
                  }
                  pi = (USHORT)(pi + dlen);
               }
            }
            if (has_vend)
               fl |= 0x01;

            if (!g_usbdev.attached &&
                di.descriptor.idVendor  == R8152_VID_REALTEK &&
                di.descriptor.idProduct == R8152_PID_RTL8156) {
               USHORT tot;

               fl |= 0x02;
               rt_setmem(&g_usbdev, 0, (USHORT)sizeof(g_usbdev));
               g_usbdev.pDevInfo  = cd.pDeviceInfo;
               g_usbdev.ctrlId    = di.ctrlID;
               g_usbdev.devAddr   = di.deviceAddress;
               g_usbdev.portNum   = di.portNum;
               g_usbdev.bcdUSB    = di.descriptor.bcdUSB;
               g_usbdev.bcdDevice = di.descriptor.bcdDevice;
               g_usbdev.idVendor        = di.descriptor.idVendor;
               g_usbdev.idProduct       = di.descriptor.idProduct;
               g_usbdev.bNumConfigs     = di.descriptor.bNumConfigurations;
               g_usbdev.origConfigValue = di.bConfigurationValue ? di.bConfigurationValue : desc_cfg;
               g_usbdev.origBulkIf      = 0xFF;
               g_usbdev.origBulkAlt     = 0xFF;
               if (di.descriptor.bcdUSB >= 0x0300 && di.descriptor.bMaxPacketSize0 == 9)
                  g_usbdev.ep0Mps = 512;
               else if (di.descriptor.bMaxPacketSize0 >= 8 && di.descriptor.bMaxPacketSize0 <= 64)
                  g_usbdev.ep0Mps = di.descriptor.bMaxPacketSize0;
               else
                  g_usbdev.ep0Mps = 64;

               tot = probe_tot;
               if (tot == 0 || tot > sizeof(g_usbdev.cfgDesc))
                  tot = (USHORT)sizeof(g_usbdev.cfgDesc);
               copy_from_sel16(g_usbdev.cfgDesc, di_sel, cfg_off, tot);
               g_usbdev.cfgDescLen = tot;

               /* Record which (iface, alt) in USBD's initial config owns Bulk-IN/OUT endpoints */
               {
                  USHORT ci = 0;
                  UCHAR  cur_if = 0, cur_alt = 0;
                  while ((USHORT)(ci + 2) <= tot) {
                     UCHAR dlen = g_usbdev.cfgDesc[ci];
                     UCHAR dtype = g_usbdev.cfgDesc[ci + 1];
                     if (dlen < 2 || (USHORT)(ci + dlen) > tot)
                        break;
                     if (dtype == 0x04 && dlen >= 9) {
                        cur_if  = g_usbdev.cfgDesc[ci + 2];
                        cur_alt = g_usbdev.cfgDesc[ci + 3];
                     } else if (dtype == 0x05 && dlen >= 7 && (UCHAR)(g_usbdev.cfgDesc[ci + 3] & 0x03) == 0x02) {
                        UCHAR addr = g_usbdev.cfgDesc[ci + 2];
                        if (g_usbdev.origBulkAlt == 0xFF) {
                           g_usbdev.origBulkIf  = cur_if;
                           g_usbdev.origBulkAlt = cur_alt;
                        }
                        if (cur_if == g_usbdev.origBulkIf && cur_alt == g_usbdev.origBulkAlt) {
                           if (addr & 0x80)
                              g_usbdev.origEpIn  = (UCHAR)(addr & 0x0F);
                           else
                              g_usbdev.origEpOut = (UCHAR)(addr & 0x0F);
                        }
                     }
                     ci = (USHORT)(ci + dlen);
                  }
               }

               if (parse_cfg_desc(&g_usbdev) == 0) {
                  g_usbdev.attached = 1;
                  rt_setmem(g_tgl_out, 0, (USHORT)sizeof(g_tgl_out));
                  rt_setmem(g_tgl_in,  0, (USHORT)sizeof(g_tgl_in));
                  g_hw_ready  = 0;
                  g_hw_failed = 0;
                  st = USB_IDC_RC_OK;
                  fl |= 0x04;
               } else {
                  g_usbdev.pDevInfo   = 0UL;
                  g_usbdev.cfgDescLen = 0;
               }
            }

            if (g_usb_chk_logged < USB_CHK_LOG_MAX) {
               usb_chk_entry_t *e = &g_usb_chk_log[g_usb_chk_logged++];
               e->vid      = di.descriptor.idVendor;
               e->pid      = di.descriptor.idProduct;
               e->bcdUSB   = di.descriptor.bcdUSB;
               e->bNumCfg  = di.descriptor.bNumConfigurations;
               e->diCfg    = di.bConfigurationValue;
               e->diIf     = di.bInterfaceNumber;
               e->descType = desc_type;
               e->descCfg  = desc_cfg;
               e->firstCls = first_cls;
               e->flags    = fl;
               e->descTot  = probe_tot;
            }
         }
      }
      copy_to_sel16(rp_sel, (USHORT)(rp_off + 3), &st, (USHORT)sizeof(st));
      break;
   }

   case USB_IDC_FUNCTION_DETDEV: {
      RT_USBDETACH dd;

      g_usb_det_cnt++;
      if (!g_usbdev.attached || !FP16_VALID(rp.ParmPacket))
         break;
      copy_from_sel16(&dd, FP16_SEL(rp.ParmPacket), FP16_OFF(rp.ParmPacket), (USHORT)sizeof(dd));
      if (dd.controllerId != g_usbdev.ctrlId || dd.deviceAddress != g_usbdev.devAddr)
         break;
      g_rx_run            = 0;
      g_usbdev.attached   = 0;
      g_usbdev.pDevInfo   = 0UL;
      g_usbdev.cfgDescLen = 0;
      usb_tx_reset();
      r8152_on_detach();
      break;
   }

   default:
      break;
   }
}

void __cdecl rt_idc32(FARPTR16 rp_fp16)
{
   USHORT sp = rt_getsp(), ss = rt_getss();

   rt_atomic_inc(&g_cb_depth);
   g_cb_tot++;
   if (g_cb_depth > g_cb_max)
      g_cb_max = g_cb_depth;
   if (ss == g_last_ss && sp < g_last_sp && (USHORT)(g_last_sp - sp) < 8192U && g_cb_depth > 1)
      g_cb_rec++;
   g_last_sp = sp;
   g_last_ss = ss;
   if (sp < g_sp_min)
      g_sp_min = sp;
   if (sp > g_sp_max)
      g_sp_max = sp;
   idc_body(rp_fp16);
   rt_atomic_dec(&g_cb_depth);
}

/* ===== asynchronous bulk RX / TX (data path) ========================================= */
#define TAG_RX    1
#define TAG_TX0   2

static UCHAR    g_rx_ep;
static USHORT   g_rx_mps = 512;
USHORT          g_rx_run, g_rx_err, g_rx_errtot;
static USHORT   g_rx_fail, g_rx_lastrc, g_rx_laststat, g_rx_lastn;
static USHORT   g_tx_stat;
ULONG           g_rx_done_cnt, g_tx_sub_cnt, g_tx_cmp_cnt;
USHORT          g_tx_reclaims;

USHORT usb_ep_info(USHORT what)
{
   if (what == 69) return g_tx_reclaims;
   if (what == 70) return g_cancel_rc;
   if (what == 71) return g_stale;
   if (what == 65) return g_tx_busy;
   if (what == 66) return (USHORT)g_tx_sub_cnt;
   if (what == 67) return (USHORT)g_tx_cmp_cnt;
   if (what == 68) return g_tx_stat;
   if (what == 60) return g_cb_max;
   if (what == 61) return g_cb_rec;
   if (what == 62) return g_sp_min;
   if (what == 63) return g_sp_max;
   if (what == 64) return g_cb_tot;
   if (what == 10) return g_rx_run;
   if (what == 11) return g_rx_fail;
   if (what == 12) return g_rx_lastrc;
   if (what == 13) return g_rx_laststat;
   if (what == 14) return g_rx_lastn;
   if (what == 15) return (USHORT)g_rx_done_cnt;
   if (what == 16) return g_tgl_bad;
   if (what == 17) return (USHORT)((g_tgl_ret << 4) | g_tgl_pred);
   if (what == 19) return g_rp_none;
   if (what == 20) return g_txq_reenter;
   if (what == 21) return g_cpu_tx;
   if (what == 22) return g_txq_tmo;
   if (!g_usbdev.attached)
      return 0xFFFF;
   if (what == 0) return g_usbdev.ctrlId;
   if (what == 1) return g_usbdev.portNum;
   if (what == 2) return g_usbdev.epBulkInMps;
   if (what == 3) return g_usbdev.epBulkOutMps;
   return 0xFFFF;
}

typedef struct _txagg {
   volatile UCHAR busy;
   UCHAR          ep;
   UCHAR          tgl0;
   ULONG          t0;
} txagg_t;
static txagg_t        g_txa[USB_TXAGG_SLOTS];
static UCHAR          g_txq_busy[USB_TXQ_SLOTS];
static USHORT         g_txq_hint;
static UCHAR          g_txf_slot[USB_TXQ_SLOTS];
static USHORT         g_txf_len[USB_TXQ_SLOTS];
static USHORT         g_txf_head, g_txf_tail;
static UCHAR          g_txf_ep;
static volatile UCHAR g_tx_kick_pend;
#define TX_STUCK_MS 2000UL
USHORT                g_tx_busy, g_tx_err;

int usb_rx_start(usb_dev_t *dev, UCHAR ep)
{
   RT_USBRB *rb;
   USHORT st;

   if (!g_usb16 || !g_usb_rx_va || !dev->attached)
      return -1;

   rb = &g_usb16->rx_rb;
   rt_setmem(rb, 0, (USHORT)sizeof(*rb));
   rb->controllerId  = dev->ctrlId;
   rb->deviceAddress = dev->devAddr;
   rb->endPointId    = ep;
   rb->flags         = (USHORT)(USRB_FLAGS_DET_BULK | USRB_FLAGS_TTYPE_IN);
   if (g_tgl_in[ep & 0x0F])
      rb->flags |= USRB_FLAGS_DET_DTGGLEON;
   rb->buffer1       = dma_rx_fp16();
   rb->buffer1Length = (USHORT)g_usb_rx_size;
   rb->serviceTime   = USB_DEFAULT_SRV_INTV;
   g_rx_mps          = ep_mps(dev, ep, 1);
   rb->maxPacketSize = g_rx_mps;
   rb->maxErrorCount = USB_MAX_ERROR_COUNT;
   rb->requestData1  = TAG_RX;
   rb->usbIDC        = idc_addr();
   rb->usbDS         = g_data16_sel;
   rb->category      = USB_IDC_CATEGORY_CLIENT;
   rb->altInterface  = dev->usbdAltIntf;
   g_rx_ep  = ep;
   g_rx_run = 1;
   st = usbd_call(USB_IDC_FUNCTION_ACCIO, usb16_fp16(rb));
   if ((st & STERR) && g_usb_rx_size > USBDMA_RX_FALLBACK) {
      g_usb_rx_size     = USBDMA_RX_FALLBACK;
      rb->buffer1Length = (USHORT)g_usb_rx_size;
      st = usbd_call(USB_IDC_FUNCTION_ACCIO, usb16_fp16(rb));
   }
   if (st == (USHORT)(STDON | STERR | 0x18) && dev->origBulkAlt != 0xFF) {
      UCHAR alt2 = (UCHAR)(dev->usbdAltIntf ? 0 : dev->origBulkAlt);
      g_rx_lastrc = st;
      rb->altInterface = alt2;
      st = usbd_call(USB_IDC_FUNCTION_ACCIO, usb16_fp16(rb));
      g_rx_lastrc2 = st;
      if (!(st & STERR))
         dev->usbdAltIntf = alt2;
   }
   if (st & STERR) {
      g_rx_run = 0;
      g_rx_fail++;
      g_rx_lastrc = st;
      return -1;
   }
   return 0;
}

void usb_rx_stop(void)
{
   g_rx_run = 0;
}

void usb_rx_cancel(usb_dev_t *dev)
{
   g_rx_run = 0;
   if (!g_usb16 || !dev || !dev->attached)
      return;
   g_usb16->cancel_rx.controllerId  = dev->ctrlId;
   g_usb16->cancel_rx.deviceAddress = dev->devAddr;
   g_usb16->cancel_rx.endPointId    = dev->epBulkIn;
   usbd_call(USB_IDC_FUNCTION_CANCEL, usb16_fp16(&g_usb16->cancel_rx));
}

USHORT usb_tx_qdepth(void)
{
   return (USHORT)(g_txf_head - g_txf_tail);
}

int usb_tx_stuck(void)
{
   ULONG  now = dd_ms();
   USHORT u;

   if (now == 0)
      return 0;
   for (u = 0; u < USB_TXAGG_SLOTS; u++)
      if (g_txa[u].busy && g_txa[u].t0 != 0 && (long)(now - g_txa[u].t0) > (long)TX_STUCK_MS)
         return 1;
   return 0;
}

void usb_tx_reclaim(void)
{
   ULONG  now = dd_ms(), oldest;
   USHORT u, j, fl;
   UCHAR  ep, tg;

   if (now == 0 || !g_usbdev.attached || !usb_tx_stuck())
      return;
   fl = usb_txq_lock();
   if (fl == 0xFFFF)
      return;
   for (u = 0; u < USB_TXAGG_SLOTS; u++) {
      if (!g_txa[u].busy || g_txa[u].t0 == 0 || (long)(now - g_txa[u].t0) <= (long)TX_STUCK_MS)
         continue;
      ep = g_txa[u].ep;
      tg = g_txa[u].tgl0;
      oldest = g_txa[u].t0;
      for (j = 0; j < USB_TXAGG_SLOTS; j++)
         if (g_txa[j].busy && g_txa[j].t0 != 0 && g_txa[j].ep == ep && (long)(g_txa[j].t0 - oldest) < 0L) {
            oldest = g_txa[j].t0;
            tg = g_txa[j].tgl0;
         }
      for (j = 0; j < USB_TXAGG_SLOTS; j++)
         if (g_txa[j].busy && g_txa[j].t0 != 0 && g_txa[j].ep == ep)
            g_txa[j].t0 = now;
      g_usb16->cancel_tx.controllerId  = g_usbdev.ctrlId;
      g_usb16->cancel_tx.deviceAddress = g_usbdev.devAddr;
      g_usb16->cancel_tx.endPointId    = ep;
      usbd_call(USB_IDC_FUNCTION_CANCEL, usb16_fp16(&g_usb16->cancel_tx));
      g_tgl_out[ep & 0x0F] = tg;
      g_tx_reclaims++;
   }
   usb_txq_unlock(fl);
}

USHORT usb_tx_alloc(void)
{
   USHORT i, start;

   if (!g_usb_txq_va)
      return 0xFFFF;
   start = g_txq_hint;
   for (i = 0; i < USB_TXQ_SLOTS; i++) {
      USHORT idx = (USHORT)((start + i) & (USB_TXQ_SLOTS - 1));
      if (!g_txq_busy[idx] && !rt_tas(&g_txq_busy[idx])) {
         g_txq_hint = (USHORT)((idx + 1) & (USB_TXQ_SLOTS - 1));
         return idx;
      }
   }
   return 0xFFFF;
}

UCHAR *usb_tx_buf(USHORT slot)
{
   return g_usb_txq_va + (ULONG)slot * USB_TXQ_STRIDE;
}

void usb_tx_release(USHORT slot)
{
   if (slot < USB_TXQ_SLOTS)
      g_txq_busy[slot] = 0;
}

void usb_tx_reset(void)
{
   USHORT i;

   g_txf_head = 0;
   g_txf_tail = 0;
   g_tx_kick_pend = 0;
   for (i = 0; i < USB_TXQ_SLOTS; i++)
      g_txq_busy[i] = 0;
   for (i = 0; i < USB_TXAGG_SLOTS; i++)
      g_txa[i].busy = 0;
   g_tx_busy = 0;
}

/* Pack queued TX frames (4-byte aligned, up to 16 KB) into idle Bulk-OUT agg URBs */
static void usb_tx_kick_locked(usb_dev_t *dev)
{
   USHORT u, mps;

   if (!g_usb16 || !g_usb_txa_va[0] || !dev || !dev->attached)
      return;
   mps = ep_mps(dev, g_txf_ep, 0);

   while (g_txf_tail != g_txf_head) {
      UCHAR    *dst;
      RT_USBRB *rb;
      USHORT    off = 0, pkts = 0, st;

      for (u = 0; u < USB_TXAGG_SLOTS; u++)
         if (!g_txa[u].busy)
            break;
      if (u == USB_TXAGG_SLOTS)
         break;

      dst = dma_txa_va(u);
      while (g_txf_tail != g_txf_head) {
         USHORT idx  = (USHORT)(g_txf_tail & (USB_TXQ_SLOTS - 1));
         USHORT s    = g_txf_slot[idx];
         USHORT need = g_txf_len[idx];
         USHORT aoff = (USHORT)((off + 3U) & ~3U);

         if ((ULONG)aoff + (ULONG)need > (ULONG)USB_TXAGG_SZ)
            break;
         /* Avoid ending a multi-frame aggregated URB on an exact USB MPS boundary */
         if (pkts > 0 && mps > 0 && (((USHORT)(aoff + need)) % mps) == 0)
            break;
         if (aoff > off)
            rt_setmem(dst + off, 0, (USHORT)(aoff - off));
         rt_movmem(dst + aoff, usb_tx_buf(s), need);
         off = (USHORT)(aoff + need);
         g_txf_tail++;
         usb_tx_release(s);
         pkts++;
      }
      if (off == 0)
         break;

      rb = &g_usb16->tx_rb[u];
      rt_setmem(rb, 0, (USHORT)sizeof(*rb));
      rb->controllerId  = dev->ctrlId;
      rb->deviceAddress = dev->devAddr;
      rb->endPointId    = g_txf_ep;
      rb->flags         = (USHORT)(USRB_FLAGS_DET_BULK | USRB_FLAGS_TTYPE_OUT);
      if (g_tgl_out[g_txf_ep & 0x0F])
         rb->flags |= USRB_FLAGS_DET_DTGGLEON;
      rb->buffer1       = dma_txa_fp16(u);
      rb->buffer1Length = off;
      rb->serviceTime   = USB_DEFAULT_SRV_INTV;
      rb->maxPacketSize = mps;
      rb->maxErrorCount = USB_MAX_ERROR_COUNT;
      rb->requestData1  = (ULONG)(TAG_TX0 + u);
      rb->usbIDC        = idc_addr();
      rb->usbDS         = g_data16_sel;
      rb->category      = USB_IDC_CATEGORY_CLIENT;
      rb->altInterface  = dev->usbdAltIntf;

      g_txa[u].ep   = g_txf_ep;
      g_txa[u].tgl0 = g_tgl_out[g_txf_ep & 0x0F];
      g_txa[u].t0   = dd_ms();
      g_txa[u].busy = 1;
      rt_atomic_inc(&g_tx_busy);

      st = usbd_call(USB_IDC_FUNCTION_ACCIO, usb16_fp16(rb));
      if (st & STERR) {
         if (g_txa[u].busy) {
            g_txa[u].busy = 0;
            rt_atomic_dec(&g_tx_busy);
         }
         g_tx_err++;
         g_tx_lastrc = st;
         break;
      }
      g_tgl_out[g_txf_ep & 0x0F] ^= (UCHAR)(tgl_packets(off, mps) & 1);
      g_tx_sub_cnt++;
   }
}

static void usb_tx_kick(usb_dev_t *dev)
{
   USHORT fl = usb_txq_lock();

   if (fl == 0xFFFF) {
      g_tx_kick_pend = 1;
      return;
   }
   for (;;) {
      g_tx_kick_pend = 0;
      usb_tx_kick_locked(dev);
      usb_txq_unlock(fl);
      if (!g_tx_kick_pend)
         break;
      fl = usb_txq_lock();
      if (fl == 0xFFFF)
         break;
   }
}

int usb_tx_submit(usb_dev_t *dev, UCHAR ep, USHORT slot, USHORT len)
{
   USHORT fl;

   if (!g_usb16 || !g_usb_txa_va[0] || !dev || !dev->attached) {
      usb_tx_release(slot);
      return -1;
   }
   fl = usb_txq_lock();
   if (fl == 0xFFFF) {
      usb_tx_release(slot);
      return -2;
   }
   g_txf_ep = ep;
   g_txf_slot[g_txf_head & (USB_TXQ_SLOTS - 1)] = (UCHAR)slot;
   g_txf_len[g_txf_head & (USB_TXQ_SLOTS - 1)]  = len;
   g_txf_head++;

   for (;;) {
      g_tx_kick_pend = 0;
      usb_tx_kick_locked(dev);
      usb_txq_unlock(fl);
      if (!g_tx_kick_pend)
         break;
      fl = usb_txq_lock();
      if (fl == 0xFFFF)
         break;
   }
   return 0;
}

static void async_complete(RT_USBRB *rb)
{
   ULONG tag = rb->requestData1;

   if (tag == TAG_RX) {
      USHORT n = (USHORT)rb->buffer1Length;

      g_rx_done_cnt++;
      g_rx_laststat = (USHORT)rb->status;
      g_rx_lastn = n;
      if (rb->status == 0) {
         UCHAR pred = (UCHAR)(g_tgl_in[g_rx_ep & 0x0F] ^ (tgl_packets(n, g_rx_mps) & 1));
         UCHAR ret  = (UCHAR)((rb->flags & USRB_FLAGS_DET_DTGGLEON) ? 1 : 0);

         g_tgl_pred = pred;
         g_tgl_ret  = ret;
         if (ret == pred)
            g_tgl_bad++;
         g_tgl_in[g_rx_ep & 0x0F] = pred;
      }
      if (rb->status == 0 && n > 0 && (ULONG)n <= g_usb_rx_size) {
         g_rx_err = 0;
         r8152_rx_feed(dma_rx_va(), n);
      } else if (rb->status != 0) {
         g_rx_err++;
         g_rx_errtot++;
      }
      if (g_rx_run && g_usbdev.attached && g_rx_err < 16)
         usb_rx_start(&g_usbdev, g_rx_ep);
      else if (g_rx_run) {
         g_rx_run = 0;
         tcom('!'); tcom('R');
      }
   } else if (tag >= TAG_TX0 && tag < (ULONG)(TAG_TX0 + USB_TXAGG_SLOTS)) {
      USHORT u = (USHORT)(tag - TAG_TX0);
      g_tx_cmp_cnt++;
      g_tx_stat = (USHORT)rb->status;
      if (rb->status != 0)
         g_tx_err++;
      if (g_txa[u].busy) {
         g_txa[u].busy = 0;
         rt_atomic_dec(&g_tx_busy);
      }
      if (g_txf_tail != g_txf_head && g_usbdev.attached)
         usb_tx_kick(&g_usbdev);
   }
}
