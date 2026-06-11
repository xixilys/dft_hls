#ifndef KINETIC_CORE_H
#define KINETIC_CORE_H

#include <stdint.h>

typedef double real_t;

struct kinetic_desc_t {
    uint32_t num_k;
    uint32_t num_bands;
    uint32_t num_g;
};

static const int KINETIC_MAX_K = 2;
static const int KINETIC_MAX_BANDS = 4;
static const int KINETIC_MAX_G = 16;
static const int KINETIC_MAX_ELEMS =
    KINETIC_MAX_K * KINETIC_MAX_BANDS * KINETIC_MAX_G;

void kinetic_core(
    kinetic_desc_t desc,
    const real_t psi_re[KINETIC_MAX_ELEMS],
    const real_t psi_im[KINETIC_MAX_ELEMS],
    const real_t g2kin[KINETIC_MAX_K * KINETIC_MAX_G],
    real_t tpsi_re[KINETIC_MAX_ELEMS],
    real_t tpsi_im[KINETIC_MAX_ELEMS]);

#endif
