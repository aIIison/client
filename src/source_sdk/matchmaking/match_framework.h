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
		static constexpr std::int32_t single_bit{ 9 };

		const char*  m_szFieldName;
		std::int32_t m_iTitleDataBlock;  // which of a player's data blocks holds it
		std::int32_t m_eDataType;        // its size in bits; 9 is a single bit
		std::int32_t m_numBytesOffset;   // in bits for a single bit, otherwise in bytes
	};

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
		static constexpr std::int32_t title_data_blocks{ 3 };

		union {
			// one block of the player's title data; null for a block outside title_data_blocks.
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
