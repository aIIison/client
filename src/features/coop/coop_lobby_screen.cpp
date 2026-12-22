#include "coop_lobby_screen.h"

#include "cm_maps.h"
#include "demos/demos_screen.h"
#include "display_format.h"
#include "game_maps.h"
#include "screen_input.h"
#include "text.h"
#include "render/ui_fonts.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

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
		};

		const ui_field_t invite_fields[]{
		    { "name", ui_value_t::text, offsetof( invite_row_t, m_name ), sizeof( invite_row_t::m_name ) },
		    { "index", ui_value_t::integer, offsetof( invite_row_t, m_index ), 0 },
		};

		template < std::size_t count >
		constexpr std::size_t field_count( const ui_field_t ( & )[ count ] ) noexcept {
			return count;
		}

		// the coop chapters of cm_chapters, in order: the course pills.
		const cm_chapter_t* coop_course( std::int32_t course ) noexcept {
			std::int32_t at = 0;
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode != cm_mode_t::coop )
					continue;
				if( at++ == course )
					return &chapter;
			}
			return nullptr;
		}

		std::int32_t map_index( const char* map ) noexcept {
			const cm_map_t* found = map ? find_cm_map( map ) : nullptr;
			return found && found->m_mode == cm_mode_t::coop ? static_cast< std::int32_t >( found - cm_maps ) : -1;
		}

		// an official coop map: a chamber, or one without challenge mode
		// (the calibration course, the hubs, the credits).
		bool coop_map_known( const char* map ) noexcept {
			const transition_map_t* transition = map ? find_transition_map( map ) : nullptr;
			return map_index( map ) >= 0 || ( transition && transition->m_mode == cm_mode_t::coop );
		}

		std::int32_t course_of( const cm_map_t& map ) noexcept {
			std::int32_t at = 0;
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode != cm_mode_t::coop )
					continue;
				if( chapter.m_number == map.m_chapter )
					return at;
				++at;
			}
			return 0;
		}
	}

	void build_view( const lobby_state_t& state, bool campaign, lobby_view_t& view ) {
		view                 = { };
		view.m_role          = static_cast< std::int32_t >( state.m_role );
		view.m_phase         = static_cast< std::int32_t >( state.m_phase );
		view.m_in_session    = state.m_role != lobby_role_t::none;
		view.m_campaign      = state.m_role == lobby_role_t::guest ? campaign_session( state ) : campaign;
		view.m_has_partner   = state.m_partner;
		view.m_partner_ready = state.m_partner && state.m_partner_ready;
		view.m_you_ready     = view.m_in_session && state.m_phase != lobby_phase_t::joining;
		view.m_can_pick      = !view.m_campaign && state.m_role != lobby_role_t::guest &&
		                  state.m_phase != lobby_phase_t::joining && state.m_phase != lobby_phase_t::game;
		view.m_can_start = state.m_role == lobby_role_t::host && state.m_phase == lobby_phase_t::lobby &&
		                   view.m_partner_ready;
		view.m_can_invite = state.m_role == lobby_role_t::host && state.m_phase == lobby_phase_t::lobby &&
		                    state.m_lobby != 0;
		copy_text( view.m_partner, state.m_partner ? state.m_partner_name : "" );
		if( state.m_map[ 0 ] )
			copy_text( view.m_map, demos::map_display_name( state.m_map ) );

		// a campaign session plays a run, not a chamber.
		const char* partner = state.m_partner_name[ 0 ] ? state.m_partner_name : "Your partner";
		const char* what    = view.m_campaign ? "run" : "chamber";
		switch( state.m_phase ) {
		case lobby_phase_t::joining:
			copy_text( view.m_status, "Joining your friend's lobby" );
			break;
		case lobby_phase_t::failed:
			copy_text( view.m_status, state.m_error[ 0 ] ? state.m_error : "The lobby closed" );
			break;
		case lobby_phase_t::game:
			std::snprintf( view.m_status, sizeof( view.m_status ), "Starting the %s", what );
			break;
		case lobby_phase_t::lobby:
			if( state.m_role == lobby_role_t::guest )
				std::snprintf( view.m_status, sizeof( view.m_status ),
				               view.m_campaign ? "Waiting for %s to start the run" : "Waiting for %s to start",
				               partner );
			else if( !state.m_partner )
				std::snprintf( view.m_status, sizeof( view.m_status ),
				               "Invite a friend: the %s starts once they're in and ready", what );
			else if( !view.m_partner_ready )
				std::snprintf( view.m_status, sizeof( view.m_status ), "%s joined: getting ready", partner );
			else
				copy_text( view.m_status, "Both ready: start when you are" );
			break;
		default:
			copy_text( view.m_status, view.m_campaign
			                              ? "Create the lobby for the run, then invite a friend"
			                              : "Pick a chamber and create the lobby, or accept a friend's invite" );
			break;
		}
	}

	void order_friends( const lobby_friend_t* friends, const bool* starred, std::size_t count,
	                    std::int32_t* places ) noexcept {
		std::array< std::size_t, CoopLobbyScreen::friend_capacity > rows{ };
		count = std::min( count, rows.size( ) );
		for( std::size_t row = 0; row < count; ++row )
			rows[ row ] = row;
		std::stable_sort( rows.begin( ), rows.begin( ) + static_cast< std::ptrdiff_t >( count ),
		                  [ & ]( std::size_t left, std::size_t right ) {
			                  if( starred[ left ] != starred[ right ] )
				                  return starred[ left ];
			                  if( !starred[ left ] )
				                  return false;  // the others keep Steam's order
			                  if( friends[ left ].m_in_game != friends[ right ].m_in_game )
				                  return friends[ left ].m_in_game;
			                  return compare_without_case( friends[ left ].m_name, friends[ right ].m_name ) < 0;
		                  } );
		for( std::size_t place = 0; place < count; ++place )
			places[ rows[ place ] ] = static_cast< std::int32_t >( place );
	}

	CoopLobbyScreen::~CoopLobbyScreen( ) {
		remove( );
	}

	bool CoopLobbyScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		load_stars( );
		m_card.set_sources( { sources.m_actions.m_invites, sources.m_actions.m_join, sources.m_actions.m_context } );
		m_course_count = 0;
		for( std::int32_t course = 0; const cm_chapter_t* chapter = coop_course( course ); ++course ) {
			if( m_course_count == course_capacity )
				break;
			course_row_t& row = m_courses[ m_course_count++ ];
			std::snprintf( row.m_label, sizeof( row.m_label ), "%u", static_cast< unsigned >( course + 1 ) );
			row.m_index = course;
		}
		m_course   = 0;
		m_selected = -1;
		m_campaign = false;
		build_chambers( );
		m_avatars.set_source( sources.m_actions.m_avatar, sources.m_actions.m_context );
		const coop_lobby_actions_t& actions = sources.m_actions;
		m_reset.set_actions( { actions.m_command, actions.m_leave_map, actions.m_set_global, actions.m_send_reset,
		                       actions.m_reset_confirmed, actions.m_context, actions.m_progress } );

		// a map loading outside a reset pass starts play: progress moves on.
		if( Events* events = m_sources.m_events ) {
			if( !events->add_listener< mode_changed_event_t >( &on_mode_changed, this ) ||
			    !events->add_listener< map_loaded_event_t >( &on_map_loaded, this ) )
				return false;
		}

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		const auto toggle  = [ & ]( const char* name, bool* value ) { return ui.bind_toggle( m_model, name, value ); };
		lobby_view_t& view = m_view;
		bool          bound =
		    ui.bind_integer( m_model, "role", &view.m_role ) && ui.bind_integer( m_model, "phase", &view.m_phase ) &&
		    text( "status", view.m_status, sizeof( view.m_status ) ) &&
		    text( "partner", view.m_partner, sizeof( view.m_partner ) ) &&
		    text( "lobby_map", view.m_map, sizeof( view.m_map ) ) && toggle( "has_partner", &view.m_has_partner ) &&
		    toggle( "partner_ready", &view.m_partner_ready ) && toggle( "you_ready", &view.m_you_ready ) &&
		    toggle( "in_session", &view.m_in_session ) && toggle( "can_pick", &view.m_can_pick ) &&
		    toggle( "can_start", &view.m_can_start ) && toggle( "can_invite", &view.m_can_invite ) &&
		    toggle( "steam", &m_steam ) && toggle( "campaign", &view.m_campaign ) &&
		    text( "campaign_label", m_campaign_label, sizeof( m_campaign_label ) ) &&
		    text( "reset_status", m_reset_status, sizeof( m_reset_status ) ) && toggle( "can_reset", &m_can_reset ) &&
		    toggle( "confirm_reset", &m_confirm_reset ) && toggle( "resetting", &m_resetting ) &&
		    toggle( "you_reset", &m_you_reset ) && ui.bind_integer( m_model, "partner_reset", &m_partner_reset ) &&
		    ui.bind_integer( m_model, "course", &m_course ) &&
		    text( "course_name", m_course_name, sizeof( m_course_name ) ) &&
		    ui.bind_integer( m_model, "selected", &m_selected ) && ui.bind_integer( m_model, "mode", &m_mode ) &&
		    m_backdrop.bind( ui, m_model ) &&
		    ui.bind_list( m_model, "courses", course_fields, field_count( course_fields ), m_courses.data( ),
		                  sizeof( course_row_t ), &m_course_count ) &&
		    ui.bind_list( m_model, "chambers", chamber_fields, field_count( chamber_fields ), m_chambers.data( ),
		                  sizeof( chamber_row_t ), &m_chamber_count ) &&
		    ui.bind_integer( m_model, "friend_focus", &m_friend_focus ) &&
		    ui.bind_list( m_model, "friends", friend_fields, field_count( friend_fields ), m_friends.data( ),
		                  sizeof( friend_row_t ), &m_friend_count ) &&
		    ui.bind_list( m_model, "invites", invite_fields, field_count( invite_fields ), m_invites.data( ),
		                  sizeof( invite_row_t ), &m_invite_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "course", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t course{ };
			if( argument_number( arguments, count, course ) )
				static_cast< CoopLobbyScreen* >( context )->select_course( course );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< CoopLobbyScreen* >( context )->pick( index );
		} );
		event( "primary", []( void* context, const char* const*, std::size_t ) {
			static_cast< CoopLobbyScreen* >( context )->primary( );
		} );
		event( "leave", []( void* context, const char* const*, std::size_t ) {
			static_cast< CoopLobbyScreen* >( context )->leave( );
		} );
		event( "reset", []( void* context, const char* const*, std::size_t ) {
			static_cast< CoopLobbyScreen* >( context )->reset_progress( );
		} );
		event( "cancel_reset", []( void* context, const char* const*, std::size_t ) {
			static_cast< CoopLobbyScreen* >( context )->cancel_reset( );
		} );
		event( "invite_overlay", []( void* context, const char* const*, std::size_t ) {
			static_cast< CoopLobbyScreen* >( context )->key( ui_key::i );
		} );
		event( "invite", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) && row >= 0 )
				static_cast< CoopLobbyScreen* >( context )->invite( static_cast< std::size_t >( row ) );
		} );
		event( "star", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) && row >= 0 )
				static_cast< CoopLobbyScreen* >( context )->toggle_star( static_cast< std::size_t >( row ) );
		} );
		event( "accept", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) && row >= 0 )
				static_cast< CoopLobbyScreen* >( context )->accept( static_cast< std::size_t >( row ) );
		} );
		event( "refresh", []( void* context, const char* const*, std::size_t ) {
			static_cast< CoopLobbyScreen* >( context )->key( ui_key::r );
		} );
		event( "mode", []( void* context, const char* const* arguments, std::size_t count ) {
			auto&        screen = *static_cast< CoopLobbyScreen* >( context );
			std::int32_t mode{ };
			if( argument_number( arguments, count, mode ) && mode != screen.m_mode )
				screen.switch_mode( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< CoopLobbyScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;
		return bound;
	}

	void CoopLobbyScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_avatars.release( );
		// no invites without the lobby: the card goes.
		m_card.set_sources( { } );
		m_card.refresh( );
		m_friend_count = 0;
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
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) || !lobby )
			return false;
		m_friend_focus = -1;

		// a coop map to play: hosted on it, unless a friend's lobby runs. a
		// map without challenge mode can only be a campaign run.
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( map && map[ 0 ] ) {
			if( !coop_map_known( map ) )
				return false;
			const bool run = campaign || map_index( map ) < 0;
			if( lobby->m_role != lobby_role_t::guest ) {
				if( !actions.m_host ||
				    !actions.m_host( actions.m_context, map, run ? lobby_mode_t::campaign : lobby_mode_t::challenge ) )
					return false;
				m_campaign = run;
				copy_text( m_campaign_map, run ? map : "" );
				copy_text( m_campaign_name, run && campaign ? campaign : "" );
				if( !run )
					select_map( map );
			}
		} else if( lobby->m_role == lobby_role_t::none ) {
			// the menu's own way in: the chambers, as before any run.
			m_campaign = false;
		} else if( lobby->m_role == lobby_role_t::host ) {
			// a session this game may have created without the screen (the
			// host swap): the view follows its mode and chamber.
			if( m_campaign != campaign_session( *lobby ) ) {
				m_campaign = !m_campaign;
				copy_text( m_campaign_map, "" );
				copy_text( m_campaign_name, "" );
			}
			if( !m_campaign && map_index( lobby->m_map ) >= 0 )
				select_map( lobby->m_map );
		}

		refresh_friends( );
		refresh( );
		if( m_open )
			return true;

		m_open = m_sources.m_ui->open( screen_id ) || m_sources.m_ui->showing( screen_id );
		// the map starting closes it, so it watches frames only while open.
		if( m_open && m_sources.m_events )
			m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );

		return m_open;
	}

	void CoopLobbyScreen::close( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		if( m_installed && m_open ) {
			// the rows let go of the pictures before they are freed: the
			// screen is still drawn while it fades out.
			for( std::size_t row = 0; row < m_friend_count; ++row )
				m_friends[ row ].m_avatar[ 0 ] = '\0';
			publish( );
			m_sources.m_ui->close( screen_id );
		}
		m_avatars.release( );
		m_open          = false;
		m_confirm_reset = false;
	}

	// the session moved on: the view follows, and a few moments get a toast.
	void CoopLobbyScreen::changed( ) {
		if( !m_installed )
			return;

		const lobby_state_t* lobby = state( );
		const lobby_state_t  empty{ };
		const lobby_state_t& now = lobby ? *lobby : empty;

		const std::size_t invites_before = m_last_invites;
		refresh( );
		// the invite card on the main menu and the pause menu follows
		// the invites too; in a map the toast says where it is.
		const game_state_t* playing = m_sources.m_state;
		const bool          in_map  = playing && playing->m_map[ 0 ] != '\0';
		m_card.refresh( );
		if( m_enabled.load( std::memory_order_relaxed ) && m_invite_count > invites_before ) {
			char text[ 112 ];
			std::snprintf( text, sizeof( text ),
			               in_map ? "%s invited you to coop: accept it in the pause menu" : "%s invited you to coop",
			               m_invites[ 0 ].m_name );
			notice( text );
		}
		if( now.m_role == lobby_role_t::host && now.m_partner && !m_last_partner ) {
			char text[ 96 ];
			std::snprintf( text, sizeof( text ), "%s joined the lobby",
			               now.m_partner_name[ 0 ] ? now.m_partner_name : "Your partner" );
			notice( text );
		}

		// a friend's session joined from the Steam overlay opens the lobby at
		// the menu, so the stock lobby is never needed.
		const game_state_t* game     = m_sources.m_state;
		const bool          at_menu  = game && game->m_map[ 0 ] == '\0' && !game->m_loading;
		const bool          new_role = now.m_role != m_last_role;
		m_last_role                  = now.m_role;
		m_last_partner               = now.m_partner;
		if( new_role && now.m_role == lobby_role_t::guest && at_menu && !m_open )
			open( );
	}

	void CoopLobbyScreen::refresh( ) {
		const lobby_state_t* lobby = state( );
		build_view( lobby ? *lobby : lobby_state_t{ }, m_campaign, m_view );
		m_steam = m_sources.m_actions.m_friends != nullptr;

		// the run instead of the chambers: the category that opened it, else
		// the run's map (a guest's: the host's).
		m_campaign_label[ 0 ] = '\0';
		if( m_view.m_campaign ) {
			const bool  guest = lobby && lobby->m_role == lobby_role_t::guest;
			const char* name  = guest                  ? m_view.m_map
			                    : m_campaign_name[ 0 ] ? m_campaign_name
			                                           : demos::map_display_name( m_campaign_map );
			if( name[ 0 ] )
				std::snprintf( m_campaign_label, sizeof( m_campaign_label ), "Campaign run: %s", name );
			else
				copy_text( m_campaign_label, "Campaign run" );
		}
		build_reset_status( );

		// a guest follows the host's chamber.
		if( lobby && lobby->m_role == lobby_role_t::guest && lobby->m_map[ 0 ] )
			select_map( lobby->m_map );

		const coop_lobby_actions_t& actions = m_sources.m_actions;
		m_invite_count =
		    actions.m_invites ? actions.m_invites( actions.m_context, m_invite_ids.data( ), invite_capacity ) : 0;
		// newest first.
		std::uint32_t scripts = missing_font_scripts( m_view.m_partner );
		for( std::size_t row = 0; row < m_invite_count; ++row ) {
			const lobby_invite_t& invite = m_invite_ids[ m_invite_count - 1 - row ];
			copy_text( m_invites[ row ].m_name, invite.m_name );
			m_invites[ row ].m_index = static_cast< std::int32_t >( row );
			scripts |= missing_font_scripts( invite.m_name );
		}
		m_last_invites = m_invite_count;
		load_fallback_fonts( scripts );
		publish( );
	}

	void CoopLobbyScreen::refresh_friends( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		m_friend_count =
		    actions.m_friends ? actions.m_friends( actions.m_context, m_friend_ids.data( ), friend_capacity ) : 0;
		std::uint32_t scripts = 0;
		for( std::size_t row = 0; row < m_friend_count; ++row ) {
			copy_text( m_friends[ row ].m_name, m_friend_ids[ row ].m_name );
			copy_text( m_friends[ row ].m_detail, m_friend_ids[ row ].m_in_game ? "In Portal 2" : "Online" );
			m_friends[ row ].m_index   = static_cast< std::int32_t >( row );
			m_friends[ row ].m_in_game = m_friend_ids[ row ].m_in_game;
			scripts |= missing_font_scripts( m_friend_ids[ row ].m_name );
		}
		order( );
		if( m_friend_focus >= static_cast< std::int32_t >( m_friend_count ) )
			m_friend_focus = m_friend_count > 0 ? static_cast< std::int32_t >( m_friend_count ) - 1 : -1;
		// a name in a script the theme's fonts lack gets an OS font first.
		load_fallback_fonts( scripts );

		// Steam is asked for new friends' pictures now; the rest are kept.
		std::array< std::uint64_t, friend_capacity > ids{ };
		for( std::size_t row = 0; row < m_friend_count; ++row )
			ids[ row ] = m_friend_ids[ row ].m_id;
		m_avatars.request( ids.data( ), m_friend_count );
		show_avatars( );
		publish( );
	}

	// the rows' stars and places; rebuilt only when the list or a star changes.
	void CoopLobbyScreen::order( ) {
		std::array< bool, friend_capacity >         starred{ };
		std::array< std::int32_t, friend_capacity > places{ };
		for( std::size_t row = 0; row < m_friend_count; ++row )
			starred[ row ] = is_starred( m_friend_ids[ row ].m_id );
		order_friends( m_friend_ids.data( ), starred.data( ), m_friend_count, places.data( ) );
		for( std::size_t row = 0; row < m_friend_count; ++row ) {
			m_friends[ row ].m_starred = starred[ row ];
			m_friends[ row ].m_place   = places[ row ];
		}
	}

	bool CoopLobbyScreen::is_starred( std::uint64_t id ) const noexcept {
		return std::find( m_stars.begin( ), m_stars.end( ), id ) != m_stars.end( );
	}

	void CoopLobbyScreen::load_stars( ) {
		m_stars.clear( );
		Config* config = m_sources.m_config;
		if( !config )
			return;
		m_star_setting = config->find( starred_setting );
		if( m_star_setting == invalid_setting )
			m_star_setting =
			    config->add( { starred_setting, "client", "Menu", "Starred friends",
			                   "The Steam friends starred in the coop lobby's invite list; they're listed first.",
			                   setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );
		const char* text = m_star_setting != invalid_setting ? config->text( m_star_setting ) : nullptr;
		while( text && *text ) {
			char*               end = nullptr;
			const std::uint64_t id  = std::strtoull( text, &end, 10 );
			if( end == text )
				break;
			if( id != 0 )
				m_stars.push_back( id );
			text = *end == ',' ? end + 1 : end;
		}
	}

	void CoopLobbyScreen::save_stars( ) {
		Config* config = m_sources.m_config;
		if( !config || m_star_setting == invalid_setting )
			return;
		std::string text;
		for( const std::uint64_t id : m_stars ) {
			if( !text.empty( ) )
				text += ',';
			text += std::to_string( id );
		}
		config->set_text( m_star_setting, text.c_str( ) );
	}

	bool CoopLobbyScreen::toggle_star( std::size_t row ) {
		if( row >= m_friend_count )
			return false;

		const std::uint64_t id    = m_friend_ids[ row ].m_id;
		const auto          found = std::find( m_stars.begin( ), m_stars.end( ), id );
		if( found != m_stars.end( ) )
			m_stars.erase( found );
		else
			m_stars.push_back( id );
		save_stars( );

		const bool focused = m_friend_focus >= 0 && m_friend_focus == m_friends[ row ].m_place;
		order( );
		if( focused )
			m_friend_focus = m_friends[ row ].m_place;
		publish( );
		return true;
	}

	void CoopLobbyScreen::move_friend_focus( std::int32_t step ) {
		const auto count = static_cast< std::int32_t >( m_friend_count );
		if( count == 0 )
			return;
		m_friend_focus = std::clamp( m_friend_focus + step, 0, count - 1 );
		publish( );
	}

	void CoopLobbyScreen::show_avatars( ) {
		for( std::size_t row = 0; row < m_friend_count; ++row )
			copy_text( m_friends[ row ].m_avatar, m_avatars.source( m_friend_ids[ row ].m_id ) );
	}

	void CoopLobbyScreen::build_chambers( ) {
		m_chamber_count             = 0;
		m_course_name[ 0 ]          = '\0';
		const cm_chapter_t* chapter = coop_course( m_course );
		if( !chapter )
			return;

		copy_text( m_course_name, chapter->m_name );

		std::size_t number = 0;
		for( std::size_t index = 0; index < cm_map_count && m_chamber_count < chamber_capacity; ++index ) {
			const cm_map_t& map = cm_maps[ index ];
			if( map.m_mode != cm_mode_t::coop || map.m_chapter != chapter->m_number )
				continue;
			chamber_row_t& row = m_chambers[ m_chamber_count++ ];
			copy_text( row.m_name, map.m_name );
			display::format_chamber_number( ++number, row.m_number, sizeof( row.m_number ) );
			row.m_index = static_cast< std::int32_t >( index );
		}
	}

	void CoopLobbyScreen::select_map( const char* map ) {
		const std::int32_t index = map_index( map );
		if( index < 0 || index == m_selected )
			return;

		const std::int32_t course = course_of( cm_maps[ index ] );
		if( course != m_course ) {
			m_course = course;
			build_chambers( );
		}
		m_selected = index;
	}

	bool CoopLobbyScreen::select_course( std::int32_t course ) {
		if( course < 0 || static_cast< std::size_t >( course ) >= m_course_count || !m_view.m_can_pick )
			return false;

		m_course = course;
		build_chambers( );
		publish( );
		return true;
	}

	// a chamber of the list: the host's session moves to it at once.
	bool CoopLobbyScreen::pick( std::int32_t map_index_value ) {
		if( map_index_value < 0 || static_cast< std::size_t >( map_index_value ) >= cm_map_count ||
		    cm_maps[ map_index_value ].m_mode != cm_mode_t::coop )
			return false;
		if( !m_view.m_can_pick ) {
			notice( m_view.m_campaign ? "This lobby is for a campaign run: leave it to play a chamber"
			                          : "The host picks the chamber" );
			return false;
		}

		const coop_lobby_actions_t& actions = m_sources.m_actions;
		const char*                 file    = cm_maps[ map_index_value ].m_file;
		if( m_view.m_in_session &&
		    ( !actions.m_host || !actions.m_host( actions.m_context, file, lobby_mode_t::challenge ) ) ) {
			notice( "The chamber couldn't change" );
			return false;
		}

		select_map( file );
		refresh( );
		return true;
	}

	bool CoopLobbyScreen::primary( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( !m_view.m_in_session || m_view.m_phase == static_cast< std::int32_t >( lobby_phase_t::failed ) ) {
			if( !m_campaign && m_selected < 0 ) {
				notice( "Pick a chamber first" );
				return false;
			}
			const char* map = m_campaign ? m_campaign_map : cm_maps[ m_selected ].m_file;
			if( !actions.m_host || !actions.m_host( actions.m_context, map,
			                                        m_campaign ? lobby_mode_t::campaign : lobby_mode_t::challenge ) ) {
				notice( "The lobby couldn't be created" );
				return false;
			}
			refresh( );
			return true;
		}
		if( m_view.m_role == static_cast< std::int32_t >( lobby_role_t::guest ) ) {
			notice( m_view.m_campaign ? "The host starts the run" : "The host starts the chamber" );
			return false;
		}
		if( !m_view.m_can_start ) {
			notice( m_view.m_has_partner ? "Your partner isn't ready yet"
			                             : "A partner is needed: invite a friend first" );
			return false;
		}
		if( !actions.m_start || !actions.m_start( actions.m_context ) ) {
			notice( m_view.m_campaign ? "The run couldn't start" : "The chamber couldn't start" );
			return false;
		}
		// the run starts anyway (practice needs no reset); the notice says
		// what an online run needs.
		if( m_view.m_campaign && m_can_reset && m_reset.you( ) != reset_mark_t::reset )
			notice( "Started without a progress reset: online coop runs need one first" );
		return true;
	}

	bool CoopLobbyScreen::hosting_map( ) const {
		const game_state_t* game = m_sources.m_state;
		return game && game->m_map[ 0 ] && !game->m_loading && game->m_server_visible &&
		       game->m_coop_role == coop_role_t::host;
	}

	bool CoopLobbyScreen::reset_progress( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( !m_installed || m_reset.active( ) || !actions.m_command || !actions.m_leave_map )
			return false;

		const bool in_map = hosting_map( );
		if( !in_map ) {
			if( !m_view.m_campaign ) {
				notice( "Progress resets before a campaign run: open the lobby from the Fullgame screen" );
				return false;
			}
			if( m_view.m_role == static_cast< std::int32_t >( lobby_role_t::guest ) ) {
				notice( "The host resets progress for both of you" );
				return false;
			}
			if( m_view.m_has_partner && !m_view.m_partner_ready ) {
				notice( "Your partner isn't ready yet" );
				return false;
			}
		}

		// it locks everyone's progress for good: the first press only asks.
		if( !m_confirm_reset ) {
			m_confirm_reset = true;
			publish( );
			return false;
		}
		m_confirm_reset = false;
		publish( );

		// in a coop map this game hosts, its partner there: at once, for both.
		const lobby_state_t* lobby = state( );
		m_reset_local              = false;
		if( in_map ) {
			copy_text( m_reset_partner, lobby && lobby->m_role == lobby_role_t::host ? lobby->m_partner_name : "" );
		} else if( m_view.m_has_partner ) {
			// the partner in the session: the run's first map for both, so
			// the host's server resets them both.
			if( !actions.m_start || !actions.m_start( actions.m_context ) ) {
				notice( "The reset couldn't start: the lobby didn't start the map" );
				return false;
			}
			copy_text( m_reset_partner, lobby ? lobby->m_partner_name : "" );
		} else {
			// alone: a splitscreen game of its own on the run's first map,
			// and the empty lobby goes.
			char command[ 96 ];
			std::snprintf( command, sizeof( command ), "ss_map %s", m_campaign_map );
			if( m_view.m_in_session && actions.m_leave )
				actions.m_leave( actions.m_context );
			if( !m_campaign_map[ 0 ] || !actions.m_command( actions.m_context, command ) ) {
				notice( "The reset couldn't start: the map didn't load" );
				return false;
			}
			m_reset_partner[ 0 ] = '\0';
			m_reset_local        = true;
		}

		m_reset.begin( );
		if( m_sources.m_events )
			m_sources.m_events->add_listener< frame_event_t >( &on_reset_frame, this );
		refresh( );
		return true;
	}

	void CoopLobbyScreen::cancel_reset( ) {
		if( !m_confirm_reset )
			return;

		m_confirm_reset = false;
		publish( );
	}

	void CoopLobbyScreen::reset_by_host( ) {
		m_reset.reset_by_host( );
		refresh( );
	}

	void CoopLobbyScreen::finish_reset( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_reset_frame, this );
		if( m_reset.failure( )[ 0 ] ) {
			notice( m_reset.failure( ) );
			refresh( );
			return;
		}

		notice( m_reset.dialogue_kept( )
		            ? "Coop progress reset, except GLaDOS's dialogue: the client can't clear it on this system yet"
		            : reset_notice( m_reset.partner( ), m_reset_partner[ 0 ] != '\0' ) );

		// back at the menu: the lobby hosts the run again, from the reset
		// progress, and the partner is invited again.
		if( m_campaign && m_campaign_map[ 0 ] ) {
			char map[ 64 ];
			char name[ 64 ];
			copy_text( map, m_campaign_map );
			copy_text( name, m_campaign_name );
			if( open( map, name[ 0 ] ? name : nullptr ) )
				reinvite( );
		}
		refresh( );
	}

	// the partner of the pass, found by name among the friends; only an
	// unambiguous name is invited.
	void CoopLobbyScreen::reinvite( ) {
		if( !m_reset_partner[ 0 ] )
			return;

		std::size_t found = m_friend_count;
		std::size_t count{ };
		for( std::size_t row = 0; row < m_friend_count; ++row ) {
			if( std::strcmp( m_friend_ids[ row ].m_name, m_reset_partner ) == 0 ) {
				found = row;
				++count;
			}
		}

		const coop_lobby_actions_t& actions = m_sources.m_actions;
		char                        text[ 112 ];
		if( count == 1 && m_view.m_can_invite && actions.m_invite &&
		    actions.m_invite( actions.m_context, m_friend_ids[ found ].m_id ) )
			std::snprintf( text, sizeof( text ), "Invited %s again", m_reset_partner );
		else
			std::snprintf( text, sizeof( text ), "Invite %s again: the reset ended the session", m_reset_partner );
		notice( text );
	}

	void CoopLobbyScreen::build_reset_status( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		const bool                  guest   = m_view.m_role == static_cast< std::int32_t >( lobby_role_t::guest );
		m_resetting                         = m_reset.active( );
		m_you_reset                         = m_reset.you( ) == reset_mark_t::reset;
		m_partner_reset                     = static_cast< std::int32_t >( m_reset.partner( ) );
		m_can_reset = m_view.m_campaign && !guest && !m_resetting && actions.m_command && actions.m_leave_map &&
		              m_view.m_phase != static_cast< std::int32_t >( lobby_phase_t::game );
		copy_text( m_reset_status, reset_status_text( m_resetting, m_reset.you( ), m_reset.partner( ), guest ) );
		// the question goes when the step can't act any more (a guest now, a pass running).
		if( !m_can_reset && !hosting_map( ) )
			m_confirm_reset = false;
	}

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
		if( row >= m_friend_count )
			return false;
		if( !m_view.m_can_invite || !actions.m_invite ||
		    !actions.m_invite( actions.m_context, m_friend_ids[ row ].m_id ) ) {
			notice( m_view.m_can_invite ? "The invite couldn't be sent" : "Create the lobby first" );
			return false;
		}

		char text[ 96 ];
		std::snprintf( text, sizeof( text ), "Invited %s", m_friend_ids[ row ].m_name );
		notice( text );
		return true;
	}

	void CoopLobbyScreen::key( std::int32_t key ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		// the friends list has the keys: it shows only while inviting.
		if( m_friend_focus >= 0 && ( !m_view.m_can_invite || m_friend_count == 0 ) )
			m_friend_focus = -1;
		if( m_friend_focus >= 0 ) {
			std::size_t row = 0;
			while( row < m_friend_count && m_friends[ row ].m_place != m_friend_focus )
				++row;
			switch( key ) {
			case ui_key::up:
			case ui_key::down:
				move_friend_focus( key == ui_key::up ? -1 : 1 );
				return;
			case ui_key::enter:
			case ui_key::numpad_enter:
				invite( row );
				return;
			case ui_key::s:
				toggle_star( row );
				return;
			case ui_key::f:
			case ui_key::escape:
				m_friend_focus = -1;
				publish( );
				return;
			default:
				break;
			}
		}

		switch( key ) {
		case ui_key::f:
			if( m_view.m_can_invite && m_friend_count > 0 ) {
				m_friend_focus = 0;
				publish( );
			}
			break;
		case ui_key::up:
		case ui_key::down: {
			// the next chamber of the course, from the selected one; a
			// campaign run has none to pick.
			if( m_view.m_campaign )
				break;
			std::size_t row = 0;
			while( row < m_chamber_count && m_chambers[ row ].m_index != m_selected )
				++row;
			const std::int32_t step = key == ui_key::up ? -1 : 1;
			const std::int32_t next = row == m_chamber_count ? 0 : static_cast< std::int32_t >( row ) + step;
			if( next >= 0 && static_cast< std::size_t >( next ) < m_chamber_count )
				pick( m_chambers[ static_cast< std::size_t >( next ) ].m_index );
			break;
		}
		case ui_key::left:
			select_course( m_course - 1 );
			break;
		case ui_key::right:
			select_course( m_course + 1 );
			break;
		case ui_key::enter:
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
			if( !m_view.m_can_invite || !actions.m_invite_overlay || !actions.m_invite_overlay( actions.m_context ) )
				notice( m_view.m_can_invite ? "The Steam overlay is off: invite from the friends list"
				                            : "Create the lobby first" );
			break;
		case ui_key::r:
			refresh_friends( );
			break;
		case ui_key::tab:
			switch_mode( );
			break;
		default:
			break;
		}
	}

	// a guest plays in the host's mode, so only the host or a player
	// without a lobby switches it.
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
		// every change publishes, so the picture follows the selection.
		m_backdrop.select( m_view.m_campaign ? nullptr : m_selected >= 0 ? cm_maps[ m_selected ].m_file : nullptr );
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void CoopLobbyScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	void CoopLobbyScreen::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* screen   = static_cast< CoopLobbyScreen* >( context );
		screen->m_mode = event.m_mode == run_mode_t::run ? 0 : 1;
		screen->publish( );
	}

	// only while open: a map running (the session started it) or the row
	// going off closes it.
	void CoopLobbyScreen::on_frame( void* context, const frame_event_t& event ) {
		auto*      screen  = static_cast< CoopLobbyScreen* >( context );
		const bool playing = event.m_state && ( event.m_state->m_map[ 0 ] != '\0' || event.m_state->m_loading );
		if( !screen->m_enabled.load( std::memory_order_relaxed ) || playing ) {
			screen->close( );
			return;
		}

		const bool arrived = screen->m_avatars.tick( event.m_frame_time );
		if( arrived )
			screen->show_avatars( );
		if( screen->m_backdrop.tick( event.m_frame_time ) || arrived )
			screen->publish( );
	}

	void CoopLobbyScreen::on_map_loaded( void* context, const map_loaded_event_t& ) {
		auto* screen             = static_cast< CoopLobbyScreen* >( context );
		screen->m_left_by_choice = false;
		if( screen->m_reset.active( ) )
			return;

		screen->m_reset.clear( );
		screen->build_reset_status( );
	}

	// only while a reset pass runs.
	void CoopLobbyScreen::on_reset_frame( void* context, const frame_event_t& event ) {
		auto*                       screen  = static_cast< CoopLobbyScreen* >( context );
		const coop_lobby_actions_t& actions = screen->m_sources.m_actions;
		const game_state_t*         game    = event.m_state;

		reset_frame_t frame{ };
		frame.m_host_in_map     = screen->hosting_map( );
		frame.m_partner_present = game && game->m_partner.m_known;
		frame.m_at_menu         = game && game->m_map[ 0 ] == '\0' && !game->m_loading;
		frame.m_partner         = actions.m_partner ? actions.m_partner( actions.m_context ) : coop_partner_t::unknown;
		frame.m_frame_time      = event.m_frame_time;
		// a splitscreen game of its own: the second player isn't the partner.
		if( screen->m_reset_local ) {
			frame.m_partner_present = true;
			frame.m_partner         = coop_partner_t::none;
		}

		const reset_phase_t before = screen->m_reset.phase( );
		if( screen->m_reset.frame( frame ) )
			screen->finish_reset( );
		else if( screen->m_reset.phase( ) != before )
			screen->refresh( );
	}

	bool CoopLobbyScreen::disconnected( disconnect_reason_t reason, const lobby_state_t& before, bool swap_running ) {
		const bool chose = m_left_by_choice;
		m_left_by_choice = false;
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;
		if( route_after_disconnect( { reason, before.m_role, chose, swap_running } ) != after_disconnect_t::lobby )
			return false;
		if( !m_sources.m_events ) {
			copy_text( m_return_outcome, "the main menu: no frame events to wait for the menu with" );
			return false;
		}

		m_return            = { };
		m_return.m_reason   = reason;
		m_return.m_role     = before.m_role;
		m_return.m_campaign = campaign_session( before );
		// a campaign run this lobby hosted goes back to the run's first map.
		copy_text( m_return.m_map,
		           m_return.m_campaign && m_campaign && m_campaign_map[ 0 ] ? m_campaign_map : before.m_map );
		copy_text( m_return.m_partner, before.m_partner_name );
		if( !m_sources.m_events->add_listener< frame_event_t >( &on_return_frame, this ) ) {
			copy_text( m_return_outcome, "the main menu: no room for a frame listener" );
			return false;
		}
		m_return.m_pending = true;
		return true;
	}

	// only while on the way back.
	void CoopLobbyScreen::on_return_frame( void* context, const frame_event_t& event ) {
		auto* screen = static_cast< CoopLobbyScreen* >( context );
		screen->step_return( event.m_state, event.m_frame_time );
	}

	// the map ends first; at the menu the main menu opens at its first frame,
	// and the lobby at the next, over it. a session the game kept from the
	// map is left first, so the lobby starts clean: a host hosts again on
	// the same map and mode, a guest sees the lobby without a session.
	bool CoopLobbyScreen::step_return( const game_state_t* game, float frame_time ) {
		if( !m_return.m_pending )
			return true;
		if( !m_enabled.load( std::memory_order_relaxed ) ) {
			end_return( "the main menu: the coop lobby is off" );
			return true;
		}
		m_return.m_elapsed += frame_time;
		if( m_return.m_elapsed >= return_seconds ) {
			end_return( "the main menu: the lobby didn't come back in time" );
			notice( "The coop lobby couldn't open again: invite your partner from the menu" );
			return true;
		}
		if( game && game->m_loading ) {
			end_return( "the main menu: a map loaded instead" );
			return true;
		}
		const bool at_menu = game && game->m_map[ 0 ] == '\0';
		if( !at_menu || ++m_return.m_menu_frames < 2 )
			return false;

		const lobby_state_t* lobby = state( );
		if( !lobby ) {
			end_return( "the main menu: the lobby lost the game's match session" );
			return true;
		}
		const bool host = m_return.m_role == lobby_role_t::host;
		if( lobby->m_role != lobby_role_t::none &&
		    !( host && lobby->m_role == lobby_role_t::host && lobby->m_phase == lobby_phase_t::lobby ) ) {
			// the session of the map: left once, then the menu's own.
			const coop_lobby_actions_t& actions = m_sources.m_actions;
			if( !m_return.m_left && actions.m_leave )
				actions.m_leave( actions.m_context );
			m_return.m_left = true;
			return false;
		}

		char map[ 64 ];
		char name[ 64 ];
		copy_text( map, m_return.m_map );
		copy_text( name, m_campaign_name );
		const bool hosts  = host && lobby->m_role == lobby_role_t::none && map[ 0 ];
		const bool opened = hosts ? open( map, m_return.m_campaign ? name : nullptr ) : open( );
		if( !opened ) {
			end_return( "the main menu: the lobby couldn't open" );
			notice( "The coop lobby couldn't open again: invite your partner from the menu" );
			return true;
		}

		char        text[ 112 ];
		const char* partner = m_return.m_partner[ 0 ] ? m_return.m_partner : host ? "Your partner" : "the host";
		if( m_return.m_reason == disconnect_reason_t::partner_left )
			std::snprintf( text, sizeof( text ), "%s left: invite someone to play again", partner );
		else
			std::snprintf( text, sizeof( text ),
			               host ? "Lost the connection to %s: invite someone to play again"
			                    : "Lost the connection to %s",
			               partner );
		notice( text );
		end_return( hosts  ? "the coop lobby, hosting again"
		            : host ? "the coop lobby, still hosting"
		                   : "the coop lobby" );
		return true;
	}

	void CoopLobbyScreen::end_return( const char* outcome ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_return_frame, this );
		m_return.m_pending = false;
		copy_text( m_return_outcome, outcome );
	}

	void CoopLobbyScreen::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		char        line[ 224 ];
		const char* last = m_return_outcome[ 0 ] ? m_return_outcome : "none yet";
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			std::snprintf(
			    line, sizeof( line ),
			    "[p2sr]   coop lobby return: off: the coop lobby is off, so a partner leaving goes to the main menu" );
		else if( !state( ) )
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   coop lobby return: off: the game's match events weren't reached, so a partner "
			               "leaving goes to the main menu" );
		else
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   coop lobby return: on (a partner leaving or a lost connection opens the coop "
			               "lobby)%s; last: %s",
			               m_return.m_pending ? ", on the way back" : "", last );
		print( context, line );
	}

}
