#pragma once

#include "callback.h"
#include "bridge/coop_logic.h"
#include "match_lobby_state.h"

#include <cstddef>
#include <cstdint>

// the coop host swap (docs/re/coop.md "Host swap"): when both coop
// players run the client, they can swap who hosts. it is a real swap, done
// only with the game's own session calls, in the order a stock player makes
// them: the guest leaves the session (the stock Exit to menu), creates a new
// one from the menu as the stock "play with a friend" does and invites the
// former host through Steam; the former host closes its session (its server
// shuts down) and accepts that invite as the stock accept does. afterwards
// the former guest really hosts the listen server, owns the session and is
// Atlas; nothing about teams, models or the server is changed. the run or
// attempt running ends as a reset at the swap, and the new session starts
// in its lobby, so none of the swap counts as run time.
//
// both players press the same Swap host entry (or p2sr_coop_swap_host): the first press asks, the partner's press
// agrees, and not pressing is no. the handshake goes over the coop link (coop_link.h): the host's lines to its guest
// ("swap_host ..."), and the guest's swap_setting, which the host reads. a partner whose client is older than
// swap_protocol, a stock partner, splitscreen, or any piece missing on this side and the action can't be taken (fail
// closed); the entry still shows greyed with why, except with a stock partner and in
// splitscreen (swap_view_t).
// whatever happens half way (no press in time, a session that can't be
// created, the link dropping), both players end up with a working session:
// the swap is called off while nobody has left yet; once the guest left,
// the former host hosts again and invites the partner back if the new
// session never comes.
//
// plain logic: the client feeds it frames and gives it its actions, so the
// tests drive two of them over a fake link. everything on the game thread.
namespace p2sr::coop {
	// the guest's half of the handshake, a userinfo setting its host reads:
	// one swap message, "." between the words, or "0" for none.
	inline constexpr const char* swap_setting{ "p2sr_coop_swap" };
	// the host's half: a line "swap_host <message>" to its guest, the
	// words separated by spaces.
	inline constexpr const char* swap_line_kind{ "swap_host" };
	// the first coop protocol (coop_logic.h) with the host swap.
	inline constexpr std::int32_t swap_protocol{ 2 };

	// who asked for the swap the message is about.
	enum class swap_asker_t : std::uint8_t {
		host,
		guest,
	};

	enum class swap_step_t : std::uint8_t {
		ask,      // the asker wants to swap
		accept,   // the other player agrees (only the guest sends it: the host's agreement is go)
		decline,  // the other player doesn't
		cancel,   // the asker withdraws, or the host calls it off
		go,       // the host: both agree, the guest leaves now and hosts
	};

	// one handshake message: "<request> <h|g> <step> <steam id>", the
	// request numbered by its asker (never 0), the sender's Steam account.
	struct swap_message_t {
		std::uint32_t m_request;
		swap_asker_t  m_asker;
		swap_step_t   m_step;
		std::uint64_t m_steam_id;
	};

	// the message with separator between its words; 0 when it doesn't fit.
	std::size_t format_swap_message( const swap_message_t& message, char separator, char* buffer,
	                                 std::size_t size ) noexcept;

	// a host line as the guest gets it, the words after swap_line_kind.
	// strict: false for a wrong count, an unknown word or a bad number.
	bool parse_swap_line( std::int32_t count, const char* const* arguments, swap_message_t& message ) noexcept;

	// the guest's setting as the host reads it; false for "0", "" or
	// anything else that isn't a message.
	bool parse_swap_setting( const char* value, swap_message_t& message ) noexcept;

	enum class swap_phase_t : std::uint8_t {
		idle,
		asking,        // this player asked: the partner's answer is awaited
		asked,         // the partner asked: this player's answer is awaited
		agreed,        // the guest said yes to its host: the host's go is awaited
		handing_over,  // the host said go: the guest leaves its server
		hosting,       // leaving, creating the new session, inviting the partner and waiting for them
		joining,       // waiting for the partner's invite, then joining its session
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

	struct swap_actions_t {
		// the coop link: a host's message line to its guest, this player's
		// swap_setting, and the guest's setting as its host reads it.
		bool ( *m_send )( void* context, const char* message );
		bool ( *m_post )( void* context, const char* value );
		const char* ( *m_read )( void* context );
		// this player's Steam account; 0 while unknown.
		std::uint64_t ( *m_steam_id )( void* context );
		// the run or attempt running ends as a reset. may be null.
		void ( *m_end_run )( void* context );
		// the game's match session (frontend/match_lobby.h): leave or close
		// it, create one, invite a friend to it, join a friend's.
		bool ( *m_leave )( void* context );
		// out of the server the player is on (the console's disconnect): the
		// stock Exit to menu does both, and closing a guest's session alone
		// leaves it on its host's server. may be null.
		bool ( *m_disconnect )( void* context );
		bool ( *m_host )( void* context, const char* map, lobby_mode_t mode );
		bool ( *m_invite )( void* context, std::uint64_t friend_id );
		bool ( *m_join )( void* context, std::uint64_t lobby );
		std::size_t ( *m_invites )( void* context, lobby_invite_t* out, std::size_t capacity );
		// what the player sees: a toast; the swap changed (the pause menu's
		// entry); the new session this game hosts is up (its lobby opens).
		// any may be null.
		void ( *m_notice )( void* context, const char* text );
		void ( *m_changed )( void* context );
		void ( *m_hosting )( void* context );
		void* m_context;
	};

	// why the swap can't be asked for now (HostSwap::blocker); none when it can.
	enum class swap_blocker_t : std::uint8_t {
		none,
		off,            // the coop lobby or the coop link row is off
		incomplete,     // the client's coop lobby isn't connected to the game
		not_coop,       // not in online coop
		splitscreen,    // both players on this computer
		link_off,       // the coop link isn't on
		stock_partner,  // the partner runs the stock game
		unknown,        // the partner's client isn't known yet
		older,          // the partner's client is older than swap_protocol
		no_steam_id,    // this player's Steam account isn't known
		no_session,     // not the game's own online session
		wrong_mode,     // a session that is neither campaign nor challenge mode
		partner_away,   // a host whose guest isn't in the map
		running,        // a swap is running
	};

	// the pause menu's Swap host entry. In online coop with a partner who
	// may run the client it always shows: greyed, with the reason
	// as its note, while the swap can't be asked for. Hidden only outside
	// online coop, in splitscreen and with a stock partner, where it never can.
	struct swap_view_t {
		bool m_shown;    // the entry shows
		bool m_can_act;  // it acts: ask, agree or withdraw
		char m_title[ 32 ];
		char m_note[ 96 ];
		bool m_waiting;  // a swap runs and this player waits: its tag says Waiting, not Unavailable
	};

	class HostSwap {
	public:
		// how long the partner has to press Swap host too, and the asker waits a
		// little longer; how long the guest that said yes waits for go.
		static constexpr float answer_seconds{ 60.0f };
		static constexpr float ask_seconds{ 65.0f };
		static constexpr float go_seconds{ 10.0f };
		// how long the host waits after go for its guest's player to leave
		// before it leaves its server anyway.
		static constexpr float handover_seconds{ 2.0f };
		// how long the guest may take to leave; the new session to be
		// created; the former host waits for the invite and the join; the
		// new host waits for the former host to join.
		static constexpr float leave_seconds{ 20.0f };
		static constexpr float create_seconds{ 30.0f };
		static constexpr float invite_seconds{ 60.0f };
		static constexpr float join_seconds{ 60.0f };
		// a player that couldn't create the new session waits for its
		// partner's invite to host again past every wait of the partner's.
		static constexpr float fallback_seconds{ leave_seconds + create_seconds + invite_seconds + 30.0f };
		// how often a host reads its guest's setting.
		static constexpr float poll_seconds{ 0.25f };
		// how long a player that disconnected waits to be off the server
		// before it closes its session anyway.
		static constexpr float off_server_seconds{ 3.0f };

		void set_actions( const swap_actions_t& actions ) noexcept {
			m_actions = actions;
		}

		// off: nothing is offered, an ask is declined, a swap running stops.
		void set_enabled( bool enabled );

		// once per frame.
		void frame( const swap_frame_t& frame );

		// a host line for this guest: the words after swap_line_kind. it is
		// heard at the next frame: the line arrives as a command the host's
		// server ran, and until it ends the engine refuses every command
		// the client queues that the server may not run, the disconnect too
		// (docs/re/coop.md).
		bool receive( std::int32_t count, const char* const* arguments );

		// why the swap can't be asked for now; none when it can. from the last frame.
		swap_blocker_t blocker( ) const noexcept;
		// the same for p2sr_status and the console; "" when it can.
		const char* unavailable( ) const noexcept;

		// this player's choices; false when they don't fit the phase. there
		// is no decline: a partner who doesn't press lets the ask lapse.
		bool ask( );
		bool accept( );
		bool cancel( );
		// the Swap host entry and p2sr_coop_swap_host: ask, agree or
		// withdraw, whichever fits.
		bool act( );

		swap_phase_t phase( ) const noexcept {
			return m_phase;
		}

		// the partner's Steam account, once known.
		std::uint64_t partner_id( ) const noexcept {
			return m_partner_id;
		}

		// how the last swap ended; "" before any.
		const char* result( ) const noexcept {
			return m_result;
		}

		void view( swap_view_t& view ) const;

		// one line for p2sr_status.
		void print_status( print_fn_t print, void* context ) const;

	private:
		void blocker_view( swap_view_t& view ) const;

		// this player's side in the handshake.
		swap_asker_t own_side( ) const noexcept {
			return m_frame.m_role == coop_role_t::host ? swap_asker_t::host : swap_asker_t::guest;
		}

		bool        complete( ) const noexcept;
		bool        linked( ) const noexcept;
		const char* partner_name( ) const noexcept;
		bool        speak( swap_asker_t asker, swap_step_t step );
		void        hear( const swap_message_t& message );
		void        poll( );
		void        follow_link( );
		void        set_target( );
		void        go( );
		void        start_hosting( bool fallback );
		void        start_joining( bool fallback );
		void        leave( );
		bool        close_session( );
		void        step_handing_over( );
		void        step_hosting( );
		void        hosting_failed( );
		void        step_joining( );
		void        enter( swap_phase_t phase );
		void        finish( const char* text );
		void        notice( const char* text ) const;
		void        changed( ) const;

		swap_actions_t m_actions{ };
		bool           m_enabled{ true };
		swap_frame_t   m_frame{ };
		swap_phase_t   m_phase{ swap_phase_t::idle };
		float          m_elapsed{ };

		// the request the swap runs on and who asked; the next one this player asks.
		std::uint32_t m_request{ };
		swap_asker_t  m_asker{ };
		std::uint32_t m_next{ };

		std::uint64_t m_partner_id{ };
		char          m_partner[ 64 ]{ };

		// a fallback: the former host hosts again, the former guest joins it again.
		bool m_fallback{ };
		// this player disconnected and closes its session once it is off the server.
		bool m_closing{ };
		// hosting and joining move in steps; the lobby already tried.
		std::uint8_t  m_step{ };
		std::uint64_t m_tried{ };

		// the session the new host creates, as the stock "play with a friend"
		// does: the campaign on "default", or the chamber in challenge mode.
		lobby_mode_t m_mode{ };
		char         m_map[ 64 ]{ };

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

		char m_result[ 112 ]{ };
	};

}
