#pragma once

#include "exported.h"
#include "game_modules.h"
#include "linux_build.h"
#include "steam/steam_api.h"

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

	// the answers to a press: Subscribe, Unsubscribe and a vote.
	struct RemoteStorageSubscribePublishedFileResult_t {
		static constexpr int k_iCallback{ 1313 };

		std::int32_t  m_eResult;
		std::uint64_t m_nPublishedFileId;
	};
	static_assert( sizeof( RemoteStorageSubscribePublishedFileResult_t ) == ( os::linux_build ? 12 : 16 ) );

	struct RemoteStorageUnsubscribePublishedFileResult_t {
		static constexpr int k_iCallback{ 1315 };

		std::int32_t  m_eResult;
		std::uint64_t m_nPublishedFileId;
	};
	static_assert( sizeof( RemoteStorageUnsubscribePublishedFileResult_t ) == ( os::linux_build ? 12 : 16 ) );

	struct SetUserItemVoteResult_t {
		static constexpr int k_iCallback{ 3408 };

		std::uint64_t m_nPublishedFileId;
		std::int32_t  m_eResult;
		bool          m_bVoteUp;
	};
	static_assert( sizeof( SetUserItemVoteResult_t ) == 16 );

	// the vote the player gave before.
	struct GetUserItemVoteResult_t {
		static constexpr int k_iCallback{ 3409 };

		std::uint64_t m_nPublishedFileId;
		std::int32_t  m_eResult;
		bool          m_bVotedUp;
		bool          m_bVotedDown;
		bool          m_bVoteSkipped;
	};
	static_assert( sizeof( GetUserItemVoteResult_t ) == 16 );

	// the answer to both ways of a download.
	struct RemoteStorageDownloadUGCResult_t {
		static constexpr int k_iCallback{ 1317 };

		std::int32_t  m_eResult;
		std::uint64_t m_hFile;
		std::uint32_t m_nAppID;
		std::int32_t  m_nSizeInBytes;  // 0 for a file written straight to a place
		char          m_pchFileName[ 260 ];
		std::uint64_t m_ulSteamIDOwner;
	};
	static_assert( sizeof( RemoteStorageDownloadUGCResult_t ) == ( os::linux_build ? 288 : 296 ) );

	// no query, and no file (isteamugc.h, isteamremotestorage.h).
	inline constexpr std::uint64_t k_UGCQueryHandleInvalid{ 0xFFFFFFFFFFFFFFFF };
	inline constexpr std::uint64_t k_UGCHandleInvalid{ 0xFFFFFFFFFFFFFFFF };

	// EUGCQuery.
	inline constexpr std::int32_t k_EUGCQuery_RankedByPublicationDate{ 1 };
	inline constexpr std::int32_t k_EUGCQuery_RankedByTrend{ 3 };
	inline constexpr std::int32_t k_EUGCQuery_RankedByTextSearch{ 11 };

	// EUserUGCList, EUserUGCListSortOrder and EUGCMatchingUGCType.
	inline constexpr std::int32_t k_EUserUGCList_Subscribed{ 6 };
	inline constexpr std::int32_t k_EUserUGCListSortOrder_SubscriptionDateDesc{ 4 };
	inline constexpr std::int32_t k_EUGCMatchingUGCType_Items_ReadyToUse{ 2 };

	// EWorkshopFileType: an item, and a collection of them.
	inline constexpr std::int32_t k_EWorkshopFileTypeCommunity{ 0 };
	inline constexpr std::int32_t k_EWorkshopFileTypeCollection{ 2 };

	// EItemStatistic: how many are subscribed now.
	inline constexpr std::int32_t k_EItemStatistic_NumSubscriptions{ 0 };

	// one item of a query. its texts are UTF-8.
	struct SteamUGCDetails_t {
		std::uint64_t m_nPublishedFileId;
		std::int32_t  m_eResult;
		std::int32_t  m_eFileType;  // an EWorkshopFileType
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

		// account is the lower half of the player's SteamID. a page has up to 50 items, from page 1 on.
		static constexpr Exported< Free< std::uint64_t( ISteamUGC* ugc, std::uint32_t account, std::int32_t list, std::int32_t type, std::int32_t order, std::uint32_t creator_app, std::uint32_t consumer_app, std::uint32_t page ) > > CreateQueryUserUGCRequest{ steam_api, "SteamAPI_ISteamUGC_CreateQueryUserUGCRequest" };

		static constexpr Exported< Free< std::uint64_t( ISteamUGC* ugc, std::int32_t order, std::int32_t type, std::uint32_t creator_app, std::uint32_t consumer_app, std::uint32_t page ) > > CreateQueryAllUGCRequestPage{ steam_api, "SteamAPI_ISteamUGC_CreateQueryAllUGCRequestPage" };

		// what else a query asks for, before it is sent.
		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query, const char* tag ) > >    AddRequiredTag{ steam_api, "SteamAPI_ISteamUGC_AddRequiredTag" };
		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query, const char* tag ) > >    AddExcludedTag{ steam_api, "SteamAPI_ISteamUGC_AddExcludedTag" };
		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query, const char* text ) > >   SetSearchText{ steam_api, "SteamAPI_ISteamUGC_SetSearchText" };
		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query, std::uint32_t days ) > > SetRankedByTrendDays{ steam_api, "SteamAPI_ISteamUGC_SetRankedByTrendDays" };

		// the whole description comes with each item, instead of its first 255 bytes.
		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query, bool whole ) > > SetReturnLongDescription{ steam_api, "SteamAPI_ISteamUGC_SetReturnLongDescription" };

		// answers with a SteamUGCQueryCompleted_t.
		static constexpr Exported< Free< std::uint64_t( ISteamUGC* ugc, std::uint64_t query ) > > SendQueryUGCRequest{ steam_api, "SteamAPI_ISteamUGC_SendQueryUGCRequest" };

		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query, std::uint32_t index, SteamUGCDetails_t* details ) > > GetQueryUGCResult{ steam_api, "SteamAPI_ISteamUGC_GetQueryUGCResult" };

		// the address of an item's picture.
		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query, std::uint32_t index, char* url, std::uint32_t size ) > > GetQueryUGCPreviewURL{ steam_api, "SteamAPI_ISteamUGC_GetQueryUGCPreviewURL" };

		// one of an item's numbers, by its EItemStatistic.
		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query, std::uint32_t index, std::int32_t statistic, std::uint64_t* value ) > > GetQueryUGCStatistic{ steam_api, "SteamAPI_ISteamUGC_GetQueryUGCStatistic" };

		// every query that was made has to be given back.
		static constexpr Exported< Free< bool( ISteamUGC* ugc, std::uint64_t query ) > > ReleaseQueryUGCRequest{ steam_api, "SteamAPI_ISteamUGC_ReleaseQueryUGCRequest" };

		// the player's own account. each answers with its struct above.
		static constexpr Exported< Free< std::uint64_t( ISteamUGC* ugc, std::uint64_t item ) > >          SubscribeItem{ steam_api, "SteamAPI_ISteamUGC_SubscribeItem" };
		static constexpr Exported< Free< std::uint64_t( ISteamUGC* ugc, std::uint64_t item ) > >          UnsubscribeItem{ steam_api, "SteamAPI_ISteamUGC_UnsubscribeItem" };
		static constexpr Exported< Free< std::uint64_t( ISteamUGC* ugc, std::uint64_t item, bool up ) > > SetUserItemVote{ steam_api, "SteamAPI_ISteamUGC_SetUserItemVote" };
		static constexpr Exported< Free< std::uint64_t( ISteamUGC* ugc, std::uint64_t item ) > >          GetUserItemVote{ steam_api, "SteamAPI_ISteamUGC_GetUserItemVote" };

		// the items the player is subscribed to, without asking Steam's servers.
		static constexpr Exported< Free< std::uint32_t( ISteamUGC* ugc ) > >                                           GetNumSubscribedItems{ steam_api, "SteamAPI_ISteamUGC_GetNumSubscribedItems" };
		static constexpr Exported< Free< std::uint32_t( ISteamUGC* ugc, std::uint64_t* items, std::uint32_t most ) > > GetSubscribedItems{ steam_api, "SteamAPI_ISteamUGC_GetSubscribedItems" };
	};

	class ISteamRemoteStorage {
	public:
		// both answer with a RemoteStorageDownloadUGCResult_t. a priority of 0 starts at once. the first keeps the file in
		// Steam's own folder, the second writes it to a whole path in UTF-8, out of Steam's copy when there is one.
		static constexpr Exported< Free< std::uint64_t( ISteamRemoteStorage* storage, std::uint64_t file, std::uint32_t priority ) > >                       UGCDownload{ steam_api, "SteamAPI_ISteamRemoteStorage_UGCDownload" };
		static constexpr Exported< Free< std::uint64_t( ISteamRemoteStorage* storage, std::uint64_t file, const char* location, std::uint32_t priority ) > > UGCDownloadToLocation{ steam_api, "SteamAPI_ISteamRemoteStorage_UGCDownloadToLocation" };

		// how far UGCDownload is. false, or 0 of 0, while Steam doesn't say.
		static constexpr Exported< Free< bool( ISteamRemoteStorage* storage, std::uint64_t file, std::int32_t* downloaded, std::int32_t* expected ) > > GetUGCDownloadProgress{ steam_api, "SteamAPI_ISteamRemoteStorage_GetUGCDownloadProgress" };

		// reads Steam's copy. k_EUGCRead_Close with nothing to read only lets go of it.
		static constexpr Exported< Free< std::int32_t( ISteamRemoteStorage* storage, std::uint64_t file, void* data, std::int32_t size, std::uint32_t offset, std::int32_t action ) > > UGCRead{ steam_api, "SteamAPI_ISteamRemoteStorage_UGCRead" };
	};

	// null without Steam.
	inline constexpr Exported< Free< ISteamRemoteStorage*( ) > > SteamRemoteStorage{ steam_api, "SteamAPI_SteamRemoteStorage_v016" };

	// EUGCReadAction.
	inline constexpr std::int32_t k_EUGCRead_Close{ 2 };

	// null without Steam.
	inline constexpr Exported< Free< ISteamUGC*( ) > > SteamUGC{ steam_api, "SteamAPI_SteamUGC_v016" };

}
