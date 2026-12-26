#ifndef INSTRUMENTS_H
#define INSTRUMENTS_H

#include <stdint.h>

typedef struct {
    uint8_t m_ave, m_ksl, m_atdec, m_susrel, m_wave;
    uint8_t c_ave, c_ksl, c_atdec, c_susrel, c_wave;
    uint8_t feedback;
} OPL_Patch;

extern const OPL_Patch gm_bank[256];
extern OPL_Patch user_bank[256]; // The song's own copy: what every voice plays from
extern const char* const patch_names[];

#endif // INSTRUMENTS_H
