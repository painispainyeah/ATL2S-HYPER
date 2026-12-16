#ifndef ATL2S_KEYBOARD_HPP
#define ATL2S_KEYBOARD_HPP

#define ATL2S_KEY_UP       0x80
#define ATL2S_KEY_DOWN     0x81
#define ATL2S_KEY_LEFT     0x82
#define ATL2S_KEY_RIGHT    0x83
#define ATL2S_KEY_HOME     0x84
#define ATL2S_KEY_END      0x85
#define ATL2S_KEY_DELETE   0x86

char keyboard_getchar();
char keyboard_pollchar();

#endif