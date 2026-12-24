#include "key_map.h"

#include <linux/input-event-codes.h>

#include <cstdio>

namespace platform {
namespace {

bool g_text_entry = false;
char g_debug[48] = "key -";

char matrix_symbol(uint16_t code) {
    switch (code) {
    case 26: return '!';
    case 27: return '@';
    case 39: return '#';
    case 40: return '$';
    case 41: return '%';
    case 43: return '^';
    case 51: return '&';
    case 52: return '*';
    case 53: return '(';
    case 94: return ')';
    case 55: return '~';
    case 69: return '`';
    case 70: return '_';
    case 71: return '-';
    case 72: return '+';
    case 73: return '=';
    case 74: return '[';
    case 75: return ']';
    case 76: return '{';
    case 77: return '}';
    case 79: return ';';
    case 80: return ':';
    case 81: return '\'';
    case 82: return '"';
    case 83: return '<';
    case 85: return '>';
    case 86: return '\\';
    case 89: return '|';
    case 90: return ',';
    case 91: return '.';
    case 92: return '/';
    case 93: return '?';
    default: return 0;
    }
}

uint32_t letter(uint16_t code, bool shift) {
    char out = 0;
    switch (code) {
    case KEY_A: out = 'a'; break;
    case KEY_B: out = 'b'; break;
    case KEY_C: out = 'c'; break;
    case KEY_D: out = 'd'; break;
    case KEY_E: out = 'e'; break;
    case KEY_F: out = 'f'; break;
    case KEY_G: out = 'g'; break;
    case KEY_H: out = 'h'; break;
    case KEY_I: out = 'i'; break;
    case KEY_J: out = 'j'; break;
    case KEY_K: out = 'k'; break;
    case KEY_L: out = 'l'; break;
    case KEY_M: out = 'm'; break;
    case KEY_N: out = 'n'; break;
    case KEY_O: out = 'o'; break;
    case KEY_P: out = 'p'; break;
    case KEY_Q: out = 'q'; break;
    case KEY_R: out = 'r'; break;
    case KEY_S: out = 's'; break;
    case KEY_T: out = 't'; break;
    case KEY_U: out = 'u'; break;
    case KEY_V: out = 'v'; break;
    case KEY_W: out = 'w'; break;
    case KEY_X: out = 'x'; break;
    case KEY_Y: out = 'y'; break;
    case KEY_Z: out = 'z'; break;
    default: return 0;
    }
    if (shift && out >= 'a' && out <= 'z') out = static_cast<char>(out - 'a' + 'A');
    return static_cast<uint32_t>(out);
}

}  // namespace

uint32_t map_shell_key(uint16_t code, bool text_entry, bool shift, bool matrix) {
    switch (code) {
    case KEY_ESC: return kNavEsc;
    case KEY_ENTER:
    case KEY_KPENTER: return kNavEnter;
    case KEY_BACKSPACE: return kNavBackspace;
    case KEY_DELETE: return kNavDel;
    case KEY_UP: return kNavUp;
    case KEY_DOWN: return kNavDown;
    case KEY_LEFT: return kNavLeft;
    case KEY_RIGHT: return kNavRight;
    case KEY_SPACE: return ' ';
    default: break;
    }

    if (matrix) {
        if (const char sym = matrix_symbol(code)) return static_cast<uint32_t>(sym);
    }

    if (!text_entry) {
        switch (code) {
        case KEY_F: return kNavUp;
        case KEY_X: return kNavDown;
        case KEY_Z: return kNavLeft;
        case KEY_C: return kNavRight;
        default: break;
        }
    }

    switch (code) {
    case KEY_1:
    case KEY_KP1: return '1';
    case KEY_2:
    case KEY_KP2: return '2';
    case KEY_3:
    case KEY_KP3: return '3';
    case KEY_4:
    case KEY_KP4: return '4';
    case KEY_5:
    case KEY_KP5: return '5';
    case KEY_6:
    case KEY_KP6: return '6';
    case KEY_7:
    case KEY_KP7: return '7';
    case KEY_8:
    case KEY_KP8: return '8';
    case KEY_9:
    case KEY_KP9: return '9';
    case KEY_0:
    case KEY_KP0: return '0';
    default: break;
    }

    if (const uint32_t ch = letter(code, shift)) return ch;

    if (!matrix) {
        switch (code) {
        case KEY_MINUS:
        case KEY_KPMINUS: return '-';
        case KEY_EQUAL:
        case KEY_KPEQUAL: return '=';
        case KEY_DOT:
        case KEY_KPDOT: return '.';
        case KEY_SLASH:
        case KEY_KPSLASH: return '/';
        case KEY_COMMA: return ',';
        case KEY_SEMICOLON: return ';';
        case KEY_APOSTROPHE: return '\'';
        case KEY_GRAVE: return '`';
        case KEY_BACKSLASH: return '\\';
        case KEY_LEFTBRACE: return '[';
        case KEY_RIGHTBRACE: return ']';
        default: break;
        }
    }
    return 0;
}

void set_text_entry_active(bool active) { g_text_entry = active; }
bool text_entry_active() { return g_text_entry; }

void note_key(uint16_t code, uint32_t mapped) {
    if (mapped >= 32 && mapped <= 126) {
        std::snprintf(g_debug, sizeof(g_debug), "key %u %c", static_cast<unsigned>(code),
                      static_cast<char>(mapped));
    } else if (mapped == 0) {
        std::snprintf(g_debug, sizeof(g_debug), "key %u dropped", static_cast<unsigned>(code));
    } else {
        std::snprintf(g_debug, sizeof(g_debug), "key %u nav", static_cast<unsigned>(code));
    }
}

const char* last_key_debug() { return g_debug; }

}  // namespace platform
