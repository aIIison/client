#pragma once

#include "exported.h"
#include "game_modules.h"
#include "linux_build.h"

#include <cstddef>
#include <cstdint>

// Steam's workshop, asked through the C functions of the game's own Steam library (docs/re/steam_ugc.md). a call takes
// the interface first. its answer comes later, through a SteamCall.
namespace p2sr::sdk {

	// the answer to a query.
	struct SteamUGCQueryCompleted_t {
		static constexpr int k_iCallback{ 3401 };

		std::uint64_t m_handle;
		std::int32_t  m_eResult;
		std::uint32_t m_unNumResultsReturned;
		std::uint32_t m_unTotalMatchingResults;
		bool          m_bCachedData;
		char          m_rgchNextCursor[ 256 ];
	};
	static_assert( sizeof( SteamUGCQueryCompleted_t ) == 280 );

	// one item of a query. its texts are UTF-8.
	struct SteamUGCDetails_t {
		std::uint64_t m_nPublishedFileId;
		std::int32_t  m_eResult;
		std::int32_t  m_eFileType;  // 0 is an item, 2 a collection
		std::uint32_t m_nCreatorAppID;
		std::uint32_t m_nConsumerAppID;
		char          m_rgchTitle[ 129 ];
		char          m_rgchDescription[ 8000 ];
		std::uint64_t m_ulSteamIDOwner;
		std::uint32_t m_rtimeCreated;
		std::uint32_t m_rtimeUpdated;
		std::uint32_t m_rtimeAddedToUserList;
		std::int32_t  m_eVisibility;
		bool          m_bBanned;
		bool          m_bAcceptedForUse;
		bool          m_bTagsTruncated;
		char          m_rgchTags[ 1025 ];  // "Singleplayer,Puzzle"
		std::uint64_t m_hFile;             // the number in maps/workshop/<number>
		std::uint64_t m_hPreviewFile;
		char          m_pchFileName[ 260 ];
		std::int32_t  m_nFileSize;
		std::int32_t  m_nPreviewFileSize;
		char          m_rgchURL[ 256 ];
		std::uint32_t m_unVotesUp;
		std::uint32_t m_unVotesDown;
		float         m_flScore;
		std::uint32_t m_unNumChildren;
	};
	static_assert( sizeof( SteamUGCDetails_t ) == ( os::linux_build ? 9764 : 9776 ) );
	static_assert( offsetof( SteamUGCDetails_t, m_hFile ) == ( os::linux_build ? 9208 : 9216 ) );

	class ISteamUGC {
	public:
		static constexpr Exported< Free< std::uint64_t( ISteamUGC* ugc, std::uint64_t* items, std::uint32_t count ) > > CreateQueryUGCDetailsRequest{ steam_api, "SteamAPI_ISteamUGC_CreateQueryUGCDetailsRequest" };

		// answers with a SteamUGCQueryCompleted_t.
		static constexpr Exported< Free< std::uint64_t( ISteamUGC* ugc, std::uint64_t query ) > > SendQueryUGCRequest{ steam_api, "SteamAPI_ISteamUGC_SendQueryUGCRequest" };

		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query, std::uint32_t index, SteamUGCDetails_t* details ) > > GetQueryUGCResult{ steam_api, "SteamAPI_ISteamUGC_GetQueryUGCResult" };

		// every query that was made has to be given back.
		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query ) > > ReleaseQueryUGCRequest{ steam_api, "SteamAPI_ISteamUGC_ReleaseQueryUGCRequest" };
	};

	// null without Steam.
	inline constexpr Exported< Free< ISteamUGC*( ) > > SteamUGC{ steam_api, "SteamAPI_SteamUGC_v016" };

}
