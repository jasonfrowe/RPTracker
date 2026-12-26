#ifndef FILES_H
#define FILES_H

#include <stdbool.h>
#include <stdint.h>

// The songs and folders to load from
#define FILES_SHOWN 12

extern uint8_t files_count, files_at, files_top;
extern char files_path[128];
extern char files_typed[13];

const char* files_name(uint8_t i);
bool files_is_folder(uint8_t i);

void files_open(void);
void files_cancel(void);         // Back to the folder it was in
const char* files_keys(void);    // Every frame. The song that's chosen, or NULL

#endif // FILES_H
