#ifndef OPL_H
#define OPL_H

#include <stdbool.h>
#include <stdint.h>
#include "instruments.h"

// Pitches are a MIDI note plus `fine`, in 1/32 semitones. Volumes are 0-63.

void OPL_Init(void);
void OPL_Write(uint8_t reg, uint8_t data);
void OPL_SetPatch(uint8_t channel, const OPL_Patch* patch, uint8_t volume);
void OPL_SetVolume(uint8_t channel, uint8_t volume);
void OPL_SetKeyLevel(uint8_t channel, uint8_t c_ksl); // Of the carrier, whose volume stays
void OPL_NoteOn(uint8_t channel, uint8_t midi_note, int16_t fine);
void OPL_NoteOff(uint8_t channel);
void OPL_SetPitch(uint8_t channel, uint8_t midi_note, int16_t fine); // Leaves the key as it is
void OPL_HoldKeys(void);      // Notes wait for each other from here
void OPL_ReleaseKeys(void);   // to here
void OPL_ForgetPatches(void); // After user_bank changes
bool OPL_IsKeyOn(uint8_t channel);
void OPL_Mute(void); // All keys off and all levels down, without waiting for releases

extern const uint8_t opl_mod_offsets[9];
extern const uint8_t opl_car_offsets[9];

#endif // OPL_H
