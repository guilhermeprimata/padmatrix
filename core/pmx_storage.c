/* PADMATRIX v2.0.0 - Atomic A/B NOR Flash Storage (2 x 16 KiB) with CRC32 & Foreign Guard */
#include "pmx/storage.h"
#include <string.h>

typedef struct {
    uint32_t magic;
    uint32_t format_version;
    uint32_t seq_gen;
    uint32_t payload_bytes;
    uint32_t payload_crc32;
} pmx_slot_hdr_t; /* 20 bytes */

_Static_assert(sizeof(pmx_save_t) + sizeof(pmx_slot_hdr_t) <= 16000u,
               "pmx_save_t exceeds 16 KiB FM-1 isolated Flash slot budget");

/* Single shared scratch buffer in BSS (never used from Audio ISR) to conserve FM-1 SRAM */
static pmx_save_t g_io_tmp;

uint32_t pmx_crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < len; ++i) {
        crc ^= p[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static bool is_foreign_magic(uint32_t m)
{
    return (m != 0xFFFFFFFFu && m != PMX_MAGIC);
}

static bool validate_slot(const pmx_storage_io_t *io, uint32_t slot,
                          pmx_slot_hdr_t *out_hdr, pmx_save_t *out_save)
{
    pmx_slot_hdr_t hdr;
    if (!io->read(slot, 0u, &hdr, sizeof(hdr))) return false;
    if (hdr.magic != PMX_MAGIC) return false;
    if (hdr.format_version != PMX_FORMAT_VERSION) return false;
    if (hdr.payload_bytes != (uint32_t)sizeof(pmx_save_t)) return false;

    if (!io->read(slot, (uint32_t)sizeof(hdr), &g_io_tmp, sizeof(g_io_tmp))) return false;
    if (g_io_tmp.magic != PMX_MAGIC) return false;
    if (pmx_crc32(&g_io_tmp, sizeof(g_io_tmp)) != hdr.payload_crc32) return false;

    if (out_hdr) *out_hdr = hdr;
    if (out_save) *out_save = g_io_tmp;
    return true;
}

bool pmx_storage_load(const pmx_storage_io_t *io, pmx_save_t *out_save, uint32_t *out_seq_gen)
{
    if (!io || !io->read || !out_save || io->slot_count == 0u) return false;

    bool found = false;
    uint32_t best_gen = 0u;
    int best_slot = -1;

    for (uint32_t s = 0u; s < io->slot_count; ++s) {
        pmx_slot_hdr_t hdr;
        if (validate_slot(io, s, &hdr, NULL)) {
            if (!found || hdr.seq_gen > best_gen) {
                found = true;
                best_gen = hdr.seq_gen;
                best_slot = (int)s;
            }
        }
    }
    if (found && best_slot >= 0) {
        pmx_slot_hdr_t hdr;
        if (validate_slot(io, (uint32_t)best_slot, &hdr, out_save)) {
            if (out_seq_gen) *out_seq_gen = best_gen;
            return true;
        }
    }
    return false;
}

pmx_storage_result_t pmx_storage_save(const pmx_storage_io_t *io, const pmx_save_t *save, bool force_overwrite_foreign)
{
    if (!io || !io->read || !io->erase_slot || !io->write || !save || io->slot_count == 0u) {
        return PMX_STORE_ERR_IO;
    }

    uint32_t best_slot = 0u;
    uint32_t best_gen = 0u;
    bool have_valid = false;
    for (uint32_t s = 0u; s < io->slot_count; ++s) {
        pmx_slot_hdr_t hdr;
        if (validate_slot(io, s, &hdr, NULL)) {
            if (!have_valid || hdr.seq_gen > best_gen) {
                have_valid = true;
                best_gen = hdr.seq_gen;
                best_slot = s;
            }
        }
    }

    uint32_t target_slot = have_valid ? ((best_slot + 1u) % io->slot_count) : 0u;

    uint32_t cur_magic = 0xFFFFFFFFu;
    if (!force_overwrite_foreign &&
        io->read(target_slot, 0u, &cur_magic, sizeof(cur_magic)) &&
        is_foreign_magic(cur_magic)) {
        return PMX_STORE_ERR_FOREIGN;
    }

    g_io_tmp = *save;
    g_io_tmp.magic = PMX_MAGIC;

    pmx_slot_hdr_t hdr;
    hdr.magic          = PMX_MAGIC;
    hdr.format_version = PMX_FORMAT_VERSION;
    hdr.seq_gen        = have_valid ? (best_gen + 1u) : 1u;
    hdr.payload_bytes  = (uint32_t)sizeof(pmx_save_t);
    hdr.payload_crc32  = pmx_crc32(&g_io_tmp, sizeof(g_io_tmp));

    if (!io->erase_slot(target_slot)) return PMX_STORE_ERR_IO;
    if (!io->write(target_slot, (uint32_t)sizeof(hdr), &g_io_tmp, sizeof(g_io_tmp))) return PMX_STORE_ERR_IO;
    if (!io->write(target_slot, 0u, &hdr, sizeof(hdr))) return PMX_STORE_ERR_IO;

    return PMX_STORE_OK;
}
