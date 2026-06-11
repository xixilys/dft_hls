#include <cmath>
#include <cstdio>

#include "kinetic_core.h"

static int elem_index(int k, int b, int g) {
    return (k * KINETIC_MAX_BANDS + b) * KINETIC_MAX_G + g;
}

static int kin_index(int k, int g) {
    return k * KINETIC_MAX_G + g;
}

int main() {
    kinetic_desc_t desc;
    desc.num_k = 2;
    desc.num_bands = 3;
    desc.num_g = 11;

    real_t psi_re[KINETIC_MAX_ELEMS];
    real_t psi_im[KINETIC_MAX_ELEMS];
    real_t g2kin[KINETIC_MAX_K * KINETIC_MAX_G];
    real_t tpsi_re[KINETIC_MAX_ELEMS];
    real_t tpsi_im[KINETIC_MAX_ELEMS];

    for (int k = 0; k < KINETIC_MAX_K; ++k) {
        for (int g = 0; g < KINETIC_MAX_G; ++g) {
            g2kin[kin_index(k, g)] = 0.25 + 0.5 * k + 0.125 * g;
        }
    }

    for (int k = 0; k < KINETIC_MAX_K; ++k) {
        for (int b = 0; b < KINETIC_MAX_BANDS; ++b) {
            for (int g = 0; g < KINETIC_MAX_G; ++g) {
                const int idx = elem_index(k, b, g);
                psi_re[idx] = 1.0 + 0.1 * k + 0.01 * b + 0.001 * g;
                psi_im[idx] = -0.5 + 0.2 * k - 0.02 * b + 0.003 * g;
                tpsi_re[idx] = -999.0;
                tpsi_im[idx] = 999.0;
            }
        }
    }

    kinetic_core(desc, psi_re, psi_im, g2kin, tpsi_re, tpsi_im);

    const real_t tol = 1.0e-12;
    int errors = 0;

    for (int k = 0; k < KINETIC_MAX_K; ++k) {
        for (int b = 0; b < KINETIC_MAX_BANDS; ++b) {
            for (int g = 0; g < KINETIC_MAX_G; ++g) {
                const int idx = elem_index(k, b, g);
                real_t exp_re = 0.0;
                real_t exp_im = 0.0;
                if (k < static_cast<int>(desc.num_k) &&
                    b < static_cast<int>(desc.num_bands) &&
                    g < static_cast<int>(desc.num_g)) {
                    const real_t scale = g2kin[kin_index(k, g)];
                    exp_re = scale * psi_re[idx];
                    exp_im = scale * psi_im[idx];
                }

                const real_t err_re = std::fabs(tpsi_re[idx] - exp_re);
                const real_t err_im = std::fabs(tpsi_im[idx] - exp_im);
                if (err_re > tol || err_im > tol) {
                    if (errors < 10) {
                        std::printf(
                            "Mismatch k=%d b=%d g=%d got=(%.17g, %.17g) "
                            "expected=(%.17g, %.17g)\n",
                            k, b, g, tpsi_re[idx], tpsi_im[idx], exp_re,
                            exp_im);
                    }
                    ++errors;
                }
            }
        }
    }

    if (errors != 0) {
        std::printf("FAIL: %d mismatches\n", errors);
        return 1;
    }

    std::printf("PASS: kinetic_core C simulation matched reference\n");
    return 0;
}
