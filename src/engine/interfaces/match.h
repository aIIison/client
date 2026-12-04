#pragma once

#include "interface.h"
#include "key_values.h"

#include <cstddef>

namespace p2sr::sdk {

	// IMatchEventsSubscription (matchmaking): the match events a sink hears of. The game calls the
	// sink's one slot, OnEvent( event ), on the game thread with an event it deletes afterwards.
	class IMatchEventsSubscription final : public Interface {
	public:
		static constexpr std::size_t subscribe_slot{ 0 };
		static constexpr std::size_t unsubscribe_slot{ 1 };

		void Subscribe( void* sink ) {
			call_virtual< void, void* >( this, subscribe_slot, sink );
		}

		void Unsubscribe( void* sink ) {
			call_virtual< void, void* >( this, unsubscribe_slot, sink );
		}
	};

	// IMatchSession (matchmaking): one session of the match framework. Its system data says whether
	// this game hosts or joins; its settings say which map and mode it plays.
	class IMatchSession final : public Interface {
	public:
		static constexpr std::size_t system_data_slot{ 0 };
		static constexpr std::size_t settings_slot{ 1 };
		static constexpr std::size_t update_settings_slot{ 2 };
		static constexpr std::size_t command_slot{ 3 };

		// the session's system data: its type (host or client), state and lobby ID.
		key_values_t* GetSessionSystemData( ) {
			return call_virtual< key_values_t* >( this, system_data_slot );
		}

		// the session's settings: its network, game and members.
		key_values_t* GetSessionSettings( ) {
			return call_virtual< key_values_t* >( this, settings_slot );
		}

		// merges update into the session's settings and sends them to the guest.
		void UpdateSessionSettings( key_values_t* update ) {
			call_virtual< void, key_values_t* >( this, update_settings_slot, update );
		}

		// a session command, such as Start, which runs on the host.
		void Command( key_values_t* command ) {
			call_virtual< void, key_values_t* >( this, command_slot, command );
		}
	};

	// MATCHFRAMEWORK_001 (matchmaking): the game's match framework, which holds one session at a
	// time. Creating and matching copy the settings they are given.
	class IMatchFramework final : public Interface {
	public:
		static constexpr const char* version{ "MATCHFRAMEWORK_001" };
		static constexpr std::size_t events_slot{ 10 };
		static constexpr std::size_t session_slot{ 12 };
		static constexpr std::size_t create_session_slot{ 15 };
		static constexpr std::size_t match_session_slot{ 16 };
		static constexpr std::size_t close_session_slot{ 18 };

		IMatchEventsSubscription* GetEventsSubscription( ) {
			return call_virtual< IMatchEventsSubscription* >( this, events_slot );
		}

		IMatchSession* GetMatchSession( ) {
			return call_virtual< IMatchSession* >( this, session_slot );
		}

		void CreateSession( key_values_t* settings ) {
			call_virtual< void, key_values_t* >( this, create_session_slot, settings );
		}

		// joins the session the settings name; it closes any session first.
		void MatchSession( key_values_t* settings ) {
			call_virtual< void, key_values_t* >( this, match_session_slot, settings );
		}

		void CloseSession( ) {
			call_virtual< void >( this, close_session_slot );
		}
	};

}
