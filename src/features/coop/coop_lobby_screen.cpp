#include "coop_lobby_screen.h"

#include "cm_maps.h"
#include "demos/demos_screen.h"
#include "display_format.h"
#include "game_maps.h"
#include "lobby_gate.h"
#include "match_lobby.h"
#include "partner_name.h"
#include "screen_input.h"
#include "text.h"
#include "render/ui_fonts.h"
#include "workshop/map_files.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

// the coop lobby: the screen, the session it shows, and what its keys and buttons do.
namespace p2sr::coop_lobby {
	namespace {
		const ui_field_t course_fields[]{
		    { "label", ui_value_t::text, offsetof( course_row_t, m_label ), sizeof( course_row_t::m_label ) },
		    { "index", ui_value_t::integer, offsetof( course_row_t, m_index ), 0 },
		};

		const ui_field_t chamber_fields[]{
		    { "name", ui_value_t::text, offsetof( chamber_row_t, m_name ), sizeof( chamber_row_t::m_name ) },
		    { "number", ui_value_t::text, offsetof( chamber_row_t, m_number ), sizeof( chamber_row_t::m_number ) },
		    { "index", ui_value_t::integer, offsetof( chamber_row_t, m_index ), 0 },
		};

		const ui_field_t friend_fields[]{
		    { "name", ui_value_t::text, offsetof( friend_row_t, m_name ), sizeof( friend_row_t::m_name ) },
		    { "detail", ui_value_t::text, offsetof( friend_row_t, m_detail ), sizeof( friend_row_t::m_detail ) },
		    { "avatar", ui_value_t::text, offsetof( friend_row_t, m_avatar ), sizeof( friend_row_t::m_avatar ) },
		    { "index", ui_value_t::integer, offsetof( friend_row_t, m_index ), 0 },
		    { "place", ui_value_t::integer, offsetof( friend_row_t, m_place ), 0 },
		    { "in_game", ui_value_t::toggle, offsetof( friend_row_t, m_in_game ), 0 },
		    { "starred", ui_value_t::toggle, offsetof( friend_row_t, m_starred ), 0 },
		    { "gone", ui_value_t::toggle, offsetof( friend_row_t, m_gone ), 0 },
		};

		const ui_field_t invite_fields[]{
		    { "name", ui_value_t::text, offsetof( invite_row_t, m_name ), sizeof( invite_row_t::m_name ) },
		    { "index", ui_value_t::integer, offsetof( invite_row_t, m_index ), 0 },
		};

		// an official coop map: a chamber, or one without challenge mode (the calibration course, the hubs,
		// the credits).
		bool coop_map_known( const char* map ) noexcept {
			const transition_map_t* transition = map ? find_transition_map( map ) : nullptr;
			return coop_map_index( map ) >= 0 || ( transition && transition->m_mode == cm_mode_t::coop );
		}
	}

	CoopLobbyScreen::CoopLobbyScreen( )
	    : Feature{ "coop_lobby",
	               "host, invite, join and start coop chambers from the client's coop lobby instead of the game's own" } {
		frontend( );
		goes_in( stage_t::menus );

		// the game's match session behind it, and what goes before one.
		needs< MatchLobby >( );
		needs< LobbyGate >( );
	}

	CoopLobbyScreen::~CoopLobbyScreen( ) {
		remove( );
	}

	bool CoopLobbyScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources                           = sources;
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		load_stars( );

		// the invite card.
		InviteCard::sources_t card{ };
		card.m_invites = actions.m_invites;
		card.m_join    = actions.m_join;
		card.m_context = actions.m_context;
		m_card.set_sources( card );

		// the first course, nothing picked.
		build_courses( );
		m_course   = 0;
		m_selected = -1;
		m_campaign = false;
		build_chambers( );

		m_avatars.set_source( actions.m_avatar, actions.m_context );
		m_workshop.install( actions.m_workshop, m_backdrop );

		// the progress reset.
		reset_actions_t reset{ };
		reset.m_command     = actions.m_command;
		reset.m_leave_map   = actions.m_leave_map;
		reset.m_restart_run = actions.m_restart_run;
		reset.m_set_global  = actions.m_set_global;
		reset.m_send        = actions.m_send_reset;
		reset.m_confirmed   = actions.m_reset_confirmed;
		reset.m_context     = actions.m_context;
		reset.m_progress    = actions.m_progress;
		m_reset.set_actions( reset );

		// a map loading outside a reset pass starts play: progress moves on.
		if( Events* events = m_sources.m_events ) {
			const auto mode_changed = member_callback< &CoopLobbyScreen::on_mode_changed >;
			const auto map_loaded   = member_callback< &CoopLobbyScreen::on_map_loaded >;
			const auto both_in      = member_callback< &CoopLobbyScreen::on_both_in >;
			if( !events->add_listener< mode_changed_event_t >( mode_changed, this ) ||
			    !events->add_listener< map_loaded_event_t >( map_loaded, this ) ||
			    !events->add_listener< coop_level_resume_event_t >( both_in, this ) )
				return false;
		}

		// the screen.
		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && ui.add_screen( screen_id, document );
		return m_installed;
	}

	bool CoopLobbyScreen::bind_model( ) {
		Ui&            ui = *m_sources.m_ui;
		model_binder_t bind{ ui, m_model, this };

		// the header and the player cards.
		bind.value( "role", m_view.m_role );
		bind.value( "phase", m_view.m_phase );
		bind.value( "status", m_view.m_status );
		bind.value( "partner", m_view.m_partner );
		bind.value( "lobby_map", m_view.m_map );
		bind.value( "has_partner", m_view.m_has_partner );
		bind.value( "partner_ready", m_view.m_partner_ready );
		bind.value( "you_ready", m_view.m_you_ready );
		bind.value( "in_session", m_view.m_in_session );
		bind.value( "can_pick", m_view.m_can_pick );
		bind.value( "can_start", m_view.m_can_start );
		bind.value( "can_invite", m_view.m_can_invite );

		// the run and its progress reset.
		bind.value( "campaign", m_view.m_campaign );
		bind.value( "campaign_label", m_campaign_label );
		bind.value( "run_level", m_run_level );
		bind.value( "goes_on", m_view.m_goes_on );
		bind.value( "reset_status", m_reset_status );
		bind.value( "can_reset", m_can_reset );
		bind.value( "confirm_reset", m_confirm_reset );
		bind.value( "start_waits", m_start_waits );
		bind.value( "resetting", m_resetting );
		bind.value( "you_reset", m_you_reset );
		bind.value( "partner_reset", m_partner_reset );

		// what is picked.
		bind.value( "course", m_course );
		bind.value( "course_name", m_course_name );
		bind.value( "selected", m_selected );
		bind.value( "mode", m_mode );
		bind.also( m_backdrop.bind( ui, m_model ) );

		bind_workshop( bind );

		// the lists.
		bind.list( "courses", course_fields, m_courses.data( ), m_course_count );
		bind.list( "chambers", chamber_fields, m_chambers.data( ), m_chamber_count );
		bind.value( "friend_focus", m_friend_focus );
		bind.value( "listed", m_listed );
		bind.value( "depth", m_depth );
		bind.list( "friends", friend_fields, m_friends.data( ), m_friend_count );
		bind.list( "invites", invite_fields, m_invites.data( ), m_invite_count );
		bind_events( bind );

		return bind.m_bound;
	}

	void CoopLobbyScreen::bind_events( model_binder_t& bind ) {
		bind.event< &CoopLobbyScreen::select_course >( "course" );
		bind.event< &CoopLobbyScreen::pick >( "pick" );
		bind.event< &CoopLobbyScreen::primary >( "primary" );
		bind.event< &CoopLobbyScreen::leave >( "leave" );
		bind.event< &CoopLobbyScreen::reset_progress >( "reset" );
		bind.event< &CoopLobbyScreen::cancel_reset >( "cancel_reset" );
		bind.event< &CoopLobbyScreen::start_anyway >( "start_anyway" );
		bind.event< &CoopLobbyScreen::pick_start >( "go_on" );
		bind.event< &CoopLobbyScreen::overlay_button >( "invite_overlay" );
		bind.event< &CoopLobbyScreen::invite >( "invite" );
		bind.event< &CoopLobbyScreen::toggle_star >( "star" );
		bind.event< &CoopLobbyScreen::accept >( "accept" );
		bind.event< &CoopLobbyScreen::pick_mode >( "mode" );
		bind.event< &CoopLobbyScreen::key >( "key" );
	}

	void CoopLobbyScreen::pick_mode( std::int32_t mode ) {
		if( mode != m_mode )
			switch_mode( );
	}

	void CoopLobbyScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_avatars.release( );
		m_workshop.remove( );

		// no invites without the lobby: the card goes.
		m_card.set_sources( { } );

		m_card.refresh( );

		// nothing is kept.
		m_friend_count = 0;
		m_listed       = 0;
		m_friend_focus = -1;
		m_stars.clear( );
		m_star_setting = invalid_setting;
		m_model        = invalid_model;
		m_open         = false;
		m_installed    = false;
		m_sources      = { };
		m_last_role    = lobby_role_t::none;
		m_last_partner = false;
		m_last_invites = 0;
		m_campaign     = false;
		m_return       = { };
	}

	const lobby_state_t* CoopLobbyScreen::state( ) const {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		return actions.m_state ? actions.m_state( actions.m_context ) : nullptr;
	}

	bool CoopLobbyScreen::open( const char* map, const char* campaign ) {
		const lobby_state_t* lobby = state( );
		if( !m_installed || !on( ) || !lobby )
			return false;

		m_friend_focus = -1;

		// a coop map to play, or the menu's own way in.
		if( map && map[ 0 ] ) {
			if( !open_on( map, campaign, *lobby ) )
				return false;
		}
		else
			follow_session( *lobby );

		// a new visit lists the friends from the start.
		if( !m_open ) {
			m_friend_count = 0;
			m_listed       = 0;
			m_depth        = 0;
		}

		refresh_friends( );
		refresh( );
		if( m_open )
			return true;

		// show the screen.
		m_open = m_sources.m_ui->open( screen_id ) || m_sources.m_ui->showing( screen_id );

		// the map starting closes it, so it watches frames only while open.
		if( m_open && m_sources.m_events )
			m_sources.m_events->add_listener< frame_event_t >( member_callback< &CoopLobbyScreen::on_frame >, this );

		return m_open;
	}

	// a guest's lobby stays on the host's map.
	bool CoopLobbyScreen::open_on( const char* map, const char* campaign, const lobby_state_t& lobby ) {
		if( workshop::map_number( map ) != 0 )
			return pick_workshop( map, lobby );

		return coop_map_known( map ) && ( lobby.m_role == lobby_role_t::guest || host_on( map, campaign ) );
	}

	// hosts map: a campaign run when campaign names one, or the map has no challenge mode. on the way back a run that is
	// under way is hosted in its level instead.
	bool CoopLobbyScreen::host_on( const char* map, const char* campaign ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		const bool                  run     = campaign || coop_map_index( map ) < 0;
		const lobby_mode_t          mode    = run ? lobby_mode_t::campaign : lobby_mode_t::challenge;

		const char* const level = returning( ) ? m_return.m_level : "";
		if( !actions.m_host || !actions.m_host( actions.m_context, level[ 0 ] ? level : map, mode ) )
			return false;

		// remember what is played.
		copy_text( m_run_level, level );
		m_goes_on = level[ 0 ] != '\0';
		m_workshop.drop( );
		m_campaign = run;
		copy_text( m_campaign_map, run ? map : "" );
		copy_text( m_campaign_name, run && campaign ? campaign : "" );

		if( !run )
			select_map( map );

		return true;
	}

	// the view when no map was asked for: the chambers, or the session this game hosts already.
	void CoopLobbyScreen::follow_session( const lobby_state_t& lobby ) {
		if( lobby.m_role == lobby_role_t::none ) {
			m_campaign = false;
			m_workshop.drop( );
		}

		if( lobby.m_role != lobby_role_t::host )
			return;

		// a host swap creates one without the screen: follow its mode and chamber.
		if( !workshop_session( lobby ) )
			m_workshop.drop( );
		else
			m_workshop.pick( lobby.m_map );

		if( m_campaign != campaign_session( lobby ) ) {
			m_campaign = !m_campaign;
			copy_text( m_campaign_map, "" );
			copy_text( m_campaign_name, "" );
			copy_text( m_run_level, "" );
			m_goes_on = false;
		}

		if( !m_campaign && coop_map_index( lobby.m_map ) >= 0 )
			select_map( lobby.m_map );
	}

	void CoopLobbyScreen::close( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( member_callback< &CoopLobbyScreen::on_frame >, this );

		if( m_installed && m_open ) {
			// the rows let go of the pictures before they are freed: the screen is still drawn while it fades
			// out.
			for( std::size_t row = 0; row < m_friend_count; ++row )
				m_friends[ row ].m_avatar[ 0 ] = '\0';

			m_workshop.drop( );
			publish( );
			m_sources.m_ui->close( screen_id );
		}

		// the pictures go too.
		m_avatars.release( );
		m_workshop.release_pictures( );
		m_open          = false;
		m_confirm_reset = false;
	}

	// the session moved on: the view follows, and a few moments get a toast.
	void CoopLobbyScreen::changed( bool tells ) {
		if( !m_installed )
			return;

		// the session as it is now.
		const lobby_state_t* lobby = state( );
		const lobby_state_t  empty{ };
		const lobby_state_t& now = lobby ? *lobby : empty;

		const std::size_t invites_before = m_last_invites;
		refresh( );

		// the card on the main menu and the pause menu follows the invites too.
		m_card.refresh( );

		if( tells )
			notice_changes( now, invites_before );

		// a session joined from the Steam overlay opens the lobby at the menu, so the stock lobby is never
		// needed.
		const game_state_t* game    = m_sources.m_state;
		const bool          at_menu = game && game->m_map[ 0 ] == '\0' && !game->m_loading;

		const bool new_role = now.m_role != m_last_role;
		m_last_role         = now.m_role;
		m_last_partner      = now.m_partner;

		if( new_role && now.m_role == lobby_role_t::guest && at_menu && !m_open )
			open( );
	}

	// a toast for a new invite, and for a partner who joined.
	void CoopLobbyScreen::notice_changes( const lobby_state_t& now, std::size_t invites_before ) {
		const game_state_t* game   = m_sources.m_state;
		const bool          in_map = game && game->m_map[ 0 ] != '\0';

		// in a map the toast says where the card is.
		if( on( ) && m_invite_count > invites_before ) {
			char text[ 112 ];
			std::snprintf( text, sizeof( text ),
			               in_map ? "%s invited you to coop: accept it in the pause menu" : "%s invited you to coop",
			               m_invites[ 0 ].m_name );
			notice( text );
		}

		if( now.m_role == lobby_role_t::host && now.m_partner && !m_last_partner ) {
			char text[ 96 ];
			std::snprintf( text, sizeof( text ), "%s joined the lobby", coop::partner_at_start( now.m_partner_name ) );
			notice( text );
		}

		// or who went while a map was on its way.
		if( !m_open || !m_view.m_workshop )
			return;

		if( now.m_role == lobby_role_t::host && !now.m_partner && m_last_partner )
			notice( "Your partner left the lobby" );
		else if( now.m_role == lobby_role_t::none && m_last_role == lobby_role_t::guest )
			notice( "The host closed the lobby" );
	}

	// the screen's values, from the session and the invites as they are.
	void CoopLobbyScreen::refresh( ) {
		const lobby_state_t* lobby = state( );
		const lobby_state_t  empty{ };
		refresh_workshop( lobby ? *lobby : empty );

		const bool guest = lobby && lobby->m_role == lobby_role_t::guest;
		build_campaign_label( guest );

		build_reset_status( );

		// a guest follows the host's chamber.
		if( guest && lobby->m_map[ 0 ] )
			select_map( lobby->m_map );

		refresh_invites( );
		publish( );
	}

	// the run instead of the chambers: the category that opened it, else its map (a guest's: the host's).
	void CoopLobbyScreen::build_campaign_label( bool guest ) {
		m_campaign_label[ 0 ] = '\0';
		if( !m_view.m_campaign )
			return;

		const char* name = m_campaign_name;
		if( guest )
			name = m_view.m_map;
		else if( !name[ 0 ] )
			name = demos::map_display_name( m_campaign_map );

		if( name[ 0 ] )
			std::snprintf( m_campaign_label, sizeof( m_campaign_label ), "Campaign run: %s", name );
		else
			copy_text( m_campaign_label, "Campaign run" );
	}

	void CoopLobbyScreen::refresh_invites( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		m_invite_count                      = 0;
		if( actions.m_invites )
			m_invite_count = actions.m_invites( actions.m_context, m_invite_ids.data( ), max_invites );

		// newest first.
		std::uint32_t scripts = missing_font_scripts( m_view.m_partner );
		for( std::size_t row = 0; row < m_invite_count; ++row ) {
			const lobby_invite_t& invite = m_invite_ids[ m_invite_count - 1 - row ];
			copy_text( m_invites[ row ].m_name, invite.m_name );
			m_invites[ row ].m_index = static_cast< std::int32_t >( row );
			scripts |= missing_font_scripts( invite.m_name );
		}

		// a name in a script the theme's fonts lack needs an OS font.
		m_last_invites = m_invite_count;
		load_fallback_fonts( scripts );
	}

	// a chamber of the list: the host's session moves to it at once.
	bool CoopLobbyScreen::pick( std::int32_t map_index_value ) {
		const bool exists = map_index_value >= 0 && static_cast< std::size_t >( map_index_value ) < cm_map_count;
		if( !exists || cm_maps[ map_index_value ].m_mode != cm_mode_t::coop )
			return false;

		// may this player pick?
		if( !m_view.m_can_pick ) {
			const bool other = m_view.m_campaign || m_view.m_workshop;
			notice( other ? "This lobby is for something else: leave it to play a chamber" : "The host picks the chamber" );
			return false;
		}

		const char* file = cm_maps[ map_index_value ].m_file;

		// an open session moves with it. Without one nothing is hosted here: that would create a lobby.
		if( m_view.m_in_session ) {
			const coop_lobby_actions_t& actions = m_sources.m_actions;

			const bool moved = actions.m_host && actions.m_host( actions.m_context, file, lobby_mode_t::challenge );

			if( !moved ) {
				notice( "The chamber couldn't change" );
				return false;
			}
		}

		select_map( file );
		refresh( );

		return true;
	}

	bool CoopLobbyScreen::primary( ) {
		if( !m_view.m_in_session || m_view.m_phase == static_cast< std::int32_t >( lobby_phase_t::failed ) )
			return create_lobby( );

		// only the host starts, with a partner who is ready.
		char text[ 64 ];

		if( m_view.m_role == static_cast< std::int32_t >( lobby_role_t::guest ) ) {
			if( get_map( ) )
				return true;

			std::snprintf( text, sizeof( text ), "The host starts the %s", what( ) );
			notice( text );

			return false;
		}

		if( !m_view.m_can_start ) {
			notice( m_view.m_has_partner ? "Your partner isn't ready yet"
			                             : "A partner is needed: invite a friend first" );
			return false;
		}

		// old progress is asked about first. the question opens on the other side of the screen, so say so here.
		if( start_needs_reset( ) ) {
			ask_reset( true );
			notice( "Not everyone's progress is reset yet. Reset it, or start anyway" );

			return false;
		}

		return start( );
	}

	bool CoopLobbyScreen::start_anyway( ) {
		if( !m_confirm_reset || !m_start_waits || !m_view.m_can_start )
			return false;

		cancel_reset( );
		return start( );
	}

	// starts the session, and says what isn't known of the players' progress.
	bool CoopLobbyScreen::start( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( !actions.m_start || !actions.m_start( actions.m_context ) ) {
			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "The %s couldn't start", what( ) );
			notice( text );

			return false;
		}

		// a chamber or a workshop map needs no reset.
		if( !m_view.m_campaign || !m_can_reset )
			return true;

		// a stock partner can't confirm, so their part stays open after every reset.
		const reset_mark_t partner = partner_mark( );
		if( m_reset.you( ) == reset_mark_t::reset && partner == reset_mark_t::unconfirmed )
			notice( "Couldn't confirm your partner's reset. Ask them to check their progress" );
		else if( m_reset.you( ) != reset_mark_t::reset || partner != reset_mark_t::reset )
			notice( "Started without a confirmed progress reset. Online coop runs need a reset first" );

		return true;
	}

	// the session on the chamber picked, or on the run's first map or the level where it goes on.
	bool CoopLobbyScreen::create_lobby( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		const bool                  own_map = !m_campaign && m_workshop.map( )[ 0 ];
		if( !m_campaign && !own_map && m_selected < 0 ) {
			notice( "Pick a chamber first" );
			return false;
		}

		const char*  map  = m_goes_on ? m_run_level : m_campaign_map;
		lobby_mode_t mode = lobby_mode_t::campaign;

		if( own_map ) {
			map  = m_workshop.map( );
			mode = lobby_mode_t::workshop;
		}
		else if( !m_campaign ) {
			map  = cm_maps[ m_selected ].m_file;
			mode = lobby_mode_t::challenge;
		}

		if( !actions.m_host || !actions.m_host( actions.m_context, map, mode ) ) {
			notice( "The lobby couldn't be created" );
			return false;
		}

		refresh( );
		return true;
	}

	// the empty session goes with the screen.
	bool CoopLobbyScreen::leave( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( m_view.m_in_session && actions.m_leave )
			actions.m_leave( actions.m_context );

		close( );
		return true;
	}

	bool CoopLobbyScreen::accept( std::size_t row ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( row >= m_invite_count )
			return false;

		// newest first, so the rows run backwards.
		const lobby_invite_t& invite = m_invite_ids[ m_invite_count - 1 - row ];
		if( !actions.m_join || !actions.m_join( actions.m_context, invite.m_lobby ) ) {
			notice( "The invite couldn't be accepted" );
			return false;
		}

		refresh( );
		return true;
	}

	bool CoopLobbyScreen::invite( std::size_t row ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;

		if( row >= m_friend_count || m_friends[ row ].m_gone )
			return false;

		const bool invited = m_view.m_can_invite && actions.m_invite &&
		                     actions.m_invite( actions.m_context, m_friend_ids[ row ].m_id );
		if( !invited ) {
			notice( m_view.m_can_invite ? "The invite couldn't be sent" : "Create the lobby first" );
			return false;
		}

		char text[ 96 ];
		std::snprintf( text, sizeof( text ), "Invited %s", m_friend_ids[ row ].m_name );
		notice( text );

		return true;
	}

	void CoopLobbyScreen::key( std::int32_t key ) {

		// the friends list has them first, while it is in use.
		if( friend_key( key ) )
			return;

		switch( key ) {
		case ui_key::f:
			if( m_view.m_can_invite && m_listed > 0 ) {
				m_friend_focus = 0;
				publish( );
			}

			break;

		case ui_key::up:
		case ui_key::down:
			move_chamber( key == ui_key::up ? -1 : 1 );
			break;

		case ui_key::left:
			select_course( m_course - 1 );
			break;

		case ui_key::right:
			select_course( m_course + 1 );
			break;

		case ui_key::enter:
		case ui_key::numpad_enter:
			primary( );
			break;

		case ui_key::escape:
			// Escape answers the question first; the next one leaves.
			if( m_confirm_reset )
				cancel_reset( );
			else
				leave( );

			break;

		case ui_key::i:
			invite_overlay( );
			break;

		case ui_key::tab:
			switch_mode( );
			break;

		case ui_key::s:
			play_solo( );
			break;

		case ui_key::c:
			cancel_get( );
			break;

		default:
			break;
		}
	}

	void CoopLobbyScreen::overlay_button( ) {
		key( ui_key::i );
	}

	void CoopLobbyScreen::invite_overlay( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( m_view.m_can_invite && actions.m_invite_overlay && actions.m_invite_overlay( actions.m_context ) )
			return;

		notice( m_view.m_can_invite ? "The Steam overlay is off: invite from the friends list"
		                            : "Create the lobby first" );
	}

	// the friends list has the keys only while inviting. false for a key it has no use for.
	bool CoopLobbyScreen::friend_key( std::int32_t key ) {
		// is it in use?
		if( m_friend_focus >= 0 && ( !m_view.m_can_invite || m_listed == 0 ) )
			m_friend_focus = -1;
		if( m_friend_focus < 0 )
			return false;

		// which friend is it on?
		const std::size_t row = focused_row( );

		switch( key ) {
		case ui_key::up:
		case ui_key::down:
			move_friend_focus( key == ui_key::up ? -1 : 1 );
			return true;

		case ui_key::enter:
		case ui_key::numpad_enter:
			invite( row );
			return true;

		case ui_key::s:
			toggle_star( row );
			return true;

		case ui_key::f:
		case ui_key::escape:
			m_friend_focus = -1;
			publish( );
			return true;

		default:
			return false;
		}
	}

	// the next chamber of the course, from the selected one; a campaign run or a workshop map has none to pick.
	void CoopLobbyScreen::move_chamber( std::int32_t step ) {
		if( m_view.m_campaign || m_view.m_workshop )
			return;

		std::size_t row = 0;
		while( row < m_chamber_count && m_chambers[ row ].m_index != m_selected )
			++row;

		const std::int32_t next = row == m_chamber_count ? 0 : static_cast< std::int32_t >( row ) + step;
		if( next >= 0 && static_cast< std::size_t >( next ) < m_chamber_count )
			pick( m_chambers[ static_cast< std::size_t >( next ) ].m_index );
	}

	// a guest plays in the host's mode, so only the host or a player without a lobby switches it.
	bool CoopLobbyScreen::switch_mode( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( m_view.m_role == static_cast< std::int32_t >( lobby_role_t::guest ) ) {
			notice( "The host picks Challenge mode or Practice" );
			return false;
		}

		if( !actions.m_set_mode )
			return false;

		actions.m_set_mode( actions.m_context, m_mode == 0 ? run_mode_t::practice : run_mode_t::run );
		return true;
	}

	void CoopLobbyScreen::publish( ) {
		// the picture follows the selection; a run shows the game's.
		const bool  chamber = !m_view.m_campaign && !m_view.m_workshop && m_selected >= 0;
		const char* behind  = chamber ? cm_maps[ m_selected ].m_file : nullptr;
		m_backdrop.select( m_view.m_workshop ? m_workshop.behind( ) : behind );

		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void CoopLobbyScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	void CoopLobbyScreen::on_mode_changed( const mode_changed_event_t& event ) {
		m_mode = event.m_mode == run_mode_t::run ? 0 : 1;
		publish( );
	}

	// only while open.
	void CoopLobbyScreen::on_frame( const frame_event_t& event ) {
		// a map running (the session started it) or the row going off closes it.
		const bool playing = event.m_state && ( event.m_state->m_map[ 0 ] != '\0' || event.m_state->m_loading );
		if( !on( ) || playing ) {
			close( );
			return;
		}

		// friends come and go while it is up.
		m_friend_age += event.m_frame_time;
		if( m_friend_age >= friend_seconds )
			refresh_friends( );

		// a workshop map: the partner's download, and what Steam says.
		const lobby_state_t* const lobby = state( );
		if( lobby && m_workshop.tick( event.m_frame_time, *lobby ) )
			refresh( );

		// the pictures that arrived.
		const bool arrived = m_avatars.tick( event.m_frame_time );
		if( arrived )
			show_avatars( );

		if( m_backdrop.tick( event.m_frame_time ) || arrived )
			publish( );
	}

}
