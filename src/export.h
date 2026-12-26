#ifndef EXPORT_H
#define EXPORT_H

#include <stdbool.h>
#include <stdint.h>

extern bool is_exporting; // OPL_Write() goes to the file, and not to the chip

void export_write(uint8_t reg, uint8_t data);

// The whole song as a stream of OPL2 writes, four bytes each: register, value, and the frames
// until the next one (16 bits). It ends in FF FF 00 00, repeated up to a multiple of 512 bytes
bool export_song(void);

#endif // EXPORT_H
