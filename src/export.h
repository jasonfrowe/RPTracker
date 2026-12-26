#ifndef EXPORT_H
#define EXPORT_H

#include <stdbool.h>
#include <stdint.h>

extern bool is_exporting; // OPL_Write() goes to the file, and not to the chip

void export_write(uint8_t reg, uint8_t data);

// The whole song as a VGM (1.51, YM3812), beside it. It loops
bool export_song(void);

#endif // EXPORT_H
