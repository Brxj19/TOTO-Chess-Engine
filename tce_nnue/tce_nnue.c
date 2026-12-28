#include "tce_nnue.h"

#include "tce_nnue_loader.h"
#include "tce_nnue_network.h"

int tce_nnue_load(const char *path)
{
    return tce_nnue_loader_load(path) || tce_nnue_network_prepare();
}

int tce_nnue_wants_kings(void)
{
    const TceNnueFileHeader *header = tce_nnue_loader_header();

    return header && header->format_version == TCE_NNUE_FORMAT_VERSION_CLIPPED;
}

void tce_nnue_free(void)
{
    tce_nnue_network_free();
    tce_nnue_loader_free();
}
