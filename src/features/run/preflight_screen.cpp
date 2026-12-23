#include "preflight_screen.h"

#include "callback.h"
#include "screen_input.h"
#include "text.h"

#include <cstddef>
#include <cstdio>

// the pre-run check on screen: its lines and fixes, and the start it holds.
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
	}

	PreflightScreen::~PreflightScreen( ) {
		remove( );
	}

	bool PreflightScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;

		// the screen's own model.
		Ui& ui = *m_sources.m_ui;

		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		// what it shows.
		model_binder_t bind{ ui, m_model, this };
		bind.also( m_badge.bind( ui, m_model ) );
		bind.value( "clear", m_clear );
		bind.value( "focus", m_focus );
		bind.value( "gate", m_gate );
		bind.value( "play_focused", m_play_focused );
		bind.value( "play_stop", m_play_stop );
		bind.list( "counting", line_fields, m_counting.data( ), m_counting_count );
		bind.list( "unverified", line_fields, m_unverified.data( ), m_unverified_count );

		// what its buttons and keys do.
		bind.event< &PreflightScreen::fix >( "fix" );
		bind.event< &PreflightScreen::focus_line >( "focus" );
		bind.event< &PreflightScreen::close >( "close" );
		bind.event< &PreflightScreen::play >( "play" );
		bind.event< &PreflightScreen::key >( "key" );

		m_installed = bind.m_bound && ui.add_screen( screen_id, document );
		return m_installed;
	}

	void PreflightScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_model       = invalid_model;
		m_open        = false;
		m_installed   = false;
		m_paused_game = false;
		m_held        = { };
		m_gate        = false;
		m_sources     = { };
	}

	bool PreflightScreen::open( ) {
		if( !m_installed )
			return false;

		// the lines as they are now, the first fix focused.
		read( );
		m_focus = -1;
		move_focus( 1 );
		publish( );

		if( m_open )
			return true;

		// what closes it again: another map, or the game going on.
		const preflight_actions_t& actions = m_sources.m_actions;
		m_in_map                           = map_running( );
		m_pause_seen                       = !actions.m_paused || actions.m_paused( actions.m_context );
		m_open                             = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id,
		                                                  member_callback< &PreflightScreen::on_frame >, this );

		return m_open;
	}

	void PreflightScreen::close( ) {
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id,
		             member_callback< &PreflightScreen::on_frame >, this );
		m_open = false;
		release( );
	}

	// the held start goes, and the game runs again if the check paused it.
	void PreflightScreen::release( ) {
		const preflight_actions_t& actions = m_sources.m_actions;
		const bool                 paused  = m_paused_game;
		m_paused_game                      = false;
		m_held                             = { };
		m_gate                             = false;
		m_play_focused                     = false;

		if( paused && actions.m_resume )
			actions.m_resume( actions.m_context );
	}

	bool PreflightScreen::map_running( ) const noexcept {
		const game_state_t* state = m_sources.m_state;
		return state && state->m_map[ 0 ] != '\0' && !state->m_loading;
	}

	// ---- a start the check holds ----------------------------------------------------

	bool PreflightScreen::start( const start_t& start ) {
		if( !start.m_run )
			return false;

		// another start while one waits takes its place.
		if( m_held.m_run ) {
			keep( start );
			return true;
		}

		// problems hold it, when the check can come up.
		if( m_installed ) {
			read( start.m_run_goes_on );

			const std::uint64_t problems = problem_key( m_lines.data( ), m_count );
			if( check_first( m_mode, problems, m_accepted ) && hold( start ) )
				return true;
		}

		return start.m_run( start.m_context, start.m_target, start.m_extra );
	}

	bool PreflightScreen::hold( const start_t& start ) {
		const preflight_actions_t& actions = m_sources.m_actions;

		// in a running map the game pauses under it first, unless the pause menu already holds it.
		const bool menu = actions.m_menu_up && actions.m_menu_up( actions.m_context );

		if( map_running( ) && !menu ) {
			if( !actions.m_pause || !actions.m_pause( actions.m_context ) )
				return false;

			m_paused_game = true;
		}

		keep( start );
		m_gate = true;

		if( open( ) )
			return true;

		// it can't show: the start runs, and the badge says the rest.
		release( );

		return false;
	}

	void PreflightScreen::keep( const start_t& start ) {
		copy_text( m_held_target, start.m_target );
		copy_text( m_held_extra, start.m_extra );

		m_held          = start;
		m_held.m_target = m_held_target;
		m_held.m_extra  = m_held_extra;
	}

	bool PreflightScreen::play( ) {
		if( !m_held.m_run )
			return false;

		// what is left now is the set the player chose to play with.
		read( m_held.m_run_goes_on );
		m_accepted = problem_key( m_lines.data( ), m_count );

		// the words outlive release( ), which clears the held start.
		char target[ sizeof( m_held_target ) ];
		char extra[ sizeof( m_held_extra ) ];
		copy_text( target, m_held_target );
		copy_text( extra, m_held_extra );
		const start_t held = m_held;
		close( );

		return held.m_run( held.m_context, target, extra );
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

		// a setting outside the rules gets its value; anything else is the client's to do.
		const bool fixed = carry_out( m_lines[ index ] );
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

	bool PreflightScreen::carry_out( const line_t& line ) const {
		const preflight_actions_t& actions = m_sources.m_actions;
		const auto                 fix     = static_cast< fix_t >( line.m_fix );

		const bool known_rule = line.m_rule >= 0 && static_cast< std::size_t >( line.m_rule ) < run_mode::rule_count;
		if( fix == fix_t::rule_value && known_rule ) {
			const char* name = run_mode::rules[ line.m_rule ].m_name;
			return actions.m_set_variable && actions.m_set_variable( actions.m_context, name, line.m_value );
		}

		const feature_t feature = line.m_feature >= 0 ? static_cast< feature_t >( line.m_feature ) : feature_t::count;
		return actions.m_fix && actions.m_fix( actions.m_context, fix, feature );
	}

	// ---- the keyboard and the focus -------------------------------------------------

	void PreflightScreen::focus_line( std::int32_t index ) {
		if( index == m_focus )
			return;

		// only what can be pressed: a line's fix, or Play anyway while a start is held.
		const bool line = index >= 0 && static_cast< std::size_t >( index ) < m_count && m_lines[ index ].m_can_fix;
		if( !line && !( index == play_focus && holding( ) ) )
			return;

		m_focus = index;
		publish( );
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
			if( m_focus == play_focus )
				play( );
			else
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

		// the badge, and whether the check is up.
		const char* waits = holding( ) ? "a start waits, " : "";
		const char* shown = m_open ? "open" : "closed";

		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "[p2sr] pre-run check: %s, %s%s", m_badge.m_text, waits, shown );
		print( context, text );

		if( !m_count )
			print( context, "[p2sr]   nothing to fix: the setup is legal" );

		// each line with its fix, or when it clears.
		for( std::size_t index = 0; index < m_count; ++index ) {
			const line_t& line = m_lines[ index ];
			std::snprintf( text, sizeof( text ), "[p2sr]   %s (%s): %s", line.m_title,
			               line.m_counts ? "doesn't count" : "not verified",
			               line.m_can_fix ? line.m_button : line.m_when );
			print( context, text );
		}
	}

	void PreflightScreen::read( bool run_goes_on ) {
		// ask the client for the setup.
		setup_t                    setup{ };
		const preflight_actions_t& actions = m_sources.m_actions;
		if( actions.m_read )
			actions.m_read( actions.m_context, setup );

		setup.m_run_goes_on = run_goes_on;

		// its lines, in their two groups.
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
		m_mode  = setup.m_mode;
		m_badge.set( setup.m_badge );
	}

	void PreflightScreen::publish( ) {
		m_play_focused = m_focus == play_focus;

		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// to the next line with a fix in that direction, then Play anyway while
	// a start is held; it stays where it is at the end. from none, down goes
	// to the first.
	void PreflightScreen::move_focus( std::int32_t step ) {
		const auto         count = static_cast< std::int32_t >( m_count );
		const std::int32_t end   = m_held.m_run ? count + 1 : count;

		// Play anyway stands after the last line.
		const std::int32_t from = m_focus == play_focus ? count : m_focus;

		for( std::int32_t at = from + step; at >= 0 && at < end; at += step ) {
			if( at == count ) {
				m_focus = play_focus;
				return;
			}

			if( m_lines[ at ].m_can_fix ) {
				m_focus = at;
				return;
			}
		}

		// nothing further: is the focus still on something?
		if( m_focus == play_focus ) {
			if( !m_held.m_run )
				m_focus = -1;

			return;
		}

		if( m_focus < 0 )
			return;

		if( m_focus >= count || !m_lines[ m_focus ].m_can_fix )
			m_focus = -1;
	}

	// only while open: a map starting from the menus (the run begins) or
	// ending under the pause menu, or the game resuming, closes it. a pause
	// the check asked for counts once the game took it.
	void PreflightScreen::on_frame( const frame_event_t& event ) {
		const preflight_actions_t& actions = m_sources.m_actions;
		const bool                 in_map  = event.m_state && map_started( event );

		const bool paused = !actions.m_paused || actions.m_paused( actions.m_context );
		if( paused )
			m_pause_seen = true;

		const bool resumed = in_map && !paused && m_pause_seen;
		if( in_map == m_in_map && !resumed )
			return;

		// the pause ended without it: nothing left to let run.
		if( !paused )
			m_paused_game = false;

		close( );
	}
}
