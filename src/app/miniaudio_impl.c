/* miniaudio_impl.c - compiles the miniaudio implementation once.
 * Only the device and decoding (WAV, MP3, FLAC) parts are needed. */
#define MA_NO_ENCODING
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
