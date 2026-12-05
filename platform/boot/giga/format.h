#pragma once
#include "SdramLayout.h"
#include <stddef.h>
#include <stdint.h>

#define GIGA_MANIFEST_ADDRESS 0x90E00000u
#define GIGA_M4_IMAGE_ADDRESS 0x90100000u
#define GIGA_M7_IMAGE_ADDRESS 0x90400000u
#define GIGA_M4_IMAGE_SIZE (GIGA_M7_IMAGE_ADDRESS - GIGA_M4_IMAGE_ADDRESS)
#define GIGA_M7_IMAGE_SIZE (GIGA_MANIFEST_ADDRESS - GIGA_M7_IMAGE_ADDRESS)
#define GIGA_MANIFEST_MAGIC 0x41474947u
#define GIGA_FORMAT_VERSION GIGA_LAYOUT_VERSION
#define GIGA_MAX_SEGMENTS 16u
#define GIGA_COPY 1u
#define GIGA_ZERO 2u
/* Manifest flag bit 0: unchanged wire value; permits the M4 SDRAM code segment. */
#define GIGA_M4_SDRAM_CODE 1u
#define GIGA_HANDOFF_ADDRESS 0x3800F000u
/* Application-private boot identity following the stable 64-byte boot ABI. */
#define GIGA_CRASH_BOOT_ADDRESS (GIGA_HANDOFF_ADDRESS + 64u)
#define GIGA_CRASH_ARMED_ADDRESS (GIGA_CRASH_BOOT_ADDRESS + 8u)
#define GIGA_HANDOFF_MAGIC 0x47424F54u
#define GIGA_MAINTENANCE_TEST_SDRAM 1u

/* Wire format: little-endian 32-bit words. No pointers or native-size fields. */
typedef struct
{
    uint32_t load, run, size, flags;
} GigaSegment;
typedef struct
{
    uint32_t storage, size, crc, entry, vectors, stack, segment_count, flags;
    GigaSegment segments[GIGA_MAX_SEGMENTS];
} GigaImage;
typedef struct
{
    uint32_t magic, version, size, crc;
    uint32_t pair_id[8];
    GigaImage images[2]; /* M4, M7 */
} GigaManifest;
typedef struct
{
    uint32_t magic, m4_entry, m4_vectors, m4_stack, m4_flags, status;
    uint32_t qspi_id, qspi_sfdp, memory_test, maintenance_request;
    uint32_t sdram_phase, sdram_address, sdram_expected, sdram_actual;
    uint32_t sdram_elapsed_ms, sdram_bytes;
} GigaHandoff;

#ifdef __cplusplus
extern "C" {
#endif
uint32_t giga_crc32(const void* data, size_t size);
int giga_manifest_valid(const GigaManifest* manifest);
int giga_image_valid(const GigaImage* image,
                     const uint32_t pair_id[8],
                     const void* payload,
                     size_t available);
#ifdef __cplusplus
}
static_assert(sizeof(GigaManifest) == 624);
static_assert(offsetof(GigaHandoff, maintenance_request) == 0x24);
static_assert(sizeof(GigaHandoff) == 64);
#else
_Static_assert(sizeof(GigaManifest) == 624, "Manifest layout changed");
_Static_assert(offsetof(GigaHandoff, maintenance_request) == 0x24, "Maintenance command offset changed");
_Static_assert(sizeof(GigaHandoff) == 64, "Handoff layout changed");
#endif
