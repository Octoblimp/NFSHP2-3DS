// The effects' textures over a change of texture packs: built and run by
// tools/afxtextures_check.py, which reads the names off the disc. The
// emitter datas stay. Each pack is made as LoaderTexturePack makes it,
// fixed up, then destroyed as UnloaderTexturePack does. Its records' memory
// is kept with its bytes as they were, which is how a heap leaves freed
// memory, so a Texture in an earlier pack's records is one to freed memory.
//
// Input: the count of datas and their texture names, then for each pack its
// count of records and their names. The first pack is never unloaded.
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include "acidsys.h"
#include "texturepack.h"

#define MAX_PACKS 16

static uint32_t next_word(void)
{
    uint32_t v = 0;

    if (scanf("%" SCNx32, &v) != 1) {
        printf("short input\n");
        exit(2);
    }
    return v;
}

int main(void)
{
    static uint8_t blob[64];
    TextureInfo   *table[MAX_PACKS];
    int32_t        num[MAX_PACKS];
    int            nd = (int)next_word(), k, i, packs, bad = 0;

    gTexturePackGoneFn = NULL;
#ifndef WITHOUT_FIX
    gTexturePackGoneFn = afx_forget_textures;
#endif
    for (i = 0; i < nd; i++) {
        AcidEmitterData *d = (AcidEmitterData *)calloc(1, sizeof *d);

        d->TextureNameHash = next_word();
        afx_add_emitter_data(d);
    }
    packs = (int)next_word();
    for (k = 0; k < packs && k < MAX_PACKS; k++) {
        TexturePack *p = (TexturePack *)calloc(1, sizeof *p);
        bNode       *n;
        int          right = 0, none = 0, stale = 0;

        num[k]   = (int32_t)next_word();
        table[k] = (TextureInfo *)calloc((size_t)num[k], sizeof *table[k]);
        for (i = 0; i < num[k]; i++) {
            table[k][i].NameHash  = next_word();
            table[k][i].ImageSize = 1;
        }
        p = texturepack_construct(p, "PACK", "");
        texturepack_attach_texture_table(p, table[k], num[k]);
        texturepack_assign_texture_data(p, blob, 0, (int32_t)sizeof blob);
        afx_update_textures();
        for (n = EmitterDataList.next; n != &EmitterDataList; n = n->next) {
            const AcidEmitterData *d = (const AcidEmitterData *)(void *)n;
            const TextureInfo     *t = (const TextureInfo *)d->Texture;

            if (t == NULL)
                none++;
            else if ((t >= table[k] && t < table[k] + num[k])
                     || (t >= table[0] && t < table[0] + num[0]))
                right++;
            else
                stale++;
        }
        printf("pack %d, %d textures: %d effects have theirs, %d have none, "
               "%d stale\n", k, (int)num[k], right, none, stale);
        bad += stale;
        if (k > 0)
            texturepack_destruct(p, 2);
    }
    return bad != 0;
}
