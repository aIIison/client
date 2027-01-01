#include "kept_options.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "settings/held_values.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

namespace p2sr::game_options {
	KeptOptions::KeptOptions( ) : SelfAdding{ "kept_options", stage_t::settings } {
	}

	void KeptOptions::install( ) {
		for( std::size_t index = 0; index < kept_option_count; ++index ) {
			const remembered_cvar_t& option = *kept_options[ index ].m_option;

			if( !m_options[ index ].install( config( ), option ) )
				fail( std::string{ option.m_cvar } + " won't be kept across restarts: its setting couldn't be added" );
		}

		// they can have values by place too.
		if( !config( ).add_listener( member_callback< &KeptOptions::place_option >, this ) )
			fail( "the FPS cap and the others won't change by place: no room for their listener" );

		listen< &KeptOptions::on_level_start >( );
	}

	// the last session's come back. the game's config has run by then, and runs again once Steam has answered.
	void KeptOptions::first_frame( ) {
		restore( false );
	}

	// it may have reset them.
	void KeptOptions::on_level_start( const level_start_event_t& ) {
		remember( );
		restore( true );
	}

	void KeptOptions::remove( ) {
		config( ).remove_listener( member_callback< &KeptOptions::place_option >, this );

		for( RememberedCvar& option : m_options )
			option.remove( );
	}

	// kept_option_count for none.
	std::size_t KeptOptions::kept_option_of( setting_id_t setting ) const noexcept {
		if( setting == invalid_setting )
			return kept_option_count;

		std::size_t index{ };

		while( index < kept_option_count && m_options[ index ].setting( ) != setting )
			++index;

		return index;
	}

	// an option held through loads (hold_fov, hold_viewmodel_fov) is kept only while its hold is
	// active: without it, the next load resets the cvar anyway.
	bool KeptOptions::keeps( const kept_option_t& option ) const {
		return !option.m_hold || client( ).feature_active( row_named( option.m_hold ) );
	}

	bool KeptOptions::held( const RememberedCvar& option ) const {
		return option.cvar( ) && get< settings::HeldValues >( ).holds( settings::held_kind_t::option, option.cvar( ) );
	}

	void KeptOptions::remember( ) {
		for( std::size_t index = 0; index < kept_option_count; ++index ) {
			RememberedCvar& option = m_options[ index ];

			// only its row changes an option the client owns.
			if( option.owned( ) || !keeps( kept_options[ index ] ) || !option.cvar( ) )
				continue;

			// a custom action's value isn't the player's.
			if( held( option ) )
				continue;

			// a value out of its range, such as fps_max 0 while load_uncap lifts it, isn't kept.
			float value{ };

			if( client( ).variable_value( option.cvar( ), value ) )
				option.remember( value );
		}
	}

	// the game started at its defaults, so the last session's values come back.
	void KeptOptions::restore( bool owned_only ) {
		for( std::size_t index = 0; index < kept_option_count; ++index ) {
			RememberedCvar& option = m_options[ index ];

			if( owned_only && !option.owned( ) )
				continue;

			if( !keeps( kept_options[ index ] ) || held( option ) )
				continue;

			// is there a value to set?
			char command[ 48 ]{ };

			if( !option.restore_command( command, sizeof( command ) ) )
				continue;

			if( option.owned( ) )
				game( ).keep_from_detail_levels( option.cvar( ) );

			game( ).run_command( command );
		}
	}

	void KeptOptions::option_changed( const char* variable, float value ) {
		// a custom action sets it for a while.
		if( get< settings::HeldValues >( ).setting( ) )
			return;

		for( std::size_t index = 0; index < kept_option_count; ++index ) {
			RememberedCvar& option = m_options[ index ];

			if( !keeps( kept_options[ index ] ) || !option.cvar( ) || !variable )
				continue;

			if( std::strcmp( option.cvar( ), variable ) != 0 )
				continue;

			option.remember( value );

			if( option.owned( ) )
				game( ).keep_from_detail_levels( option.cvar( ) );
		}
	}

	// -- their values by place --

	void KeptOptions::place_option( setting_id_t setting ) {
		// is it a kept option's?
		const std::size_t index = kept_option_of( setting );

		if( index == kept_option_count )
			return;

		// the player's own change needs nothing: the page's row set the option already.
		const bool was_placed = m_placed_options[ index ];
		const bool placed     = config( ).overridden( setting );

		if( !placed && !was_placed )
			return;

		// a place's value takes over from the player's, which has to come back later.
		if( placed && !was_placed )
			keep_players_value( index );

		// send the option once a load is over: the place's value, or the player's again.
		m_placed_options[ index ] = placed;
		m_placed_pending[ index ] = true;
		m_placed_frames           = 0;
		m_placed_waited           = 0;

		events( ).add_listener< frame_event_t >( member_callback< &KeptOptions::send_placed_options >, this );
	}

	// nothing is kept yet at a first start: the option's value now is the player's.
	void KeptOptions::keep_players_value( std::size_t index ) {
		const remembered_cvar_t& option  = *kept_options[ index ].m_option;
		const setting_id_t       setting = m_options[ index ].setting( );

		if( config( ).saved( setting ) != option.m_none )
			return;

		// does the game know it, and is it in the option's range?
		float live{ };

		if( !client( ).variable_value( option.m_cvar, live ) )
			return;

		if( live >= option.m_minimum && live <= option.m_maximum )
			config( ).set_decimal( setting, live );
	}

	void KeptOptions::send_placed_options( const frame_event_t& event ) {
		// load_uncap holds fps_max at 0 for a load, and its command would run after one queued here.
		// a player's own 0 waits only so long.
		float      cap    = 0.0f;
		const bool capped = !client( ).variable_value( "fps_max", cap ) || cap != 0.0f;
		const bool lifted = !capped && ++m_placed_waited < placed_wait_frames;

		if( event.m_state->m_loading || lifted ) {
			m_placed_frames = 0;
			return;
		}

		// a few frames more, until the load has settled.
		if( ++m_placed_frames < placed_settle_frames )
			return;

		// a demo says where their commands come from.
		const CommandWatch::SourceScope from{ game( ).command_watch( ), { command_origin_t::place } };

		m_placed_waited = 0;
		events( ).remove_listener< frame_event_t >( member_callback< &KeptOptions::send_placed_options >, this );

		// send the ones that changed.
		for( std::size_t index = 0; index < kept_option_count; ++index ) {
			const bool pending = std::exchange( m_placed_pending[ index ], false );
			char       command[ 48 ]{ };

			if( pending && m_options[ index ].restore_command( command, sizeof( command ) ) )
				client( ).run_command( command );
		}
	}
}
