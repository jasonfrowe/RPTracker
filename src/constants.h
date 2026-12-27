#ifndef CONSTANTS_H
#define CONSTANTS_H

// Text message dimensions
#define MESSAGE_WIDTH  80           // Width of the text message area in characters
#define MESSAGE_HEIGHT 60           // Height of the text message area in characters
#define MESSAGE_LENGTH (MESSAGE_WIDTH * MESSAGE_HEIGHT) // Total number of characters in the message area
#define BYTES_PER_CHAR 3            // Number of bytes per character in text RAM

#define MAX_PATTERNS 32 // Maximum number of patterns

// XRAM map
// 0x0000 patterns (32 x 1440), 0xB400 order list (256), 0xB500 file names, 0xC000 text plane
#define NAMES_XRAM       0xB500  // The load dialog's
#define NAMES_SIZE       (TEXT_CONFIG - NAMES_XRAM)
#define TEXT_CONFIG      0xC000
#define TEXT_ADDR        (TEXT_CONFIG + 16)
#define EXPORT_BUF_XRAM  NAMES_XRAM // Export staging: there's no dialog meanwhile
#define EXPORT_BUF_SIZE  NAMES_SIZE
#define CLIP_XRAM        0xF850  // The clipboard, a pattern, from the end of the text to the OPL2
#define OPL_ADDR         0xFE00  // The OPL2's 256 registers: must start a page
#define KEYBOARD_INPUT   0xFFA0

#define KEYBOARD_BYTES   32      // 256 key states

// --- HUD CONSTANTS (ANSI 8-bit Palette) ---
#define HUD_COL_BG      0   // Black
#define HUD_COL_RED     9   // Bright Red
#define HUD_COL_GREEN   10  // Bright Green
#define HUD_COL_YELLOW  11  // Bright Yellow (Fixed)
#define HUD_COL_BLUE    12  // Bright Blue
#define HUD_COL_MAGENTA 13  // Bright Magenta
#define HUD_COL_DPURPLE 61 // Dark Purple (Custom)
#define HUD_COL_CYAN    14  // Bright Cyan   (Fixed)
#define HUD_COL_WHITE   15  // Bright White
#define HUD_COL_PURPLE 16  // Purple
#define HUD_COL_ORANGE 214  // Bright Orange (contrasts with red and blue backgrounds)

#define HUD_COL_SAGEGREEN 113 // Sage Green for text labels

#define HUD_COL_DARKGREY 8     // Dark Grey ANSI
#define HUD_COL_BAR      238   // Dark Grey for bars (every 4th row)

#define HUD_COL_HIGHLIGHT 18   // Dark Blue (Classic Tracker style)
#define HUD_COL_SELECT_BG    21  // Brighter Blue (The active cell background)
#define HUD_COL_SELECTION 30  // Teal
#define HUD_COL_CURSOR    12  // Bright Blue (Modern style)

    
// --- The panels: quiet lines and labels, so that values stand out ---
#define HUD_COL_LINE      240
#define HUD_COL_LABEL     110  // Soft blue
#define HUD_COL_HEAD      222  // Soft yellow
#define HUD_COL_DIM       242  // What's off, or empty
#define HUD_COL_STRIP     236  // Behind the title, the channels' names and the dialogs
#define HUD_COL_STRIPE    235  // Every 4th row
#define HUD_COL_ROW       66   // The other rows' numbers
#define HUD_COL_INST      141
#define HUD_COL_VOL       114

// --- Edit Mode Colors ---
#define HUD_COL_EDIT_BAR    88   // Deep Dark Red (The whole row)
#define HUD_COL_EDIT_CELL   196  // Vivid Bright Red (The active cell)

// --- Existing Blue Colors (for reference) ---
#define HUD_COL_PLAY_BAR    18   // Deep Blue
#define HUD_COL_PLAY_CELL   21   // Bright Blue

  

#endif // CONSTANTS_H
