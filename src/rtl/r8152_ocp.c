/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * r8152_ocp.c - Control-endpoint PLA/USB/OCP/SRAM/MDIO register access for Realtek
 * RTL8152/RTL8153/RTL8156 adapters, ported from Linux drivers/net/usb/r8152.c.
 */
#include "r8152.h"

int get_registers(r8152_t *tp, USHORT value, USHORT index, USHORT size, void *data)
{
   int ret;

   if (!tp || !tp->udev || !tp->udev->attached || tp->inaccessible) {
      if (data && size)
         rt_setmem(data, 0xFF, size);
      return -1;
   }

   usb_xfer_lock();
   ret = usb_ctrl_msg(tp->udev, RTL8152_REQT_READ, RTL8152_REQ_GET_REGS,
                      value, index, data, size);
   usb_xfer_unlock();

   if (ret < 0) {
      if (data && size)
         rt_setmem(data, 0xFF, size);
      if (!tp->udev->attached)
         tp->inaccessible = 1;
   }
   return ret;
}

int set_registers(r8152_t *tp, USHORT value, USHORT index, USHORT size, const void *data)
{
   int ret;

   if (!tp || !tp->udev || !tp->udev->attached || tp->inaccessible)
      return -1;

   usb_xfer_lock();
   ret = usb_ctrl_msg(tp->udev, RTL8152_REQT_WRITE, RTL8152_REQ_SET_REGS,
                      value, index, (void *)data, size);
   usb_xfer_unlock();

   if (ret < 0 && !tp->udev->attached)
      tp->inaccessible = 1;
   return ret;
}

int generic_ocp_read(r8152_t *tp, USHORT index, USHORT size, void *data, USHORT type)
{
   USHORT limit = 64;
   UCHAR *p = (UCHAR *)data;
   int ret = 0;

   if (tp->inaccessible)
      return -1;
   if ((size & 3) || !size || (index & 3) || !data)
      return -1;
   if ((ULONG)index + (ULONG)size > 0xFFFFUL)
      return -1;

   while (size) {
      USHORT n = (size < limit) ? size : limit;

      ret = get_registers(tp, index, type, n, p);
      if (ret < 0)
         break;

      index = (USHORT)(index + n);
      p    += n;
      size  = (USHORT)(size - n);
   }
   return ret;
}

int generic_ocp_write(r8152_t *tp, USHORT index, USHORT byteen, USHORT size,
                      const void *data, USHORT type)
{
   int ret = 0;
   USHORT byteen_start, byteen_end, byen;
   USHORT limit = 512;
   const UCHAR *p = (const UCHAR *)data;

   if (tp->inaccessible)
      return -1;
   if ((size & 3) || !size || (index & 3) || !data)
      return -1;
   if ((ULONG)index + (ULONG)size > 0xFFFFUL)
      return -1;

   byteen_start = (USHORT)(byteen & BYTE_EN_START_MASK);
   byteen_end   = (USHORT)(byteen & BYTE_EN_END_MASK);
   byen         = (USHORT)(byteen_start | (byteen_start << 4));

   if (byen != BYTE_EN_DWORD) {
      ret = set_registers(tp, index, (USHORT)(type | byen), 4, p);
      if (ret < 0)
         return ret;
      index = (USHORT)(index + 4);
      p    += 4;
      size  = (USHORT)(size - 4);
   }

   if (size) {
      byen = (USHORT)(byteen_end | (byteen_end >> 4));
      if (byen != BYTE_EN_DWORD)
         size = (USHORT)(size - 4);

      while (size) {
         USHORT n = (size < limit) ? size : limit;

         ret = set_registers(tp, index, (USHORT)(type | BYTE_EN_DWORD), n, p);
         if (ret < 0)
            return ret;
         index = (USHORT)(index + n);
         p    += n;
         size  = (USHORT)(size - n);
      }

      if (byen != BYTE_EN_DWORD)
         ret = set_registers(tp, index, (USHORT)(type | byen), 4, p);
   }
   return ret;
}

int pla_ocp_read(r8152_t *tp, USHORT index, USHORT size, void *data)
{
   return generic_ocp_read(tp, index, size, data, MCU_TYPE_PLA);
}

int pla_ocp_write(r8152_t *tp, USHORT index, USHORT byteen, USHORT size, const void *data)
{
   return generic_ocp_write(tp, index, byteen, size, data, MCU_TYPE_PLA);
}

int usb_ocp_write(r8152_t *tp, USHORT index, USHORT byteen, USHORT size, const void *data)
{
   return generic_ocp_write(tp, index, byteen, size, data, MCU_TYPE_USB);
}

ULONG ocp_read_dword(r8152_t *tp, USHORT type, USHORT index)
{
   ULONG data = 0;

   generic_ocp_read(tp, index, (USHORT)sizeof(data), &data, type);
   return data;
}

void ocp_write_dword(r8152_t *tp, USHORT type, USHORT index, ULONG data)
{
   generic_ocp_write(tp, index, BYTE_EN_DWORD, (USHORT)sizeof(data), &data, type);
}

USHORT ocp_read_word(r8152_t *tp, USHORT type, USHORT index)
{
   ULONG data = 0;
   USHORT byen = BYTE_EN_WORD;
   UCHAR shift = (UCHAR)(index & 2);

   index &= (USHORT)~3U;
   byen <<= shift;

   generic_ocp_read(tp, index, (USHORT)sizeof(data), &data, (USHORT)(type | byen));
   data >>= (shift * 8);
   return (USHORT)(data & 0xFFFFUL);
}

void ocp_write_word(r8152_t *tp, USHORT type, USHORT index, ULONG data)
{
   ULONG tmp = data & 0xFFFFUL;
   USHORT byen = BYTE_EN_WORD;
   UCHAR shift = (UCHAR)(index & 2);

   if (index & 2) {
      byen <<= shift;
      tmp  <<= (shift * 8);
      index &= (USHORT)~3U;
   }
   generic_ocp_write(tp, index, byen, (USHORT)sizeof(tmp), &tmp, type);
}

UCHAR ocp_read_byte(r8152_t *tp, USHORT type, USHORT index)
{
   ULONG data = 0;
   UCHAR shift = (UCHAR)(index & 3);

   index &= (USHORT)~3U;
   generic_ocp_read(tp, index, (USHORT)sizeof(data), &data, type);
   data >>= (shift * 8);
   return (UCHAR)(data & 0xFFUL);
}

void ocp_write_byte(r8152_t *tp, USHORT type, USHORT index, ULONG data)
{
   ULONG tmp = data & 0xFFUL;
   USHORT byen = BYTE_EN_BYTE;
   UCHAR shift = (UCHAR)(index & 3);

   if (index & 3) {
      byen <<= shift;
      tmp  <<= (shift * 8);
      index &= (USHORT)~3U;
   }
   generic_ocp_write(tp, index, byen, (USHORT)sizeof(tmp), &tmp, type);
}

void ocp_dword_w0w1(r8152_t *tp, USHORT type, USHORT index, ULONG clear, ULONG set)
{
   ULONG v = ocp_read_dword(tp, type, index);
   v = (v & ~clear) | set;
   ocp_write_dword(tp, type, index, v);
}

void ocp_word_w0w1(r8152_t *tp, USHORT type, USHORT index, USHORT clear, USHORT set)
{
   USHORT v = ocp_read_word(tp, type, index);
   v = (USHORT)((v & ~clear) | set);
   ocp_write_word(tp, type, index, v);
}

void ocp_byte_w0w1(r8152_t *tp, USHORT type, USHORT index, UCHAR clear, UCHAR set)
{
   UCHAR v = ocp_read_byte(tp, type, index);
   v = (UCHAR)((v & ~clear) | set);
   ocp_write_byte(tp, type, index, v);
}

void ocp_dword_clr_bits(r8152_t *tp, USHORT type, USHORT index, ULONG clear)
{
   ocp_dword_w0w1(tp, type, index, clear, 0);
}

void ocp_dword_set_bits(r8152_t *tp, USHORT type, USHORT index, ULONG set)
{
   ocp_dword_w0w1(tp, type, index, 0, set);
}

void ocp_word_clr_bits(r8152_t *tp, USHORT type, USHORT index, USHORT clear)
{
   ocp_word_w0w1(tp, type, index, clear, 0);
}

void ocp_word_set_bits(r8152_t *tp, USHORT type, USHORT index, USHORT set)
{
   ocp_word_w0w1(tp, type, index, 0, set);
}

int ocp_word_test_and_clr_bits(r8152_t *tp, USHORT type, USHORT index, USHORT clear)
{
   USHORT v = ocp_read_word(tp, type, index);
   if (v & clear)
      ocp_write_word(tp, type, index, (USHORT)(v & ~clear));
   return (int)(v & clear);
}

void ocp_byte_clr_bits(r8152_t *tp, USHORT type, USHORT index, UCHAR clear)
{
   ocp_byte_w0w1(tp, type, index, clear, 0);
}

void ocp_byte_set_bits(r8152_t *tp, USHORT type, USHORT index, UCHAR set)
{
   ocp_byte_w0w1(tp, type, index, 0, set);
}

USHORT ocp_reg_read(r8152_t *tp, USHORT addr)
{
   USHORT ocp_base, ocp_index;

   ocp_base = (USHORT)(addr & 0xF000U);
   if (ocp_base != tp->ocp_base) {
      ocp_write_word(tp, MCU_TYPE_PLA, PLA_OCP_GPHY_BASE, ocp_base);
      tp->ocp_base = ocp_base;
   }
   ocp_index = (USHORT)((addr & 0x0FFFU) | 0xB000U);
   return ocp_read_word(tp, MCU_TYPE_PLA, ocp_index);
}

void ocp_reg_write(r8152_t *tp, USHORT addr, USHORT data)
{
   USHORT ocp_base, ocp_index;

   ocp_base = (USHORT)(addr & 0xF000U);
   if (ocp_base != tp->ocp_base) {
      ocp_write_word(tp, MCU_TYPE_PLA, PLA_OCP_GPHY_BASE, ocp_base);
      tp->ocp_base = ocp_base;
   }
   ocp_index = (USHORT)((addr & 0x0FFFU) | 0xB000U);
   ocp_write_word(tp, MCU_TYPE_PLA, ocp_index, data);
}

void ocp_reg_w0w1(r8152_t *tp, USHORT addr, USHORT clear, USHORT set)
{
   USHORT v = ocp_reg_read(tp, addr);
   v = (USHORT)((v & ~clear) | set);
   ocp_reg_write(tp, addr, v);
}

void ocp_reg_clr_bits(r8152_t *tp, USHORT addr, USHORT clear)
{
   ocp_reg_w0w1(tp, addr, clear, 0);
}

void ocp_reg_set_bits(r8152_t *tp, USHORT addr, USHORT set)
{
   ocp_reg_w0w1(tp, addr, 0, set);
}

void sram_write(r8152_t *tp, USHORT addr, USHORT data)
{
   ocp_reg_write(tp, OCP_SRAM_ADDR, addr);
   ocp_reg_write(tp, OCP_SRAM_DATA, data);
}

USHORT sram_read(r8152_t *tp, USHORT addr)
{
   ocp_reg_write(tp, OCP_SRAM_ADDR, addr);
   return ocp_reg_read(tp, OCP_SRAM_DATA);
}

void sram_write_w0w1(r8152_t *tp, USHORT addr, USHORT clear, USHORT set)
{
   USHORT v = sram_read(tp, addr);
   v = (USHORT)((v & ~clear) | set);
   ocp_reg_write(tp, OCP_SRAM_DATA, v);
}

void sram_clr_bits(r8152_t *tp, USHORT addr, USHORT clear)
{
   sram_write_w0w1(tp, addr, clear, 0);
}

void sram_set_bits(r8152_t *tp, USHORT addr, USHORT set)
{
   sram_write_w0w1(tp, addr, 0, set);
}

void sram2_write(r8152_t *tp, USHORT addr, USHORT data)
{
   ocp_reg_write(tp, OCP_SRAM2_ADDR, addr);
   ocp_reg_write(tp, OCP_SRAM2_DATA, data);
}

USHORT sram2_read(r8152_t *tp, USHORT addr)
{
   ocp_reg_write(tp, OCP_SRAM2_ADDR, addr);
   return ocp_reg_read(tp, OCP_SRAM2_DATA);
}

void sram2_write_w0w1(r8152_t *tp, USHORT addr, USHORT clear, USHORT set)
{
   USHORT v = sram2_read(tp, addr);
   v = (USHORT)((v & ~clear) | set);
   ocp_reg_write(tp, OCP_SRAM2_DATA, v);
}

USHORT r8152_mdio_read(r8152_t *tp, USHORT reg_addr)
{
   return ocp_reg_read(tp, (USHORT)(OCP_BASE_MII + reg_addr * 2));
}

void r8152_mdio_write(r8152_t *tp, USHORT reg_addr, USHORT value)
{
   ocp_reg_write(tp, (USHORT)(OCP_BASE_MII + reg_addr * 2), value);
}

void r8152_mdio_clr_bit(r8152_t *tp, USHORT addr, USHORT clear)
{
   USHORT v = r8152_mdio_read(tp, addr);
   r8152_mdio_write(tp, addr, (USHORT)(v & ~clear));
}

void r8152_mdio_set_bit(r8152_t *tp, USHORT addr, USHORT set)
{
   USHORT v = r8152_mdio_read(tp, addr);
   r8152_mdio_write(tp, addr, (USHORT)(v | set));
}

int r8152_mdio_test_and_clr_bit(r8152_t *tp, USHORT addr, USHORT clear)
{
   USHORT v = r8152_mdio_read(tp, addr);
   if (v & clear)
      r8152_mdio_write(tp, addr, (USHORT)(v & ~clear));
   return (int)(v & clear);
}
