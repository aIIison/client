/* P2SR's build of stb_image (not part of upstream). The options every user
   of the header shares (PNG and JPEG only, from memory, no stdio, HDR or linear float
   paths, at most 8192 px a side) are set by third_party/CMakeLists.txt. */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_FAILURE_STRINGS
#include "stb_image.h"
