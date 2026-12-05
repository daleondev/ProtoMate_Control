#pragma once

/* GIGA STM32H747 bank 2 sectors 4..7. Bootstraps occupy sector 0 of
 * each bank. Firmware updates must preserve this entire partition. */
#define STORAGE_INTERNAL_ORIGIN 0x08180000u
#define STORAGE_INTERNAL_BYTES 0x00080000u
#define STORAGE_INTERNAL_ERASE_BYTES 0x00020000u
#define STORAGE_INTERNAL_FIRST_SECTOR 4u

/* Dedicated bank 1 crash journals. Normal firmware updates only program
 * sector 0 in either bank. FileX only unlocks bank 2. */
#define CRASH_INTERNAL_ERASE_BYTES 0x00020000u
#define CRASH_M4_FIRST_SECTOR 6u
#define CRASH_M7_FIRST_SECTOR 7u
#define CRASH_M4_ORIGIN 0x080C0000u
#define CRASH_M7_ORIGIN 0x080E0000u
