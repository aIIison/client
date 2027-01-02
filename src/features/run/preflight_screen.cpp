#include "preflight_screen.h"

#include "callback.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "coop/coop_link.h"
#include "game_display.h"
#include "loading/game_restart.h"
#include "match_lobby.h"
#include "menus/game_menu.h"
#include "menus/pause_screen.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "rules.h"
#include "run_mode.h"
#include "screen_input.h"
#include "text.h"
#include "workshop/workshop_finish.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

// the pre-run check on screen: the setup it judges, its lines and fixes, and the start it holds.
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

		// a loaded mod that keeps a run from showing as verified.
		bool marks_runs( const mods::mod_status_t& mod ) {
			return mod.m_loaded && mods::unverified( mod );
		}

		// p2sr_preflight: the pre-run check's lines (tests/game/preflight.cfg).
		void print_command( const sdk::CCommand& ) {
			g_client.get< PreflightScreen >( ).print( &console_print_line, nullptr );
		}
	}

	PreflightScreen::PreflightScreen( ) : Screen{ "preflight" } {
	}

	// any run badge opens it, and it comes up by itself before a Run mode start with problems.
	void PreflightScreen::install( ) {
		// it works without the main menu, so it looks for itself whether it can show.
		const std::string problem = get< GameDisplay >( ).ui_problem( "screens/preflight/preflight.rml" );

		if( !problem.empty( ) ) {
			fail( problem );
			return;
		}

		Screen::install( );
		if( !installed( ) )
			return;

		// a click on any screen's run badge opens it.
		g_badge_click.m_open    = component_callback< &PreflightScreen::open >;
		g_badge_click.m_context = &client( );
		g_badge_click.m_restart = component_callback< &game_restart::GameRestart::restart >;
	}

	void PreflightScreen::first_frame( ) {
		game( ).add_command( "p2sr_preflight",
		                     "Print the pre-run check: what keeps an attempt from counting or from showing as verified.",
		                     &print_command );
	}

	void PreflightScreen::remove( ) {
		// no badge opens it any more.
		if( works( ) )
			g_badge_click = { };

		Screen::remove( );
	}

	void PreflightScreen::bind_values( model_binder_t& bind ) {
		// what it shows.
		bind_badge( bind );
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
	}

	bool PreflightScreen::open( ) {
		if( showing( ) )
			read_again( );

		return Screen::open( );
	}

	void PreflightScreen::prepare( bool ) {
		read_again( );

		// what closes it again: another map, or the game going on.
		m_in_map     = map_running( );
		m_pause_seen = get< menu::GameMenu >( ).over_pause( );
	}

	// the lines as they are now, the first fix focused.
	void PreflightScreen::read_again( ) {
		read( );
		m_focus = -1;
		move_focus( 1 );
		publish( );
	}

	// the held start goes, and the game runs again if the check paused it.
	void PreflightScreen::closing( ) {
		const bool paused = m_paused_game;
		m_paused_game     = false;
		m_held            = { };
		m_gate            = false;
		m_play_focused    = false;

		if( paused )
			get< menu::GameMenu >( ).resume_game( );
	}

	bool PreflightScreen::map_running( ) const noexcept {
		const game_state_t& state = client( ).game_state( );
		return state.m_map[ 0 ] != '\0' && !state.m_loading;
	}

	bool PreflightScreen::paused_below( ) const {
		return get< pause::PauseScreen >( ).showing( ) || get< workshop::FinishScreen >( ).holding( );
	}

	// -- a start the check holds --

	bool PreflightScreen::start_checked( decltype( start_t::m_run ) run, const char* target, const char* extra ) {
		return start( { run, &client( ), target, extra } );
	}

	bool PreflightScreen::start( const start_t& start ) {
		if( !start.m_run )
			return false;

		// another start while one waits takes its place.
		if( m_held.m_run ) {
			keep( start );
			return true;
		}

		// problems hold it, when the check can come up.
		if( installed( ) ) {
			read( start.m_run_goes_on );

			const std::uint64_t problems = problem_key( m_lines.data( ), m_count );
			if( check_first( m_mode, problems, m_accepted ) && hold( start ) )
				return true;
		}

		return start.m_run( start.m_context, start.m_target, start.m_extra );
	}

	bool PreflightScreen::hold( const start_t& start ) {
		// in a running map the game pauses under it first, unless the pause menu already holds it. where it can't pause,
		// the start runs.
		if( map_running( ) && !paused_below( ) ) {
			if( !get< menu::GameMenu >( ).pause_game( ) )
				return false;

			m_paused_game = true;
		}

		keep( start );
		m_gate = true;

		// when it can't show, the start runs, and the badge says the rest.
		return open( );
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

		// the words outlive close( ), which clears the held start.
		char target[ sizeof( m_held_target ) ];
		char extra[ sizeof( m_held_extra ) ];
		copy_text( target, m_held_target );
		copy_text( extra, m_held_extra );
		const start_t held = m_held;
		close( );

		return held.m_run( held.m_context, target, extra );
	}

	void PreflightScreen::refresh( ) {
		if( !showing( ) )
			return;

		read( );
		publish( );
	}

	bool PreflightScreen::fix( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_count || !m_lines[ index ].m_can_fix )
			return false;

		const bool fixed = carry_out( m_lines[ index ] );
		if( !fixed )
			ui( ).toast( "That couldn't be fixed from here", toast_t::warning );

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

	// -- the keyboard and the focus --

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

		if( showing( ) )
			publish( );

		if( !print )
			return;

		// the badge, and whether the check is up.
		const char* waits = holding( ) ? "a start waits, " : "";
		const char* shown = showing( ) ? "open" : "closed";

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
		setup_t setup{ };
		read_setup( setup );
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
		Screen::publish( );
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
	void PreflightScreen::frame( const frame_event_t& event ) {
		const bool in_map = event.m_state && map_started( event );
		const bool paused = get< menu::GameMenu >( ).over_pause( );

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

	// -- what it judges: what the badge reads, plus what waits for the next start --

	void PreflightScreen::read_setup( setup_t& setup ) const {
		const run_mode::RunMode& mode = get< run_mode::RunMode >( );

		// the mode, the features and what the badge shows.
		setup.m_badge          = mode.badge( );
		setup.m_mode           = client( ).mode( );
		setup.m_values         = client( ).features( );
		setup.m_available      = client( ).available( );
		setup.m_development_on = mode.commands_left_on( );

		// the mods and modpacks.
		read_mods( setup );
		read_modpacks( setup );

		// the host's client clears the session's cheat mark at a level start; a host without the
		// client leaves it to its guest.
		const bool guest       = client( ).game_state( ).m_coop_role == coop_role_t::guest;
		const bool host_clears = get< coop::Link >( ).host_leads_mode( );

		setup.m_session_marked = guest && !host_clears && get< MatchLobby >( ).cheat_marked( );

		// the game's settings the rules name: now, and as this start found them.
		for( std::size_t index = 0; index < run_mode::rule_count; ++index ) {
			setup.m_rule_values[ index ] = mode.rule_value( index );
			setup.m_rule_starts[ index ] = mode.rule_start( index );
		}
	}

	// whether every unverified mod is switched off already, so gone from the next start.
	void PreflightScreen::read_mods( setup_t& setup ) const {
		bool any_unverified{ };
		bool any_enabled{ };

		// which unverified mods run now, and is one of them still switched on?
		for( const mods::mod_status_t& mod : get< mods::ModLoader >( ).mods( ) ) {
			if( !marks_runs( mod ) )
				continue;

			any_unverified = true;
			any_enabled    = any_enabled || mod.m_enabled;
		}

		setup.m_mods_next_off = any_unverified && !any_enabled;
	}

	// the modpack Run mode doesn't allow. switched off, its sounds still stay until the map ends.
	void PreflightScreen::read_modpacks( setup_t& setup ) const {
		const modpacks::Modpacks& modpacks   = get< modpacks::Modpacks >( );
		const std::string&        unapproved = get< run_mode::RunMode >( ).unapproved_modpack( );

		// is it still switched on?
		bool switched_on{ };

		for( const modpacks::pack_info_t& pack : modpacks.packs( ) )
			switched_on = switched_on || ( pack.m_name == unapproved && pack.m_enabled );

		// then it stays, unless modpacks are off altogether.
		const bool stays = modpacks.enabled( ) && switched_on;

		copy_text( setup.m_modpack, unapproved );
		setup.m_modpacks_leaving = !unapproved.empty( ) && !stays;
	}

	// -- the fixes --

	bool PreflightScreen::carry_out( const line_t& line ) {
		const auto fix = static_cast< fix_t >( line.m_fix );

		// a setting outside the rules is set as the console would.
		const bool known_rule = line.m_rule >= 0 && static_cast< std::size_t >( line.m_rule ) < run_mode::rule_count;
		if( fix == fix_t::rule_value && known_rule ) {
			char command[ 64 ];
			std::snprintf( command, sizeof( command ), "%s %g", run_mode::rules[ line.m_rule ].m_name,
			               static_cast< double >( line.m_value ) );

			return client( ).run_command( command );
		}

		const feature_t feature = line.m_feature >= 0 ? static_cast< feature_t >( line.m_feature ) : no_feature;
		return apply_fix( fix, feature );
	}

	bool PreflightScreen::apply_fix( fix_t fix, feature_t feature ) {
		switch( fix ) {
		case fix_t::run_mode:
			get< run_mode::RunMode >( ).play_in_run_mode( );

			return get< run_mode::RunMode >( ).in_run_mode( );

		case fix_t::cheats:
			return client( ).run_command( "sv_cheats 0" );

		case fix_t::timescale:
			return client( ).run_command( "host_timescale 1" );

		case fix_t::feature_off:
			return client( ).set_feature( feature, 0 );

		case fix_t::mods_off:
			return switch_mods_off( );

		case fix_t::modpacks_off:
			return switch_modpacks_off( );

		case fix_t::restart:
			return get< game_restart::GameRestart >( ).restart( false );

		default:
			return false;
		}
	}

	bool PreflightScreen::switch_mods_off( ) {
		bool any_off{ };

		for( const mods::mod_status_t& mod : get< mods::ModLoader >( ).mods( ) ) {
			if( !marks_runs( mod ) || mod.m_switch == invalid_setting )
				continue;

			const bool switched = config( ).set_toggle( mod.m_switch, false );
			any_off             = any_off || switched;
		}

		return any_off;
	}

	bool PreflightScreen::switch_modpacks_off( ) {
		modpacks::Modpacks&        modpacks = get< modpacks::Modpacks >( );
		std::vector< std::string > names;

		// take the names first: switching one off may change the list.
		for( const modpacks::pack_info_t& pack : modpacks.packs( ) ) {
			if( pack.m_enabled && !modpacks::run_allowed( pack ) )
				names.push_back( pack.m_name );
		}

		// then switch them off.
		bool any_off{ };

		for( const std::string& name : names ) {
			const bool switched = modpacks.set_pack_enabled( name, false );
			any_off             = any_off || switched;
		}

		return any_off;
	}
}
