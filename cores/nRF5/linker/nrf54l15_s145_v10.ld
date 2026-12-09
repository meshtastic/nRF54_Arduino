/* nRF54L15 application with the s145 v10.0.1 SoftDevice.
 * RRAM 0x0-0x8000 is the bootloader (it owns reset), the SoftDevice sits at the top of RRAM. */
SEARCH_DIR(.)
GROUP(-lgcc -lc -lnosys)

MEMORY
{
  /* App FLASH ends at 0x147000, last 28 KB reserved for InternalFS (see __flash_arduino_start). */
  FLASH (rx) : ORIGIN = 0x00008000, LENGTH = 0x13F000
  RAM (rwx) :  ORIGIN = 0x20004800, LENGTH = 0x3B580

  /* Bootloader peer data and double-reset marker, must stay untouched by the app */
  NOINIT (rwx) :  ORIGIN = 0x2003FD80, LENGTH = 0x78

  /* 0x2003FE00-0x20040000: the FLPR saves its context here (VPR00_VPRSAVEADDR) */
}

__softdevice_start__ = 0x0015A800;

INCLUDE "nrf54_common.ld"
