#pragma once

#include "interface.h"
#include "key_values.h"
#include "virtual.h"

#include <cstdint>

// matchmaking's match framework: the game's sessions, and the players in them (docs/re/coop_lobby.md). none of its
// interfaces has a virtual destructor, so their slots are the same on Windows and Linux.
namespace p2sr::sdk {

	// who hears of the match events: the game calls it on the game thread, and deletes the event afterwards.
	class IMatchEventsSink {
	public:
		virtual void OnEvent( KeyValues* event ) = 0;

	protected:
		// nothing deletes a sink through this: a virtual destructor would add a slot.
		~IMatchEventsSink( ) = default;
	};

	// who the match events go to.
	class IMatchEventsSubscription final : public Interface {
	public:
		union {
			Virtual< void( IMatchEventsSink* sink ), 0 > Subscribe;
			Virtual< void( IMatchEventsSink* sink ), 1 > Unsubscribe;
		};
	};
	static_assert( sizeof( IMatchEventsSubscription ) == 1, "nothing may stand before a Virtual" );

	// one session of the match framework.
	class IMatchSession final : public Interface {
	public:
		union {
			// its type (host or client), state and lobby ID.
			Virtual< KeyValues*( ), 0 > GetSessionSystemData;

			// its network, game and members, with the map and mode it plays.
			Virtual< KeyValues*( ), 1 > GetSessionSettings;

			// merges update into the settings and sends them to the guest.
			Virtual< void( KeyValues* update ), 2 > UpdateSessionSettings;

			// a session command, such as Start, which runs on the host.
			Virtual< void( KeyValues* command ), 3 > Command;
		};
	};
	static_assert( sizeof( IMatchSession ) == 1, "nothing may stand before a Virtual" );

	// one value of the match title's player data.
	struct TitleDataFieldsDescription_t {
		// which of a player's data blocks holds it.
		enum DataBlock_t : std::int32_t {
			DB_TD1 = 0,
			DB_TD2 = 1,
			DB_TD3 = 2,
		};

		// what it is: the numbers are their sizes in bits, but for the float's and the single bit's. the last name is
		// ours.
		enum DataType_t : std::int32_t {
			DT_U8      = 8,
			DT_U16     = 16,
			DT_U32     = 32,
			DT_FLOAT   = 33,
			DT_U64     = 64,
			single_bit = 9,
		};

		const char*  m_szFieldName;
		DataBlock_t  m_iTitleDataBlock;
		DataType_t   m_eDataType;
		std::int32_t m_numBytesOffset;  // in bits for a single bit, otherwise in bytes
	};
	static_assert( sizeof( TitleDataFieldsDescription_t ) == 16, "TitleDataFieldsDescription_t ABI changed" );

	// what the game tells the match framework about itself.
	class IMatchTitle final : public Interface {
	public:
		union {
			// every value of the players' title data; the last one's name is null.
			Virtual< const TitleDataFieldsDescription_t*( ), 6 > DescribeTitleDataStorage;
		};
	};
	static_assert( sizeof( IMatchTitle ) == 1, "nothing may stand before a Virtual" );

	// one player signed in to this game.
	class IPlayerLocal final : public Interface {
	public:
		union {
			// one block of the player's title data; null for any but DB_TD1 to DB_TD3.
			Virtual< const std::uint8_t*( std::int32_t block ), 5 > GetPlayerTitleData;
		};
	};
	static_assert( sizeof( IPlayerLocal ) == 1, "nothing may stand before a Virtual" );

	// the players the match framework knows.
	class IPlayerManager final : public Interface {
	public:
		union {
			// null when no player is signed in there.
			Virtual< IPlayerLocal*( std::int32_t controller ), 1 > GetLocalPlayer;
		};
	};
	static_assert( sizeof( IPlayerManager ) == 1, "nothing may stand before a Virtual" );

	// the match framework's own parts.
	class IMatchSystem final : public Interface {
	public:
		union {
			Virtual< IPlayerManager*( ), 0 > GetPlayerManager;
		};
	};
	static_assert( sizeof( IMatchSystem ) == 1, "nothing may stand before a Virtual" );

	// MATCHFRAMEWORK_001: the match framework itself, which holds one session at a time. creating and matching copy the
	// settings they are given.
	class IMatchFramework final : public Interface {
	public:
		static constexpr const char* version{ "MATCHFRAMEWORK_001" };

		union {
			Virtual< IMatchEventsSubscription*( ), 10 > GetEventsSubscription;
			Virtual< IMatchTitle*( ), 11 >              GetMatchTitle;
			Virtual< IMatchSession*( ), 12 >            GetMatchSession;
			Virtual< IMatchSystem*( ), 14 >             GetMatchSystem;

			Virtual< void( KeyValues* settings ), 15 > CreateSession;

			// joins the session the settings name, after closing any session there is.
			Virtual< void( KeyValues* settings ), 16 > MatchSession;

			Virtual< void( ), 18 > CloseSession;
		};
	};
	static_assert( sizeof( IMatchFramework ) == 1, "nothing may stand before a Virtual" );

}
