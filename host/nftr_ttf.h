/*
 * host/nftr_ttf.h -- Convert a Nintendo DS 2bpp NFTR bitmap font (a/0/2/3)
 * into an in-memory TrueType (.ttf) outline font for Dear ImGui.
 */

#ifndef EIDOS_HOST_NFTR_TTF_H
#define EIDOS_HOST_NFTR_TTF_H

#include <cstddef>
#include <cstdint>
#include <vector>

bool nftr_build_ttf(const uint8_t *nftr, size_t nftr_size, std::vector<uint8_t> *out_ttf);

#endif /* EIDOS_HOST_NFTR_TTF_H */
