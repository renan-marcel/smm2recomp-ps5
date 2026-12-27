// The PS5's system keyboard (libSceImeDialog): what platform/ps5.c asks it for. Included by it and by its host test
// (tools/test_ps5_keyboard.c).
//
// The option bits: 2 is "no automatic capitals", 4 is "password", 8 is "only the languages given". A password is only
// taken with one of the Latin types: with the default type sceImeDialogInit refuses the whole request (0x80bc0030) and
// no keyboard is shown, which the game sees as the player cancelling.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PS5_IME_TYPE_DEFAULT       0u
#define PS5_IME_TYPE_BASIC_LATIN   1u
#define PS5_IME_OPTION_NO_AUTO_CAP 0x0002u
#define PS5_IME_OPTION_PASSWORD    0x0004u
#define PS5_IME_OPTION_NO_LEARNING 0x0020u
#define PS5_IME_ALIGN_CENTER       1u
#define PS5_IME_USER_EVERYONE      0xfe  // (whoever holds a controller)

typedef struct {
    int32_t  userId;
    uint32_t type;
    uint64_t supportedLanguages;
    uint32_t enterLabel;
    uint32_t inputMethod;
    void    *filter;
    uint32_t option;
    uint32_t maxTextLength;
    uint16_t *inputTextBuffer;
    float    posx;
    float    posy;
    uint32_t horizontalAlignment;
    uint32_t verticalAlignment;
    const uint16_t *placeholder;
    const uint16_t *title;
    int8_t   reserved[16];
} Ps5ImeDialogParam;
_Static_assert(sizeof(Ps5ImeDialogParam) == 96, "the system's structure");

// user < 0: not known. title may be NULL. text holds what is there already, and gets the answer.
static inline void ps5_keyboard_param(Ps5ImeDialogParam *p, int32_t user, int max_len, bool secret, uint16_t *text,
                                      const uint16_t *title)
{
    memset(p, 0, sizeof *p);
    p->userId = user > 0 ? user : PS5_IME_USER_EVERYONE;
    p->type = secret ? PS5_IME_TYPE_BASIC_LATIN : PS5_IME_TYPE_DEFAULT;
    p->option = PS5_IME_OPTION_NO_AUTO_CAP | (secret ? PS5_IME_OPTION_PASSWORD | PS5_IME_OPTION_NO_LEARNING : 0u);
    p->maxTextLength = (uint32_t)max_len;
    p->inputTextBuffer = text;
    // the panel's centre on the screen's (the coordinates are those of a 1920x1080 screen)
    p->posx = 960.0f;
    p->posy = 540.0f;
    p->horizontalAlignment = PS5_IME_ALIGN_CENTER;
    p->verticalAlignment = PS5_IME_ALIGN_CENTER;
    p->title = title && title[0] ? title : 0;
}
