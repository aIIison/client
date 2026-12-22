#pragma once

#include "render/avatar_cache.h"
#include "callback.h"
#include "menus/chamber_backdrop.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "invite_card.h"
#include "match_lobby_state.h"
#include "partner_return.h"
#include "progress_reset.h"
#include "ui.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

// the coop lobby (#143): host a coop session, invite a Steam friend or
// accept a friend's invite, see the partner and both players' readiness,
// pick a course and chamber, and start it in challenge mode or practice,
// all without the stock lobby. A coop chamber's Play or Practice in the
// challenge mode browser opens it on that chamber; the Fullgame screen's
// Play and Practice on a coop category open it for a campaign
// run (#390), which hosts the campaign (coop) on the run's first map and
// shows the run instead of the chambers, with its Reset progress step
// (#399, progress_reset.h); a friend's session joined from the Steam
// overlay opens it too. What it does to the game goes
// through coop_lobby_actions_t, which the client provides from
// frontend/match_lobby.h. Everything on the game thread.
namespace p2sr::coop_lobby {

	// what the screen asks of the client. any may be null.
	struct coop_lobby_actions_t {
		// the lobby as the game's session has it; null while the lobby
		// isn't connected to the game (the screen then doesn't open).
		const lobby_state_t* ( *m_state )( void* context );
		bool ( *m_host )( void* context, const char* map, lobby_mode_t mode );  // create the session on map, or change its map and mode
		bool ( *m_start )( void* context );                                     // the host starts the map for both
		bool ( *m_leave )( void* context );
		bool ( *m_join )( void* context, std::uint64_t lobby );
		bool ( *m_invite_overlay )( void* context );  // the Steam overlay's invite dialog
		bool ( *m_invite )( void* context, std::uint64_t friend_id );
		std::size_t ( *m_friends )( void* context, lobby_friend_t* out, std::size_t capacity );
		std::size_t ( *m_invites )( void* context, lobby_invite_t* out, std::size_t capacity );
		// a friend's Steam picture (MatchLobby::avatar); null: placeholders only.
		avatar_status_t ( *m_avatar )( void* context, std::uint64_t id, avatar_t& out );
		void ( *m_set_mode )( void* context, run_mode_t mode );
		void* m_context;

		// the progress reset (#399). a console line as the console runs it,
		// back to the main menu, the coop partner as the engine knows it,
		// and the coop link's ask and answer for a partner on the client.
		// without m_command or m_leave_map there is no reset step.
		bool ( *m_command )( void* context, const char* line );
		bool ( *m_leave_map )( void* context );
		// the server's dialogue flags (#1343); null keeps them.
		bool ( *m_set_global )( void* context, const char* name, std::int32_t counter );
		coop_partner_t ( *m_partner )( void* context );
		bool ( *m_send_reset )( void* context, std::uint32_t request );
		bool ( *m_reset_confirmed )( void* context, std::uint32_t request );
		// this player's coop progress as the game keeps it (#1376).
		coop_progress_t ( *m_progress )( void* context );
	};

	// the header and the two player cards.
	struct lobby_view_t {
		std::int32_t m_role;   // lobby_role_t
		std::int32_t m_phase;  // lobby_phase_t
		char         m_status[ 112 ];
		char         m_partner[ 64 ];
		char         m_map[ 48 ];  // the session's chamber, by name
		bool         m_has_partner;
		bool         m_partner_ready;
		bool         m_you_ready;
		bool         m_in_session;
		bool         m_campaign;    // a campaign run, not a chamber: the chamber list makes way
		bool         m_can_pick;    // the chamber list acts: hosting, or no session yet
		bool         m_can_start;   // the host, in the lobby, with a ready partner
		bool         m_can_invite;  // the host, with a Steam lobby to invite to
	};

	// campaign: the run this game hosts or is about to host is a campaign
	// run; a guest follows the session's own mode.
	void build_view( const lobby_state_t& state, bool campaign, lobby_view_t& view );

	// the coop courses' pills and a course's chambers.
	struct course_row_t {
		char         m_label[ 8 ];  // the course's number, as the browser's pills show it
		std::int32_t m_index;
	};

	struct chamber_row_t {
		char         m_name[ 48 ];
		char         m_number[ 4 ];  // "01", within the course
		std::int32_t m_index;        // into cm_maps
	};

	struct friend_row_t {
		char         m_name[ 64 ];
		char         m_detail[ 24 ];  // "In Portal 2", "Online"
		char         m_avatar[ 48 ];  // the picture's image path; empty: the placeholder
		std::int32_t m_index;         // in Steam's order, as the events name a friend
		std::int32_t m_place;         // where the list shows it (order_friends)
		bool         m_in_game;
		bool         m_starred;
	};

	// the invite list's order (#1278): starred friends first, those in
	// Portal 2 before the rest, then by name; then the others in Steam's
	// order. places[ row ] is where friends[ row ] shows.
	void order_friends( const lobby_friend_t* friends, const bool* starred, std::size_t count, std::int32_t* places ) noexcept;

	struct invite_row_t {
		char         m_name[ 64 ];
		std::int32_t m_index;
	};

	class CoopLobbyScreen {
	public:
		static constexpr const char* screen_id  = "coop_lobby";
		static constexpr const char* model_name = "coop_lobby";
		static constexpr const char* document   = "screens/coop_lobby/coop_lobby.rml";

		static constexpr std::size_t course_capacity{ 8 };
		static constexpr std::size_t chamber_capacity{ 16 };
		static constexpr std::size_t friend_capacity{ 24 };
		static constexpr std::size_t invite_capacity{ 8 };

		// the config setting that keeps the starred friends (#1278): their
		// Steam IDs, comma separated. state, not a choice: the '.' keeps it
		// off the Settings screen (#424); the IDs are never shown or logged.
		static constexpr const char* starred_setting = "coop.starred_friends";

		struct sources_t {
			Ui*                  m_ui;
			Events*              m_events;  // may be null: no mode changes, and it never closes by itself
			const game_state_t*  m_state;   // may be null: a joined session never opens it by itself
			coop_lobby_actions_t m_actions;
			Config*              m_config;  // may be null: stars last until the game closes
		};

		CoopLobbyScreen( ) = default;
		~CoopLobbyScreen( );
		CoopLobbyScreen( const CoopLobbyScreen& )            = delete;
		CoopLobbyScreen& operator=( const CoopLobbyScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: it doesn't open, and closes at its next frame if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// opens the lobby. with an official coop map it is the one to play:
		// the session is created on it, or its map changes when this game
		// hosts already. a challenge mode chamber is played in challenge
		// mode unless campaign is given; campaign (the fullgame category's
		// name) and every map without challenge mode (the calibration
		// course, the hubs) start a campaign run. false for any other map,
		// when the lobby isn't connected to the game, or the session
		// couldn't be created; the caller then says why.
		bool open( const char* map = nullptr, const char* campaign = nullptr );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// the lobby's state or its invites changed (MatchLobby's changed).
		void changed( );

		// keyboard and controller: Up/Down the chamber, Left/Right the
		// course, Enter creates the lobby or starts, I invites through the
		// Steam overlay, R lists the friends again, Tab switches the mode,
		// Escape takes back the Reset progress question, or else leaves the
		// lobby and closes it. A guest's Tab says the host picks the mode.
		// F moves the keys to the friends list (#1278) and back: there
		// Up/Down pick a friend, Enter invites them, S stars or unstars
		// them and Escape goes back to the chambers.
		void key( std::int32_t key );

		// Tab and the header's switch: Challenge mode or Practice, through the
		// client's mode. a guest plays in the host's mode (#844): false, with
		// a notice.
		bool switch_mode( );

		// the primary button: create the lobby on the chamber, or start it.
		// a campaign run started without a progress reset says so, and starts.
		bool primary( );

		// Reset progress (#399). the first press only asks (confirming( ));
		// a second press runs it: in a coop map this game hosts, at once;
		// in a campaign run's lobby, through the run's first map: with the
		// partner in the session for both of them, else in a splitscreen
		// game of its own. then back at the menu the lobby hosts the run
		// again and invites the partner again. true when the reset started;
		// false when it only asked, or can't start (a notice says why).
		bool reset_progress( );
		// Cancel or Escape on the question: nothing is reset.
		void cancel_reset( );

		// Reset progress asks before it runs.
		bool confirming( ) const noexcept {
			return m_confirm_reset;
		}

		// the coop link: a P2SR host reset this guest's progress.
		void reset_by_host( );

		// back to the lobby when the partner is gone (#1383, partner_return.h).
		// at the menu it waits for this long, then leaves the main menu as it is.
		static constexpr float return_seconds{ 10.0f };

		// this player leaves the map by choice (the pause menu's exit, a
		// reset, a swap): a disconnect that follows goes to the main menu.
		void note_left( ) noexcept {
			m_left_by_choice = true;
		}

		// the engine left a map, and why (MatchLobby's disconnected); before is
		// the session as it was in the map. true when it goes back to the
		// lobby: at the menu the lobby fades in over the main menu, a host's
		// session hosting again on its map and mode, so it can invite again.
		bool disconnected( disconnect_reason_t reason, const lobby_state_t& before, bool swap_running );

		// on the way back to the lobby.
		bool returning( ) const noexcept {
			return m_return.m_pending;
		}

		// the client's p2sr_status line.
		void print_status( print_fn_t print, void* context ) const;

		const ProgressReset& progress( ) const noexcept {
			return m_reset;
		}

		// the reset step acts, and what it says (reset_status_text).
		bool can_reset( ) const noexcept {
			return m_can_reset;
		}

		const char* reset_status( ) const noexcept {
			return m_reset_status;
		}

		bool leave( );
		bool pick( std::int32_t map_index );
		bool select_course( std::int32_t course );
		bool accept( std::size_t invite );
		bool invite( std::size_t friend_row );
		// stars or unstars a friend (a row in Steam's order), kept in the
		// config; the list orders again and the focus follows the friend.
		bool toggle_star( std::size_t friend_row );

		const lobby_view_t& view( ) const noexcept {
			return m_view;
		}

		std::int32_t course( ) const noexcept {
			return m_course;
		}

		// the selected chamber's index in cm_maps; -1 none.
		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

		std::size_t chamber_count( ) const noexcept {
			return m_chamber_count;
		}

		// what shows instead of the chambers in a campaign run.
		const char* campaign_label( ) const noexcept {
			return m_campaign_label;
		}

		std::size_t friend_count( ) const noexcept {
			return m_friend_count;
		}

		const friend_row_t* friends( ) const noexcept {
			return m_friends.data( );
		}

		// the friends list's keyboard focus: the place of the focused row; -1 none.
		std::int32_t friend_focus( ) const noexcept {
			return m_friend_focus;
		}

		// what a friend row's picture shows; empty: the placeholder.
		const char* friend_avatar( std::size_t row ) const noexcept {
			return row < m_friend_count ? m_friends[ row ].m_avatar : "";
		}

		// the invite card the main menu and the pause menu show (#816).
		InviteCard& invite_card( ) noexcept {
			return m_card;
		}

		std::size_t invite_count( ) const noexcept {
			return m_invite_count;
		}

	private:
		void                 refresh( );
		void                 refresh_friends( );
		void                 order( );
		void                 load_stars( );
		void                 save_stars( );
		bool                 is_starred( std::uint64_t id ) const noexcept;
		void                 move_friend_focus( std::int32_t step );
		void                 show_avatars( );
		void                 build_chambers( );
		void                 select_map( const char* map );
		void                 publish( );
		void                 notice( const char* text );
		const lobby_state_t* state( ) const;

		static void on_mode_changed( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_reset_frame( void* context, const frame_event_t& event );
		static void on_return_frame( void* context, const frame_event_t& event );

		// a step of the way back to the lobby; true when it is over.
		bool step_return( const game_state_t* game, float frame_time );
		void end_return( const char* outcome );

		// this game hosts a coop map that finished loading.
		bool hosting_map( ) const;
		// the pass ended: say how, host the run again, invite the partner again.
		void finish_reset( );
		void reinvite( );
		void build_reset_status( );

		std::atomic_bool m_enabled{ true };

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_open{ };
		bool       m_installed{ };

		// what changed() compares with.
		lobby_role_t m_last_role{ lobby_role_t::none };
		bool         m_last_partner{ };
		std::size_t  m_last_invites{ };

		// the campaign run this game hosts or is about to: its map, and the
		// fullgame category's name when one opened it.
		bool m_campaign{ };
		char m_campaign_map[ 64 ]{ };
		char m_campaign_name[ 64 ]{ };

		// the way back to the lobby (#1383): the session it had in the map.
		struct return_t {
			bool                m_pending;
			bool                m_left;  // it left a session the game kept, to host again
			disconnect_reason_t m_reason;
			lobby_role_t        m_role;
			bool                m_campaign;  // the session played the campaign
			char                m_map[ 64 ];
			char                m_partner[ 64 ];
			std::uint32_t       m_menu_frames;  // frames at the menu so far
			float               m_elapsed;      // seconds at the menu
		};
		return_t m_return{ };
		bool     m_left_by_choice{ };
		char     m_return_outcome[ 112 ]{ };  // the last way back, for p2sr_status

		// the progress reset, and the partner it reset with, to invite again.
		ProgressReset m_reset;
		char          m_reset_partner[ 64 ]{ };
		bool          m_reset_local{ };  // a splitscreen game of its own: no partner in it

		// bound values.
		lobby_view_t                                  m_view{ };
		std::int32_t                                  m_course{ };
		char                                          m_course_name[ 48 ]{ };
		std::int32_t                                  m_selected{ -1 };
		std::int32_t                                  m_mode{ };
		bool                                          m_steam{ };
		char                                          m_campaign_label[ 112 ]{ };  // "Campaign run: <category>"
		char                                          m_reset_status[ 112 ]{ };    // the progress reset's state, in a campaign run
		bool                                          m_can_reset{ };              // Reset progress acts
		bool                                          m_confirm_reset{ };          // it was pressed once and asks
		bool                                          m_resetting{ };
		bool                                          m_you_reset{ };
		std::int32_t                                  m_partner_reset{ };  // reset_mark_t
		std::array< course_row_t, course_capacity >   m_courses{ };
		std::size_t                                   m_course_count{ };
		std::array< chamber_row_t, chamber_capacity > m_chambers{ };
		std::size_t                                   m_chamber_count{ };
		std::array< lobby_friend_t, friend_capacity > m_friend_ids{ };
		std::array< friend_row_t, friend_capacity >   m_friends{ };
		std::size_t                                   m_friend_count{ };
		std::int32_t                                  m_friend_focus{ -1 };
		std::vector< std::uint64_t >                  m_stars;  // the starred friends' IDs, read once at install
		setting_id_t                                  m_star_setting{ invalid_setting };
		std::array< lobby_invite_t, invite_capacity > m_invite_ids{ };
		std::array< invite_row_t, invite_capacity >   m_invites{ };
		std::size_t                                   m_invite_count{ };
		InviteCard                                    m_card;
		ChamberBackdrop                               m_backdrop;  // the selected chamber's picture
		AvatarCache                                   m_avatars;   // the friends' pictures, while it is open
	};

}
