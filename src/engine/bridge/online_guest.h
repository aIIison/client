#pragma once

#include "abi.h"
#include "engine_signatures.h"
#include "hook.h"
#include "savestates/savestates.h"
#include "string_table_copy.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	class Module;

	namespace sdk {
		class INetChannelInfo;
		class INetworkStringTableContainer;
	}

	// which of a guest's confirmed ticks the server may hear after a load:
	// until the guest has the full update it goes on confirming ticks from
	// before the load, and one of those would make the server free the
	// update's own frame, or send changes from a frame the guest doesn't have.
	class ConfirmedTicks {
	public:
		// a load just ran, and the next snapshot is a full update.
		void start( ) noexcept {
			m_waiting = true;
		}

		void stop( ) noexcept {
			m_waiting = false;
		}

		// full_tick: the tick of the full update the server waits for, 0 or
		// less before it went out. arrived: nothing reliable is on its way to
		// the guest, so it has the update. a negative tick asks for another
		// full update, which the server always hears.
		bool accepts( std::int32_t tick, std::int32_t full_tick, bool arrived ) noexcept {
			if( !m_waiting || tick < 0 )
				return true;
			if( full_tick <= 0 || tick != full_tick || !arrived )
				return false;
			m_waiting = false;
			return true;
		}

	private:
		bool m_waiting{ };
	};

	// nothing reliable is on its way over channel, in either direction
	// (docs/re/savestates_online.md, "The connection").
	bool nothing_reliable_waits( const void* channel, const game::online_guest_layout_t& layout ) noexcept;

	// a host's savestates while an online coop guest is connected (#1624,
	// docs/re/savestates_online.md). a load puts the server's end of the
	// connection back while the guest's goes on, so this keeps the channel's
	// counters over it, lets it run only while nothing reliable is on its way,
	// and has the guest sent one full update of the loaded world. it runs only
	// while a savestate waits, plus once per packet of a client since the
	// first one. game thread only.
	class OnlineGuest {
	public:
		OnlineGuest( ) = default;
		~OnlineGuest( );
		OnlineGuest( const OnlineGuest& )            = delete;
		OnlineGuest& operator=( const OnlineGuest& ) = delete;

		// checks every offset this uses against the engine's own code. false,
		// changing nothing, when one doesn't match; unavailable( ) says so.
		bool install( const Module& engine, const game::engine_signatures_t& signatures );
		void remove( );

		// why a savestate can't be used with a guest; null when it can.
		const char* unavailable( ) const noexcept {
			return m_unavailable;
		}

		// why the operation on slot can't run; null when it can. online: this
		// is a host's game online; channel: its guest's connection, null
		// without one.
		const char* refuses( bool online, sdk::INetChannelInfo* channel, bool load, std::size_t slot );

		// the operation may run now: nothing reliable is on its way.
		bool ready( sdk::INetChannelInfo* channel ) const noexcept {
			return nothing_reliable_waits( channel, m_signatures->online_guest );
		}

		// what a load leaves of the connection as it is.
		savestates::kept_span_t kept( sdk::INetChannelInfo* channel ) const noexcept;

		// slot was saved in this game, as refuses( ) has it.
		void saved( bool online, sdk::INetChannelInfo* channel, std::size_t slot ) noexcept;
		// the server's string tables, right before a load.
		ServerStringTables string_tables( ) const;
		// a savestate with this guest was loaded: it is sent the loaded world.
		// tables: what string_tables( ) gave before it.
		void loaded( sdk::INetChannelInfo* channel, const ServerStringTables& tables );

		// the level goes: the guest connects to the next one anew, so no
		// savestate with a guest fits it any more.
		void level_shutdown( ) noexcept;

	private:
		using acknowledged_fn_t = bool( P2SR_THISCALL* )( void* client, int tick );

		static bool P2SR_THISCALL_HOOK UpdateAcknowledgedFramecount( void* client P2SR_EDX, int tick );

		// the server's client object behind the guest's channel; null when it
		// isn't one.
		std::uint8_t* client( sdk::INetChannelInfo* channel ) const noexcept;

		// one connection: the same guest coming back is another one.
		struct connection_t {
			bool        m_online;
			const void* m_channel;  // null without a guest
			double      m_since;    // the engine's time it connected at; -1 once its level is over
		};
		connection_t connection( bool online, sdk::INetChannelInfo* channel ) const noexcept;

		static OnlineGuest* m_instance;

		const game::engine_signatures_t*                   m_signatures{ };
		const char*                                        m_unavailable{ "savestates can't be used with an online partner in this game" };
		void*                                              m_acknowledged{ };  // the engine's CGameClient::UpdateAcknowledgedFramecount
		VmtHook                                            m_acknowledged_hook;
		sdk::INetworkStringTableContainer*                 m_tables{ };
		const void*                                        m_loaded_client{ };
		ConfirmedTicks                                     m_ticks;
		std::array< connection_t, savestates::slot_limit > m_connections{ };
	};

}
