// P2SR Client build options for the vendored FreeType. FreeType reads this
// file through FT_CONFIG_OPTIONS_H (set in third_party/CMakeLists.txt). It
// starts from the stock ftoption.h, unchanged, and switches off what the
// minimal module set in p2sr_ftmodule.h can't serve.
#ifndef P2SR_FTOPTION_H
#define P2SR_FTOPTION_H

#include <freetype/config/ftoption.h>

// no gzip or lzw module is built, so no compressed fonts and no WOFF.
#undef FT_CONFIG_OPTION_USE_ZLIB
#undef FT_CONFIG_OPTION_USE_LZW

// no SVG renderer module is built.
#undef FT_CONFIG_OPTION_SVG

// classic Mac OS resource-fork fonts are never loaded.
#undef FT_CONFIG_OPTION_MAC_FONTS
#undef FT_CONFIG_OPTION_GUESSING_EMBEDDED_RFORK

// rendering must not change with the FREETYPE_PROPERTIES environment variable.
#undef FT_CONFIG_OPTION_ENVIRONMENT_PROPERTIES

#endif
