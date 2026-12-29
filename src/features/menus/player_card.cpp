#include "player_card.h"

#include "callback.h"
#include "clock.h"
#include "find_or_add.h"
#include "text.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdio>

namespace p2sr::menu {
	namespace {
		const ui_field_t board_fields[]{
		    { "name", ui_value_t::text, offsetof( card_board_t, m_name ), sizeof( card_board_t::m_name ) },
		    { "points", ui_value_t::text, offsetof( card_board_t, m_points ), sizeof( card_board_t::m_points ) },
		    { "colour", ui_value_t::text, offsetof( card_board_t, m_colour ), sizeof( card_board_t::m_colour ) },
		    { "rank", ui_value_t::text, offsetof( card_board_t, m_rank ), sizeof( card_board_t::m_rank ) },
		};

		const ui_field_t run_fields[]{
		    { "index", ui_value_t::integer, offsetof( card_run_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( card_run_t, m_name ), sizeof( card_run_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( card_run_t, m_time ), sizeof( card_run_t::m_time ) },
		    { "rank", ui_value_t::text, offsetof( card_run_t, m_rank ), sizeof( card_run_t::m_rank ) },
		};

		constexpr const char* add_name{ "Add speedrun.com name" };
		constexpr const char* change_name{ "Change name" };
	}

	PlayerCard::PlayerCard( ) : SelfAdding{ "player_card", stage_t::menus } {
	}

	PlayerCard::~PlayerCard( ) {
		remove( );
	}

	bool PlayerCard::install( const player_card_sources_t& sources ) {
		remove( );
		m_sources = sources;
		m_avatars.set_source( sources.m_avatar, sources.m_context );

		if( sources.m_config )
			m_name_setting = find_or_add( *sources.m_config,
			                              { speedrun::name_setting, "client", "Leaderboards", name_label,
			                                "Shows your full game times and places on the main menu, "
			                                "and marks your runs on the speedrun.com boards.",
			                                setting_type_t::text, 0.0, 0.0, 0.0, "" } );

		if( sources.m_events )
			sources.m_events->add_listener< frame_event_t >( member_callback< &PlayerCard::frame >, this );

		return !sources.m_ui || bind( );
	}

	void PlayerCard::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );

		m_model       = invalid_model;
		m_avatar[ 0 ] = '\0';
		m_avatars.release( );
		m_speedrun.remove( );

		m_request = speedrun::invalid_request;
		m_asked_name.clear( );
		m_typed_name.clear( );
		m_asked_at = 0;
		m_view     = { };
		m_found    = false;
		m_known    = false;
		m_waiting  = false;
		m_sources  = { };
	}

	bool PlayerCard::bind( ) {
		m_model = m_sources.m_ui->create_model( "player" );
		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ *m_sources.m_ui, m_model, this };

		// who.
		bind.value( "player_name", m_view.m_name );
		bind.value( "player_avatar", m_avatar );
		bind.value( "player_role", m_view.m_role );
		bind.value( "player_role_colour", m_view.m_role_colour );
		bind.event< &PlayerCard::open_profile >( "profile" );

		// challenge mode.
		bind.value( "standing_known", m_known );
		bind.value( "standing_waiting", m_waiting );
		bind.value( "overall_rank", m_view.m_overall.m_rank );
		bind.value( "overall_points", m_view.m_overall.m_points );
		bind.value( "overall_colour", m_view.m_overall.m_colour );
		bind.list( "standing_boards", board_fields, m_view.m_boards.data( ), m_view.m_board_count );
		bind.value( "world_records", m_view.m_world_records );
		bind.value( "top_ten", m_view.m_top_ten );
		bind.value( "maps_ranked", m_view.m_maps );
		bind.event< &PlayerCard::open_browser >( "challenge_mode" );

		// fullgame.
		bind.list( "fullgame_runs", run_fields, m_view.m_runs.data( ), m_view.m_run_count );
		bind.value( "fullgame_noted", m_noted );
		bind.value( "fullgame_note", m_runs_note );
		bind.value( "fullgame_buttoned", m_buttoned );
		bind.value( "fullgame_button", m_button );
		bind.event< &PlayerCard::open_run >( "fullgame_run" );
		bind.event< &PlayerCard::open_name >( "speedrun_name" );

		return bind.m_bound;
	}

	// behind a running map nothing shows it.
	void PlayerCard::frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;
		if( state.m_map[ 0 ] && !state.m_paused )
			return;

		if( m_sources.m_board_revision && m_sources.m_board_revision( m_sources.m_context ) != m_board_revision )
			refresh( unix_time( ) );

		if( tick( event.m_frame_time ) )
			publish( );
	}

	void PlayerCard::publish( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void PlayerCard::refresh( std::int64_t now ) {
		m_now            = now;
		m_board_revision = m_sources.m_board_revision ? m_sources.m_board_revision( m_sources.m_context ) : 0;

		// the boards' half.
		const leaderboard::standing_t* standing = m_sources.m_standing ? m_sources.m_standing( m_sources.m_context )
		                                                               : nullptr;
		fill_standing( standing, m_view );
		m_known   = standing != nullptr;
		m_waiting = !m_known && m_sources.m_standing_pending && m_sources.m_standing_pending( m_sources.m_context );

		// the player's picture comes with a later frame.
		if( const std::uint64_t steam_id = m_sources.m_steam_id ? m_sources.m_steam_id( m_sources.m_context ) : 0 ) {
			m_avatars.request( &steam_id, 1 );
			copy_text( m_avatar, m_avatars.source( steam_id ) );
		}

		// their runs, once per speedrun.com's own cache time.
		const bool fresh = m_asked_at != 0 && now - m_asked_at < speedrun::Boards::ttl;
		if( !fresh || m_asked_name != speedrun_name( ) )
			ask_runs( );

		publish( );
	}

	bool PlayerCard::tick( float seconds ) {
		bool changed = false;

		m_avatars.tick( seconds );
		if( m_avatars.take_arrivals( ) ) {
			const std::uint64_t steam_id = m_sources.m_steam_id( m_sources.m_context );
			copy_text( m_avatar, m_avatars.source( steam_id ) );
			changed = true;
		}

		// a new name, typed in Settings over the menu: every letter starts the wait again.
		if( m_typed_name != speedrun_name( ) ) {
			m_typed_name = speedrun_name( );
			m_name_age   = 0.0f;
		}

		m_name_age += seconds;
		if( m_typed_name != m_asked_name && m_name_age >= settle_seconds ) {
			ask_runs( );
			changed = true;
		}

		// an answer.
		speedrun::result_t result;
		while( m_request != speedrun::invalid_request && m_speedrun.take_result( result ) ) {
			if( result.m_id != m_request )
				continue;

			take_runs( result );
			changed = true;
		}

		return changed;
	}

	// -- speedrun.com --

	const char* PlayerCard::speedrun_name( ) const {
		const Config* config = m_sources.m_config;

		return config && m_name_setting != invalid_setting ? config->text( m_name_setting ) : "";
	}

	void PlayerCard::say( const char* note, const char* button ) {
		m_noted    = true;
		m_buttoned = button != nullptr;
		copy_text( m_runs_note, note );

		if( button )
			copy_text( m_button, button );
	}

	void PlayerCard::say_nothing( ) {
		m_noted    = false;
		m_buttoned = false;
	}

	void PlayerCard::ask_runs( ) {
		// another player's runs go at once.
		const std::string name = speedrun_name( );
		if( name != m_asked_name ) {
			m_view.m_run_count = 0;
			m_found            = false;
		}

		m_asked_name = name;
		m_asked_at   = m_now;
		m_request    = speedrun::invalid_request;

		if( name.empty( ) ) {
			say( "Add your speedrun.com name to see your full game times and places here.", add_name );
			return;
		}

		// the worker starts with the first name.
		if( !m_speedrun.installed( ) && m_sources.m_user_data ) {
			if( m_sources.m_transport )
				m_speedrun.set_transport( m_sources.m_transport, m_sources.m_context );

			m_speedrun.install( m_sources.m_user_data );
		}

		m_request = m_speedrun.personal_bests( name.c_str( ) );

		if( m_request == speedrun::invalid_request )
			say( "That isn't a speedrun.com name.", change_name );
		else if( m_view.m_run_count == 0 )
			say( "Loading your runs\xE2\x80\xA6" );
	}

	void PlayerCard::take_runs( const speedrun::result_t& result ) {
		m_request = speedrun::invalid_request;

		switch( result.m_status ) {
		case speedrun::status_t::ok:
		case speedrun::status_t::stale:
			fill_runs( result.m_bests, m_view );
			m_found = true;

			if( result.m_bests.empty( ) )
				say( "No full game runs on speedrun.com yet." );
			else
				say_nothing( );

			break;
		case speedrun::status_t::not_found: {
			m_found = false;

			char note[ sizeof( m_runs_note ) ];
			std::snprintf( note, sizeof( note ), "speedrun.com has no player called %s.", m_asked_name.c_str( ) );
			say( note, change_name );
			break;
		}
		default:
			// what is shown stays; the menu asks again the next time it opens.
			m_asked_at = 0;

			if( m_view.m_run_count == 0 )
				say( "speedrun.com couldn't be reached." );

			break;
		}
	}

	// -- clicks --

	bool PlayerCard::open_profile( ) {
		return m_sources.m_open_profile && m_sources.m_open_profile( m_sources.m_context );
	}

	bool PlayerCard::open_browser( ) {
		return m_sources.m_open_browser && m_sources.m_open_browser( m_sources.m_context );
	}

	bool PlayerCard::open_run( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_view.m_run_count || !m_sources.m_open_category )
			return false;

		return m_sources.m_open_category( m_sources.m_context, m_view.m_runs[ index ].m_category );
	}

	bool PlayerCard::open_name( ) {
		return m_sources.m_open_setting && m_sources.m_open_setting( m_sources.m_context, name_label );
	}
}
