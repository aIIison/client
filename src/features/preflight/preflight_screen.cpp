#include "preflight_screen.h"

#include "screen_input.h"

#include <cstddef>
#include <cstdio>

namespace p2sr::preflight {
	namespace {
		const ui_field_t line_fields[]{
		    { "index", ui_value_t::integer, offsetof( line_t, m_index ), 0 },
		    { "title", ui_value_t::text, offsetof( line_t, m_title ), sizeof( line_t::m_title ) },
		    { "note", ui_value_t::text, offsetof( line_t, m_note ), sizeof( line_t::m_note ) },
		    { "button", ui_value_t::text, offsetof( line_t, m_button ), sizeof( line_t::m_button ) },
		    { "when", ui_value_t::text, offsetof( line_t, m_when ), sizeof( line_t::m_when ) },
		    { "can_fix", ui_value_t::toggle, offsetof( line_t, m_can_fix ), 0 },
		};
		constexpr std::size_t line_field_count = sizeof( line_fields ) / sizeof( line_fields[ 0 ] );
	}

	PreflightScreen::~PreflightScreen( ) {
		remove( );
	}

	bool PreflightScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		Ui& ui    = *m_sources.m_ui;
		m_model   = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = m_badge.bind( ui, m_model ) && ui.bind_toggle( m_model, "clear", &m_clear ) && ui.bind_integer( m_model, "focus", &m_focus ) &&
		             ui.bind_list( m_model, "counting", line_fields, line_field_count, m_counting.data( ), sizeof( line_t ), &m_counting_count ) &&
		             ui.bind_list( m_model, "unverified", line_fields, line_field_count, m_unverified.data( ), sizeof( line_t ), &m_unverified_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "fix", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< PreflightScreen* >( context )->fix( index );
		} );
		event( "focus", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< PreflightScreen* >( context );
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) && index >= 0 && static_cast< std::size_t >( index ) < screen->m_count && screen->m_lines[ index ].m_can_fix &&
			    index != screen->m_focus ) {
				screen->m_focus = index;
				screen->publish( );
			}
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< PreflightScreen* >( context )->close( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< PreflightScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
	}

	void PreflightScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_sources   = { };
	}

	bool PreflightScreen::open( ) {
		if( !m_installed )
			return false;

		read( );
		m_focus = -1;
		move_focus( 1 );
		publish( );
		if( m_open )
			return true;

		const game_state_t* state = m_sources.m_state;
		m_in_map                  = state && state->m_map[ 0 ] != '\0' && !state->m_loading;
		m_open                    = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );

		return m_open;
	}

	void PreflightScreen::close( ) {
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open = false;
	}

	void PreflightScreen::refresh( ) {
		if( !m_open )
			return;

		read( );
		publish( );
	}

	bool PreflightScreen::fix( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_count || !m_lines[ index ].m_can_fix )
			return false;

		const line_t&              line    = m_lines[ index ];
		const preflight_actions_t& actions = m_sources.m_actions;
		const feature_t            feature = line.m_feature >= 0 ? static_cast< feature_t >( line.m_feature ) : feature_t::count;
		const bool                 fixed   = actions.m_fix && actions.m_fix( actions.m_context, static_cast< fix_t >( line.m_fix ), feature );
		if( !fixed && m_sources.m_ui )
			m_sources.m_ui->toast( "That couldn't be fixed from here", toast_t::warning );

		// the fix may clear its line at once, or only once the game answers
		// (the badge's next refresh); the focus stays on the same place.
		const std::int32_t focus = m_focus;
		read( );
		m_focus = -1;
		for( std::size_t at = 0; at < m_count && m_focus < 0; ++at ) {
			if( m_lines[ at ].m_can_fix && m_lines[ at ].m_index >= focus )
				m_focus = m_lines[ at ].m_index;
		}
		if( m_focus < 0 )
			move_focus( 1 );
		publish( );

		return fixed;
	}

	void PreflightScreen::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::up:
			move_focus( -1 );
			publish( );
			break;
		case ui_key::down:
			move_focus( 1 );
			publish( );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			fix( m_focus );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	void PreflightScreen::print( print_fn_t print, void* context ) {
		read( );
		if( m_open )
			publish( );
		if( !print )
			return;

		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "[p2sr] pre-run check: %s, %s", m_badge.m_text, m_open ? "open" : "closed" );
		print( context, text );
		if( !m_count )
			print( context, "[p2sr]   nothing to fix: the setup is legal" );
		for( std::size_t index = 0; index < m_count; ++index ) {
			const line_t& line = m_lines[ index ];
			std::snprintf( text, sizeof( text ), "[p2sr]   %s (%s): %s", line.m_title, line.m_counts ? "doesn't count" : "not verified", line.m_can_fix ? line.m_button : line.m_when );
			print( context, text );
		}
	}

	void PreflightScreen::read( ) {
		setup_t                    setup{ };
		const preflight_actions_t& actions = m_sources.m_actions;
		if( actions.m_read )
			actions.m_read( actions.m_context, setup );

		m_count            = build_lines( setup, m_lines.data( ), m_lines.size( ) );
		m_counting_count   = 0;
		m_unverified_count = 0;
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( m_lines[ index ].m_counts )
				m_counting[ m_counting_count++ ] = m_lines[ index ];
			else
				m_unverified[ m_unverified_count++ ] = m_lines[ index ];
		}
		m_clear = m_count == 0;
		m_badge.set( setup.m_badge.m_text ? setup.m_badge.m_text : "", setup.m_badge.m_level == run_mode::badge_level_t::legal );
	}

	void PreflightScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// to the next line with a fix in that direction; it stays where it is at
	// the end. from none, down goes to the first.
	void PreflightScreen::move_focus( std::int32_t step ) {
		const auto count = static_cast< std::int32_t >( m_count );
		for( std::int32_t at = m_focus + step; at >= 0 && at < count; at += step ) {
			if( m_lines[ at ].m_can_fix ) {
				m_focus = at;
				return;
			}
		}
		if( m_focus >= count || ( m_focus >= 0 && !m_lines[ m_focus ].m_can_fix ) )
			m_focus = -1;
	}

	// only while open: a map starting from the menus (the run begins) or
	// ending under the pause menu, or the game resuming, closes it.
	void PreflightScreen::on_frame( void* context, const frame_event_t& event ) {
		auto*                      screen  = static_cast< PreflightScreen* >( context );
		const preflight_actions_t& actions = screen->m_sources.m_actions;
		const bool                 in_map  = event.m_state && map_started( event );
		const bool                 paused  = !actions.m_paused || actions.m_paused( actions.m_context );
		if( in_map != screen->m_in_map || ( in_map && !paused ) )
			screen->close( );
	}
}
