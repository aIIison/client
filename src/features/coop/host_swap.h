#pragma once

#include "callback.h"
#include "bridge/coop_logic.h"
#include "component.h"
#include "match_lobby_state.h"

#include <cstddef>
#include <cstdint>
#include <string>

// the coop host swap (docs/re/coop.md, "Coop host swap"): both players press Swap host. the guest leaves, hosts a new
// session the way a stock player would, and invites the former host. then the same map starts for both, and the loading
// screen hides everything until then. whatever fails half way, both end up with a working session.
namespace p2sr::coop {
	// the guest's half of the handshake, a userinfo setting its host reads: one swap message, "."
	// between the words, or "0".
	inline constexpr const char* swap_setting{ coop_swap_setting };

	// the host's half: a line "swap_host <message>" to its guest, the words separated by spaces.
	inline constexpr const char* swap_line_kind{ "swap_host" };

	// the first coop protocol (coop_logic.h) with the host swap.
	inline constexpr std::int32_t swap_protocol{ 2 };

	// who asked for the swap the message is about.
	enum class swap_asker_t : std::uint8_t {
		host,
		guest,
	};

	// what the message says.
	enum class swap_step_t : std::uint8_t {
		ask,      // the asker wants to swap
		accept,   // the other player agrees (only the guest sends it: the host's agreement is go)
		decline,  // the other player doesn't
		cancel,   // the asker withdraws, or the host calls it off
		go,       // the host: both agree, the guest leaves now and hosts
	};

	// one handshake message, "<request> <h|g> <step> <steam id>": the request numbered by its asker,
	// never 0, and the sender's Steam account.
	struct swap_message_t {
		std::uint32_t m_request;
		swap_asker_t  m_asker;
		swap_step_t   m_step;
		std::uint64_t m_steam_id;
	};

	// the message with separator between its words; 0 when it doesn't fit.
	std::size_t format_swap_message( const swap_message_t& message, char separator, char* buffer,
	                                 std::size_t size ) noexcept;

	// a host line as the guest gets it, the words after swap_line_kind. false for a wrong count, word
	// or number.
	bool parse_swap_line( std::int32_t count, const char* const* arguments, swap_message_t& message ) noexcept;

	// the guest's setting as the host reads it; false for "0", "" or anything else that isn't a
	// message.
	bool parse_swap_setting( const char* value, swap_message_t& message ) noexcept;

	// where the swap is.
	enum class swap_phase_t : std::uint8_t {
		idle,
		asking,        // this player asked: the partner's answer is awaited
		asked,         // the partner asked: this player's answer is awaited
		agreed,        // the guest said yes to its host: the host's go is awaited
		handing_over,  // the host said go: the guest leaves its server
		hosting,       // leaving, creating the new session, inviting the partner, then starting the map
		joining,       // waiting for the partner's invite, joining its session, then waiting for the map
	};

	// what the client sees of the game, once per frame.
	struct swap_frame_t {
		coop_role_t          m_role;             // the engine's coop role
		coop_partner_t       m_partner;          // as the coop channel knows it
		std::int32_t         m_protocol;         // the partner's coop protocol; 0 unless it runs the client
		bool                 m_linked;           // the coop link is on
		bool                 m_partner_present;  // a host sees its guest's player on its server
		bool                 m_at_menu;          // no map loaded and none loading
		const char*          m_map;              // the map loaded; may be null at the menu
		const lobby_state_t* m_lobby;            // the game's match session; null while the lobby isn't connected
		float                m_frame_time;       // seconds
	};

	// what the swap does to the game, given by the client.
	struct swap_actions_t {
		// the coop link: a host's line to its guest, this player's swap_setting, and the guest's as its
		// host reads it.
		bool ( *m_send )( void* context, const char* message );
		bool ( *m_post )( void* context, const char* value );
		const char* ( *m_read )( void* context );

		// this player's Steam account; 0 while unknown.
		std::uint64_t ( *m_steam_id )( void* context );

		// the run or attempt running ends as a reset. may be null.
		void ( *m_end_run )( void* context );
		// the game's match session (frontend/match_lobby.h): leave or close it, create one, invite a
		// friend, join one.
		bool ( *m_leave )( void* context );
		bool ( *m_host )( void* context, const char* map, lobby_mode_t mode );
		bool ( *m_invite )( void* context, std::uint64_t friend_id );
		bool ( *m_join )( void* context, std::uint64_t lobby );
		bool ( *m_start )( void* context );  // the hosted session's map loads for both
		std::size_t ( *m_invites )( void* context, lobby_invite_t* out, std::size_t capacity );

		// out of the server (the console's disconnect): closing a guest's session alone leaves it on its
		// host's. may be null.
		bool ( *m_disconnect )( void* context );
		// what the player sees: a toast, the pause menu's entry changed, the new session is up. any may be
		// null.
		void ( *m_notice )( void* context, const char* text );
		void ( *m_changed )( void* context );
		void ( *m_hosting )( void* context );

		// the loading screen for the map, over every step from go on: step says how far the swap is. false
		// when it can't show. uncover ends it, unless the map's own load has taken it over. both may be null.
		bool ( *m_cover )( void* context, const char* map, std::int32_t step );
		void ( *m_uncover )( void* context );

		void* m_context;
	};

	// why the swap can't be asked for now (HostSwap::blocker); none when it can.
	enum class swap_blocker_t : std::uint8_t {
		none,
		not_coop,       // not in online coop
		splitscreen,    // both players on this computer
		stock_partner,  // the partner runs the stock game
		off,            // the coop lobby or the coop link row is off
		incomplete,     // the client's coop lobby or its coop link couldn't start
		link_off,       // the coop link isn't on
		unknown,        // the partner's client isn't known yet
		older,          // the partner's client is older than swap_protocol
		no_steam_id,    // this player's Steam account isn't known
		no_session,     // not the game's own online session
		wrong_mode,     // a session that is neither campaign nor challenge mode
		partner_away,   // a host whose guest isn't in the map
		running,        // a swap is running
	};

	// the pause menu's Swap host entry. it shows greyed, with the reason as its note, while the swap
	// can't be asked for; hidden only where it never can (no online coop, splitscreen, a stock
	// partner).
	struct swap_view_t {
		bool m_shown;    // the entry shows
		bool m_can_act;  // it acts: ask, agree or withdraw
		char m_title[ 32 ];
		char m_note[ 96 ];
		bool m_waiting;  // a swap runs and this player waits: its tag says Waiting, not Unavailable
	};

	// plain logic, driven by the client's frames and actions, so the tests run two over a fake link.
	// game thread only.
	class HostSwap : public SelfAdding< HostSwap, Component > {
	public:
		// how long the partner has to press Swap host too (the asker waits a little longer), and a yes
		// waits for go.
		static constexpr float answer_seconds{ 60.0f };
		static constexpr float ask_seconds{ 65.0f };
		static constexpr float go_seconds{ 10.0f };

		// how long the host waits after go for its guest to leave, before it leaves its server anyway.
		static constexpr float handover_seconds{ 2.0f };

		// how long leaving may take, creating the session, the invite and the join, and the former host's
		// coming back.
		static constexpr float leave_seconds{ 20.0f };
		static constexpr float create_seconds{ 30.0f };
		static constexpr float invite_seconds{ 60.0f };
		static constexpr float join_seconds{ 60.0f };

		// how long the partner's game may take to get ready for the map, and the map to begin to load.
		static constexpr float start_seconds{ 30.0f };

		// the loading screen hides the swap no longer than this. then the player sees what it waits for.
		static constexpr float hidden_seconds{ 30.0f };

		// waiting for the old host to host again: longer than every wait of the partner's together.
		static constexpr float fallback_seconds{ leave_seconds + create_seconds + invite_seconds + 30.0f };

		// how often a host reads its guest's setting.
		static constexpr float poll_seconds{ 0.25f };

		// how long a player that disconnected waits to be off the server before it closes its session
		// anyway.
		static constexpr float off_server_seconds{ 3.0f };

		HostSwap( );

		void        install( ) override;
		void        remove( ) override;
		void        first_frame( ) override;
		std::string status( ) const override;

		// it is offered while the coop link and the coop lobby are on.
		void follow( ) override;

		void set_actions( const swap_actions_t& actions ) noexcept {
			m_actions = actions;
		}

		// off: nothing is offered, an ask is declined, a swap running stops.
		void set_enabled( bool enabled );

		// once per frame.
		void frame( const swap_frame_t& frame );

		// a host line for this guest, the words after swap_line_kind. heard at the next frame: while the
		// host's command runs, the engine refuses what the swap does (docs/re/coop.md).
		bool receive( std::int32_t count, const char* const* arguments );

		// the host's game went back, and its copy of the guest's setting with it: that one is old.
		void savestate_loaded( );

		// why the swap can't be asked for now; none when it can. from the last frame.
		swap_blocker_t blocker( ) const noexcept;

		// the same for p2sr_status and the console; "" when it can.
		const char* unavailable( ) const noexcept;

		// this player's choices; false when they don't fit the phase. a partner who doesn't press lets the
		// ask lapse.
		bool ask( );
		bool accept( );
		bool cancel( );

		// the Swap host entry and p2sr_coop_swap_host: ask, agree or withdraw, whichever fits.
		bool act( );

		swap_phase_t phase( ) const noexcept {
			return m_phase;
		}

		// whether the loading screen hides the swap now: nothing else may show.
		bool hidden( ) const noexcept {
			return m_hidden;
		}

		// the partner's Steam account, once known.
		std::uint64_t partner_id( ) const noexcept {
			return m_partner_id;
		}

		// how the last swap ended; "" before any.
		const char* result( ) const noexcept {
			return m_result;
		}

		// what the entry shows now.
		void view( swap_view_t& view ) const;

	private:
		// host_swap_client.cpp: what it asks of the client.
		swap_actions_t client_actions( ) const;
		std::uint64_t  own_steam_id( ) const;
		void           open_new_lobby( );
		bool           cover_map( const char* map, std::int32_t step );
		void           uncover_map( );
		void           on_frame( const frame_event_t& event );

		// where hosting and joining are.
		enum class hosting_step_t : std::uint8_t {
			create,
			invite,
			wait,
			start,
			load,
		};

		enum class joining_step_t : std::uint8_t {
			invite,
			session,
			load,
		};

		// this player's side in the handshake.
		swap_asker_t own_side( ) const noexcept {
			return m_frame.m_role == coop_role_t::host ? swap_asker_t::host : swap_asker_t::guest;
		}

		swap_asker_t partner_side( ) const noexcept {
			return m_frame.m_role == coop_role_t::host ? swap_asker_t::guest : swap_asker_t::host;
		}

		// what a swap needs.
		bool complete( ) const noexcept;
		bool linked( ) const noexcept;

		// the handshake: what this side says, and what it hears in each phase.
		bool        speak( swap_asker_t asker, swap_step_t step );
		bool        ours( const swap_message_t& message ) const noexcept;
		void        hear( const swap_message_t& message );
		void        hear_ask( const swap_message_t& message );
		void        hear_answer( const swap_message_t& message );
		void        hear_go( const swap_message_t& message );
		const char* read_setting( ) const;
		void        poll( );
		void        follow_link( );

		// from one session to the next: host_swap_session.cpp.
		void         set_target( );
		void         go( );
		void         start_hosting( bool fallback );
		void         start_joining( bool fallback );
		void         leave( );
		bool         close_session( );
		lobby_role_t session_role( ) const noexcept;
		bool         free_at_menu( ) const noexcept;
		void         step_handing_over( );

		// this player hosts: create the session, invite the partner, wait for them, start the map.
		void step_hosting( );
		void next_step( hosting_step_t step ) noexcept;
		void create_session( );
		void invite_partner( );
		void wait_for_partner( );
		void start_map( );
		void hosting_failed( );
		void open_lobby( ) const;

		// this player joins: take the partner's invite, get in.
		void step_joining( );
		void take_invite( );
		bool follow_join( );

		// the phases.
		void step( );
		void enter( swap_phase_t phase );
		void finish( const char* text );
		void fail( const char* text );

		// the loading screen over the swap.
		void         hide_steps( );
		void         show_steps( );
		void         uncover( );
		void         follow_cover( );
		std::int32_t steps_done( ) const noexcept;

		// what the player sees. behind the loading screen nothing is said.
		void notice( const char* text ) const;
		void changed( ) const;
		void blocker_view( swap_view_t& view ) const;

		// the client's side.
		swap_actions_t m_actions{ };
		bool           m_enabled{ true };
		swap_frame_t   m_frame{ };

		// the phase, and how long it has run.
		swap_phase_t m_phase{ swap_phase_t::idle };
		float        m_elapsed{ };

		// the request the swap runs on and who asked; the next one this player asks.
		std::uint32_t m_request{ };
		swap_asker_t  m_asker{ };
		std::uint32_t m_next{ };

		// who the swap is with.
		std::uint64_t m_partner_id{ };
		char          m_partner[ 64 ]{ };

		// a fallback: the former host hosts again, the former guest joins it again.
		bool m_fallback{ };

		// this player disconnected and closes its session once it is off the server.
		bool m_closing{ };

		// the loading screen hides the swap, and for how long already.
		bool  m_hidden{ };
		float m_hidden_seconds{ };

		// the step of each phase, and the lobby already tried.
		hosting_step_t m_hosting{ };
		joining_step_t m_joining{ };
		std::uint64_t  m_tried{ };

		// the session the new host creates: the map and mode that were played.
		lobby_mode_t m_mode{ };
		char         m_map[ 128 ]{ };

		// the link this side last saw: a new one starts the handshake over.
		coop_role_t m_link_role{ coop_role_t::none };
		bool        m_link_up{ };

		// a host's reading of its guest's setting: the last value, so only a change counts.
		float m_poll{ };
		char  m_seen[ 64 ]{ };
		bool  m_seen_known{ };

		// a guest's host lines received since the last frame.
		swap_message_t m_received[ 4 ]{ };
		std::uint8_t   m_received_count{ };

		// how the last swap ended.
		char m_result[ 112 ]{ };
	};

}
