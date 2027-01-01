#pragma once

#include "render/avatar_cache.h"
#include "callback.h"
#include "menus/chamber_backdrop.h"
#include "config.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"
#include "invite_card.h"
#include "lobby_workshop.h"
#include "match_lobby_state.h"
#include "partner_return.h"
#include "progress_reset.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the coop lobby in place of the stock one: host a session or join a friend's, invite Steam
// friends, pick a chamber or a campaign run, and start it. what it does to the game goes through
// coop_lobby_actions_t. game thread only.
namespace p2sr::coop_lobby {

	// an online full game run that is under way: the level it is in, the category's first map and its name. without a
	// level there is none.
	struct lobby_run_t {
		const char* m_level{ "" };
		const char* m_first_map{ "" };
		const char* m_category{ "" };
	};

	// what the screen asks of the client. any may be null.
	struct coop_lobby_actions_t {
		// the lobby as the game's session has it; null while it isn't connected to the game (the screen
		// then doesn't open).
		const lobby_state_t* ( *m_state )( void* context );

		// creates the session on map, or changes its map and mode; then the host starts it for both.
		bool ( *m_host )( void* context, const char* map, lobby_mode_t mode );
		bool ( *m_start )( void* context );
		bool ( *m_leave )( void* context );
		bool ( *m_join )( void* context, std::uint64_t lobby );

		// the Steam overlay's invite dialog, one friend's invite, and who there is.
		bool ( *m_invite_overlay )( void* context );
		bool ( *m_invite )( void* context, std::uint64_t friend_id );
		std::size_t ( *m_friends )( void* context, lobby_friend_t* out, std::size_t capacity );
		std::size_t ( *m_invites )( void* context, lobby_invite_t* out, std::size_t capacity );

		// a friend's Steam picture (MatchLobby::avatar); null: placeholders only.
		avatar_status_t ( *m_avatar )( void* context, std::uint64_t id, avatar_t& out );

		void ( *m_set_mode )( void* context, run_mode_t mode );
		void* m_context;

		// the progress reset: a console line, and back to the main menu. without either there is no reset
		// step.
		bool ( *m_command )( void* context, const char* line );
		bool ( *m_leave_map )( void* context );

		// a full game run starts again for both, with their progress reset; false when it isn't one. null: it never does.
		bool ( *m_restart_run )( void* context );

		// a full game run is under way. null: none ever is.
		bool ( *m_in_run )( void* context ){ };

		// this player's own online full game run. null: none ever goes.
		lobby_run_t ( *m_own_run )( void* context ){ };

		// the server's dialogue flags; null keeps them.
		bool ( *m_set_global )( void* context, const char* name, std::int32_t counter );

		// the coop partner as the engine knows it, and the coop link's ask and answer for one on the client.
		coop_partner_t ( *m_partner )( void* context );
		bool ( *m_send_reset )( void* context, std::uint32_t request );
		bool ( *m_reset_confirmed )( void* context, std::uint32_t request );

		// this player's coop progress as the game keeps it.
		coop_progress_t ( *m_progress )( void* context );

		// a workshop map in place of a chamber.
		workshop_actions_t m_workshop;
	};

	// the header and the two player cards.
	struct lobby_view_t {
		// the session: lobby_role_t, lobby_phase_t, and a sentence about it.
		std::int32_t m_role;
		std::int32_t m_phase;
		char         m_status[ 112 ];
		char         m_partner[ 64 ];
		char         m_map[ 48 ];  // its chamber, by name

		// the two players.
		bool m_has_partner;
		bool m_partner_ready;
		bool m_you_ready;
		bool m_in_session;

		// what this player may do.
		bool m_campaign;    // a campaign run, not a chamber: the chamber list makes way
		bool m_goes_on;     // Start goes on with the run that lost its partner
		bool m_workshop;    // a workshop map, not a chamber: the same
		bool m_can_pick;    // the chamber list acts: hosting, or no session yet
		bool m_can_start;   // the host, in the lobby, with a ready partner
		bool m_can_invite;  // the host, with a Steam lobby to invite to
	};

	// campaign: the run this game hosts or is about to host is a campaign run, and goes_on: one that is under way;
	// workshop: it is a workshop map. a guest follows the session's own mode.
	void build_view( const lobby_state_t& state, bool campaign, lobby_view_t& view, bool workshop = false,
	                 bool goes_on = false );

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
		bool         m_gone;  // its friend went offline: the row fades out, free for another
	};

	// a coop chamber's place in cm_maps; -1 for any other map.
	std::int32_t coop_map_index( const char* map ) noexcept;

	// the invite list's order: starred friends first, then the others in Steam's order. places[ row ]
	// is where friends[ row ] shows.
	void order_friends( const lobby_friend_t* friends, const bool* starred, std::size_t count,
	                    std::int32_t* places ) noexcept;

	struct invite_row_t {
		char         m_name[ 64 ];
		std::int32_t m_index;
	};

	// switched off, it doesn't open, and closes at its next frame if it is up.
	class CoopLobbyScreen : public Feature< CoopLobbyScreen > {
	public:
		static constexpr const char* screen_id  = "coop_lobby";
		static constexpr const char* model_name = "coop_lobby";
		static constexpr const char* document   = "screens/coop_lobby/coop_lobby.rml";

		static constexpr std::size_t course_capacity{ 8 };
		static constexpr std::size_t chamber_capacity{ 16 };
		static constexpr std::size_t friend_capacity{ 24 };

		// a row is its friend's while the lobby is open, so there are more rows than friends listed.
		static constexpr std::size_t row_capacity{ 2 * friend_capacity };

		// how often the open lobby asks Steam who is there.
		static constexpr float friend_seconds{ 2.5f };

		// the config setting that keeps the starred friends' Steam IDs, comma separated. the '.' keeps it
		// off the Settings screen; the IDs are never shown or logged.
		static constexpr const char* starred_setting = "coop.starred_friends";

		struct sources_t {
			Ui*                  m_ui;
			Events*              m_events;  // may be null: no mode changes, and it never closes by itself
			const game_state_t*  m_state;   // may be null: a joined session never opens it by itself
			coop_lobby_actions_t m_actions;
			Config*              m_config;  // may be null: stars last until the game closes
		};

		CoopLobbyScreen( );
		~CoopLobbyScreen( ) override;

		void        install( ) override;
		void        remove( ) override;
		void        first_frame( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		bool install( const sources_t& sources );

		// opens the lobby. map, an official coop map, is hosted: as a campaign run when campaign names one
		// or it has no challenge mode. a workshop map is only picked, for a lobby or for split screen. false for
		// any other map, or when the session couldn't be created; the caller says why.
		bool open( const char* map = nullptr, const char* campaign = nullptr );
		void close( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// the lobby's state or its invites changed (MatchLobby's changed). tells: messages say what is new.
		void changed( bool tells = true );

		// keyboard and controller. F moves the keys to the friends list and back; there Up and Down pick a
		// friend, Enter invites them and S stars them. Escape takes one step back.
		void key( std::int32_t key );

		// Tab and the header's switch: Challenge mode or Practice. a guest plays in the host's mode: false,
		// with a notice.
		bool switch_mode( );

		// the primary button: create the lobby, or start it. a full game run asks first while a player's progress isn't
		// reset (confirming( )): start_anyway( ) goes on without the reset. any other campaign session starts and says so.
		bool primary( );
		bool start_anyway( );

		// a workshop map: split screen without a partner, and for a guest getting the map and taking that back.
		bool play_solo( );
		bool get_map( );
		void cancel_get( );

		LobbyWorkshop& workshop( ) noexcept {
			return m_workshop;
		}

		// Reset progress: the first press only asks (confirming( )), the second runs it. with a partner the run starts
		// then; else the lobby hosts it again. true when it started; a notice says why not.
		bool reset_progress( );

		// Cancel or Escape on the question: nothing is reset.
		void cancel_reset( );

		// Reset progress asks before it runs.
		bool confirming( ) const noexcept {
			return m_confirm_reset;
		}

		// the coop link: a P2SR host reset this guest's progress. true when the game shows it as cleared, which is what
		// the host may be told. last: it won't be asked again, so the player hears of it either way.
		bool reset_by_host( bool last );

		// back to the lobby when the partner is gone (partner_return.h): how long it waits for the menu
		// before it gives up.
		static constexpr float return_seconds{ 10.0f };

		// this player leaves the map by choice (the pause menu's exit, a reset, a swap): a disconnect that
		// follows goes to the main menu.
		void note_left( ) noexcept {
			m_left_by_choice = true;
		}

		// the engine left a map, and why; before is the session as it was in the map. true when it goes
		// back to the lobby, where a host's session hosts again on its map and mode.
		bool disconnected( disconnect_reason_t reason, const lobby_state_t& before, bool swap_running );

		// on the way back to the lobby.
		bool returning( ) const noexcept {
			return m_return.m_pending;
		}

		// Go on and Start over, when a run was under way as the partner was lost: in its level, or from its first map. the
		// session moves there.
		bool pick_start( bool goes_on );

		// -- the match session behind it (coop_lobby_client.cpp) --

		// it changed, or the engine left its map. while a host swap goes on, that stays quiet.
		void session_changed( );
		void partner_gone( disconnect_reason_t reason, const lobby_state_t& before );

		// the game's matchmaking can't be used: the row goes off.
		void session_failed( const char* why );

		// null without one.
		const lobby_state_t* game_session( ) const;

		// the host starts its map for both.
		bool start_session( );
		bool leave_session( );

		// whether this session starts the full game category again. on another map a run goes on, as it does when its
		// partner comes back.
		bool begins_run( const lobby_state_t& session ) const;

		// the run this session plays starts again for both, as the Restart key does it: with a reset of both players. right
		// after its first map loaded it can begin there.
		bool restart_run( );
		bool in_run( ) const;

		lobby_run_t own_run( ) const;

		// this player's coop progress in the game's own keeping, for the reset's wait.
		coop_progress_t saved_progress( ) const;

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

		// the buttons and the lists.
		bool leave( );
		bool pick( std::int32_t map_index );
		bool select_course( std::int32_t course );
		bool accept( std::size_t invite );
		bool invite( std::size_t friend_row );

		// stars or unstars a friend (a row in Steam's order), kept in the config; the focus follows the
		// friend.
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

		// the friends listed. a row of friends( ) is gone once its friend went offline.
		std::size_t friend_count( ) const noexcept {
			return static_cast< std::size_t >( m_listed );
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
			return row < m_friend_count && !m_friends[ row ].m_gone ? m_friends[ row ].m_avatar : "";
		}

		// the invite card the main menu and the pause menu show.
		InviteCard& invite_card( ) noexcept {
			return m_card;
		}

		std::size_t invite_count( ) const noexcept {
			return m_invite_count;
		}

	private:
		// what it asks of the client: coop_lobby_client.cpp.
		sources_t               client_sources( ) const;
		workshop_actions_t      workshop_actions( ) const;
		const workshop::item_t* workshop_answer( float seconds );
		bool                    play_workshop_solo( const char* map );

		// the screen: coop_lobby_screen.cpp.
		bool                 bind_model( );
		void                 bind_events( model_binder_t& bind );
		bool                 open_on( const char* map, const char* campaign, const lobby_state_t& lobby );
		bool                 host_on( const char* map, const char* campaign );
		void                 follow_session( const lobby_state_t& lobby );
		const char*          what( ) const noexcept;  // what is played, inside a sentence
		void                 refresh( );
		void                 refresh_invites( );
		void                 build_campaign_label( bool guest );
		void                 notice_changes( const lobby_state_t& now, std::size_t invites_before );
		void                 publish( );
		void                 notice( const char* text );
		const lobby_state_t* state( ) const;

		// its keys and buttons.
		bool create_lobby( );
		bool start( );
		void pick_mode( std::int32_t mode );
		void overlay_button( );
		void invite_overlay( );
		bool friend_key( std::int32_t key );
		void move_chamber( std::int32_t step );

		// a workshop map: coop_lobby_workshop.cpp.
		void bind_workshop( model_binder_t& bind );
		bool pick_workshop( const char* map, const lobby_state_t& lobby );
		void refresh_workshop( const lobby_state_t& lobby );

		// the friends, the courses and the chambers: coop_lobby_lists.cpp.
		void        refresh_friends( );
		bool        same_friends( const lobby_friend_t* now, std::size_t count ) const noexcept;
		void        place_friends( const lobby_friend_t* now, std::size_t count );
		std::size_t row_of( std::uint64_t id ) const noexcept;
		std::size_t focused_row( ) const noexcept;
		void        order( );
		void        load_stars( );
		void        save_stars( );
		bool        starred( std::uint64_t id ) const noexcept;
		void        move_friend_focus( std::int32_t step );
		void        show_avatars( );
		void        build_courses( );
		void        build_chambers( );
		void        select_map( const char* map );

		void on_mode_changed( const mode_changed_event_t& event );
		void on_frame( const frame_event_t& event );

		// the way back to the lobby: coop_lobby_return.cpp. step_return is true when it is over.
		void on_return_frame( const frame_event_t& event );
		bool step_return( const game_state_t* game, float frame_time );
		void reopen( bool host_again );
		void notice_return( );
		void end_return( const char* outcome );

		// the progress reset: coop_lobby_reset.cpp.
		void on_map_loaded( const map_loaded_event_t& event );
		void on_both_in( const coop_level_resume_event_t& event );
		void on_reset_frame( const frame_event_t& event );
		bool hosting_map( ) const;
		bool lobby_can_reset( );
		bool start_reset( bool in_map );
		void finish_reset( );
		void reinvite( );
		void build_reset_status( );

		// the question before a reset; before_start: Start asked it, so it offers to start anyway.
		void         ask_reset( bool before_start );
		reset_mark_t partner_mark( ) const noexcept;
		bool         start_needs_reset( ) const noexcept;

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_open{ };
		bool       m_installed{ };

		// what changed() compares with.
		lobby_role_t m_last_role{ lobby_role_t::none };
		bool         m_last_partner{ };
		std::size_t  m_last_invites{ };

		// the campaign run this game hosts or is about to: its map, and the fullgame category's name when
		// one opened it.
		bool m_campaign{ };
		char m_campaign_map[ 64 ]{ };
		char m_campaign_name[ 64 ]{ };

		// the level where a run that lost its partner can go on, empty without one, and whether Start does that.
		char m_run_level[ 64 ]{ };
		bool m_goes_on{ };

		LobbyWorkshop m_workshop;

		// the way back to the lobby: the session it had in the map.
		struct return_t {
			bool                m_pending;
			bool                m_left;  // it left a session the game kept, to host again
			disconnect_reason_t m_reason;
			lobby_role_t        m_role;
			bool                m_campaign;  // the session played the campaign
			char                m_map[ 128 ];
			char                m_category[ 64 ];  // its run's name, as the lobby's m_campaign_name
			char                m_level[ 64 ];     // where its run goes on; empty: it starts on m_map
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
		bool          m_reset_local{ };    // a splitscreen game of its own: no partner in it
		bool          m_reset_both_in{ };  // both players are done loading its map
		bool          m_reset_at_load{ };  // its map loads for the reset, so nobody has played in it yet

		// bound values: the session, the course and the chamber picked, the mode.
		lobby_view_t m_view{ };
		std::int32_t m_course{ };
		char         m_course_name[ 48 ]{ };
		std::int32_t m_selected{ -1 };
		std::int32_t m_mode{ };

		// a campaign run: "Campaign run: <category>", and its progress reset.
		char         m_campaign_label[ 112 ]{ };
		char         m_reset_status[ 112 ]{ };
		bool         m_can_reset{ };      // Reset progress acts
		bool         m_confirm_reset{ };  // it was pressed once and asks
		bool         m_start_waits{ };    // Start asked, and waits for the answer
		bool         m_resetting{ };
		bool         m_you_reset{ };
		std::int32_t m_partner_reset{ };  // reset_mark_t

		// the course pills and the course's chambers.
		std::array< course_row_t, course_capacity >   m_courses{ };
		std::size_t                                   m_course_count{ };
		std::array< chamber_row_t, chamber_capacity > m_chambers{ };
		std::size_t                                   m_chamber_count{ };

		// the friends in their rows, and the rows as the list shows them. m_listed_rows: the row of each
		// friend listed, in Steam's order.
		std::array< lobby_friend_t, row_capacity > m_friend_ids{ };
		std::array< friend_row_t, row_capacity >   m_friends{ };
		std::size_t                                m_friend_count{ };  // the rows in use
		std::array< std::size_t, friend_capacity > m_listed_rows{ };
		std::int32_t                               m_listed{ };
		std::int32_t                               m_depth{ };  // the most listed this visit, so the list never shrinks
		std::int32_t                               m_friend_focus{ -1 };
		float                                      m_friend_age{ };  // seconds since Steam was asked

		// the starred friends' IDs, read once at install.
		std::vector< std::uint64_t > m_stars;
		setting_id_t                 m_star_setting{ invalid_setting };

		// the invites, newest first.
		std::array< lobby_invite_t, max_invites > m_invite_ids{ };
		std::array< invite_row_t, max_invites >   m_invites{ };
		std::size_t                               m_invite_count{ };

		// the invite card, the selected chamber's picture, and the friends' pictures while it is open.
		InviteCard      m_card;
		ChamberBackdrop m_backdrop;
		AvatarCache     m_avatars;
	};

}
