#include "tce_nnue.h"

#include "tce_nnue_loader.h"
#include "tce_nnue_network.h"

int tce_nnue_load(const char *path)
{
    return tce_nnue_loader_load(path) || tce_nnue_network_prepare();
}

void tce_nnue_free(void)
{
    tce_nnue_network_free();
    tce_nnue_loader_free();
}
