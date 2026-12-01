/* Shared index and LRU for decoded NV2A textures and their D3D11 uploads. */
#ifndef NV2A_TEXTURE_INDEX_H
#define NV2A_TEXTURE_INDEX_H

#define TEX_INDEX_CAPACITY 2048
#define TEX_INDEX_BUCKETS 8192

typedef struct {
    uint16_t bucket, collision, newer, older;
} TexIndexLink;

typedef struct {
    uint16_t buckets[TEX_INDEX_BUCKETS];
    TexIndexLink slots[TEX_INDEX_CAPACITY + 1];  /* zero ends a list */
    uint16_t count, newest, oldest, free_slot;
} TexIndex;

static unsigned tex_index_bucket(uint32_t offset, uint32_t color, uint32_t w,
                                 uint32_t h, uint32_t pitch, unsigned levels)
{
    uint32_t key = offset ^ (color * 0x9E3779B1u) ^ (pitch * 0xC2B2AE35u)
                 ^ (w * 0x85EBCA77u) ^ (h * 0x27D4EB2Fu) ^ (levels * 0x165667B1u);
    key ^= key >> 16;
    return (key * 0x9E3779B1u) >> 19;
}

static void tex_index_touch(TexIndex *index, uint16_t slot)
{
    TexIndexLink *link = &index->slots[slot];
    if (index->newest == slot) return;

    if (link->newer) index->slots[link->newer].older = link->older;
    if (link->older) index->slots[link->older].newer = link->newer;
    if (index->oldest == slot) index->oldest = link->newer;

    link->older = index->newest;
    link->newer = 0;
    if (index->newest) index->slots[index->newest].newer = slot;
    if (!index->oldest) index->oldest = slot;
    index->newest = slot;
}

static uint16_t tex_index_remove_oldest(TexIndex *index)
{
    uint16_t slot = index->oldest;
    TexIndexLink *link = &index->slots[slot];
    uint16_t *old = &index->buckets[link->bucket];
    while (*old != slot) old = &index->slots[*old].collision;
    *old = link->collision;
    index->oldest = link->newer;
    if (index->oldest) index->slots[index->oldest].older = 0;
    else index->newest = 0;
    *link = (TexIndexLink){ .collision = index->free_slot };
    index->free_slot = slot;
    return slot;
}

/* The caller owns the payload at slot - 1 and releases any previous entry. */
static uint16_t tex_index_insert(TexIndex *index, unsigned bucket)
{
    uint16_t slot;
    if (!index->free_slot && index->count == TEX_INDEX_CAPACITY)
        tex_index_remove_oldest(index);
    if (index->free_slot) {
        slot = index->free_slot;
        index->free_slot = index->slots[slot].collision;
    } else {
        slot = ++index->count;
    }

    TexIndexLink *link = &index->slots[slot];
    link->bucket = (uint16_t)bucket;
    link->collision = index->buckets[bucket];
    index->buckets[bucket] = slot;
    tex_index_touch(index, slot);
    return slot;
}

#endif
