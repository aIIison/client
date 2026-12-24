#pragma once

#include "function.h"
#include "game_modules.h"

// the game's downloads from the Steam Workshop (docs/re/steam_ugc.md).
namespace p2sr::sdk {

	class CWorkshopManager {
	public:
		// each frame: runs every download and every query for details.
		static inline Function< void( CWorkshopManager* manager ) > Update{ client, "56 8B F1 80 BE 44 01 00 00 00 |",
		                                                                    "53 83 EC 08 8B 5C 24 10 | 80 BB 44" };
	};

	class CUGCFileRequest {
	public:
		// a download is over. result is Steam's RemoteStorageDownloadUGCResult_t.
		static inline Function< void( CUGCFileRequest* request, const void* result, bool io_failure ) >
		    Steam_OnUGCDownload{ client, "55 8B EC 81 EC 20 02 00 00 | 80",
		                         "55 57 56 53 81 EC 2C 01 00 00 | 8B 84 24 44 01 00 00 80" };
	};

}
