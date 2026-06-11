#include "kinetic_core.h"

void kinetic_core(
    kinetic_desc_t desc,
    const real_t psi_re[KINETIC_MAX_ELEMS],
    const real_t psi_im[KINETIC_MAX_ELEMS],
    const real_t g2kin[KINETIC_MAX_K * KINETIC_MAX_G],
    real_t tpsi_re[KINETIC_MAX_ELEMS],
    real_t tpsi_im[KINETIC_MAX_ELEMS]) {
#pragma HLS INTERFACE s_axilite port=desc bundle=control
#pragma HLS INTERFACE m_axi port=psi_re offset=slave bundle=gmem0 depth=KINETIC_MAX_ELEMS
#pragma HLS INTERFACE m_axi port=psi_im offset=slave bundle=gmem1 depth=KINETIC_MAX_ELEMS
#pragma HLS INTERFACE m_axi port=g2kin offset=slave bundle=gmem2 depth=KINETIC_MAX_K * KINETIC_MAX_G
#pragma HLS INTERFACE m_axi port=tpsi_re offset=slave bundle=gmem3 depth=KINETIC_MAX_ELEMS
#pragma HLS INTERFACE m_axi port=tpsi_im offset=slave bundle=gmem4 depth=KINETIC_MAX_ELEMS
#pragma HLS INTERFACE s_axilite port=psi_re bundle=control
#pragma HLS INTERFACE s_axilite port=psi_im bundle=control
#pragma HLS INTERFACE s_axilite port=g2kin bundle=control
#pragma HLS INTERFACE s_axilite port=tpsi_re bundle=control
#pragma HLS INTERFACE s_axilite port=tpsi_im bundle=control
#pragma HLS INTERFACE s_axilite port=return bundle=control

K_LOOP:
    for (uint32_t k = 0; k < KINETIC_MAX_K; ++k) {
BAND_LOOP:
        for (uint32_t b = 0; b < KINETIC_MAX_BANDS; ++b) {
G_LOOP:
            for (uint32_t g = 0; g < KINETIC_MAX_G; ++g) {
#pragma HLS PIPELINE II=1
                const uint32_t psi_idx =
                    (k * KINETIC_MAX_BANDS + b) * KINETIC_MAX_G + g;
                const uint32_t kin_idx = k * KINETIC_MAX_G + g;

                real_t out_re;
                real_t out_im;
                if (k < desc.num_k && b < desc.num_bands && g < desc.num_g) {
                    const real_t scale = g2kin[kin_idx];
                    out_re = scale * psi_re[psi_idx];
                    out_im = scale * psi_im[psi_idx];
                } else {
                    out_re = 0.0;
                    out_im = 0.0;
                }
                tpsi_re[psi_idx] = out_re;
                tpsi_im[psi_idx] = out_im;
            }
        }
    }
}
