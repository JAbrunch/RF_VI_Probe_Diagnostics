#ifndef XINTERRUPT_WRAP_H
#define XINTERRUPT_WRAP_H
/* SPI-only subset of the SDT encoding used by the export (IntrId 0x401d). */
#define XGet_IntrId(IntId) ((IntId) & 0xFFFU)
#define XGet_IntrOffset(IntId) 32U
#endif
