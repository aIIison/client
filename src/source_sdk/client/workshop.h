#pragma once

#include "function.h"
#include "game_modules.h"

// the game's downloads from the Steam Workshop (docs/re/steam_ugc.md).
namespace p2sr::sdk {

	class CWorkshopManager {
	public:
		// each frame: runs every download and every query for details.
		static inline Function< void( CWorkshopManager* manager ) > Update{
		    client, "56 8B F1 80 BE 44 01 00 00 00 |",
		    on_linux( "53 83 EC 08 8B 5C 24 10 | 80 BB 44 01 00 00 00 75 12 8D 83 10 01 00 00 83 EC 0C 50 E8 ? ? ? ? "
		              "83 C4 10 83 C3 74 89 5C 24 10 83 C4 08 5B E9" ) };
	};

	class CUGCFileRequest {
	public:
		// a download is over. result is Steam's RemoteStorageDownloadUGCResult_t.
		static inline Function< void( CUGCFileRequest* request, const void* result, bool io_failure ) >
		    Steam_OnUGCDownload{
		        client, "55 8B EC 81 EC 20 02 00 00 | 80",
		        on_linux(
		            "55 57 56 53 81 EC 2C 01 00 00 | 8B 84 24 44 01 00 00 80 BC 24 48 01 00 00 00 8B 9C 24 40 01 00 00 "
		            "8B 00 0F 85 ? ? ? ? 83 F8 01 0F 85 ? ? ? ? 8B 35 ? ? ? ? C7 44 24 10 FF FF FF FF C7 44 24 14 00 "
		            "00 00 00 C7 44 24 18 00 00 00 00 85 F6 74 03 8B 76 28 83 EC 04 8B 06 8D 4C 24 18 51 8D 4C 24 18 "
		            "51 8D 4C 24 18 51 8D 4C 24 18 51 FF B3 ? ? ? ? FF B3 ? ? ? ? 56 FF 50 68" ) };
	};

}
