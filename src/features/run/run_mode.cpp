#include "run_mode.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "components.h"
#include "console.h"
#include "coop/coop_lobby_screen.h"
#include "coop/coop_spawn.h"
#include "fullgame/fullgame.h"
#include "hud/hud_status.h"
#include "latency/frame_limiter.h"
#include "loading/game_restart.h"
#include "loading/load_uncap.h"
#include "loading/loading_screen.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "menus/screen.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "practice/practice_rows.h"
#include "preflight_screen.h"
#include "timer.h"
#include "update_check/semver.h"
#include "update_check/update_check.h"
#include "version.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

// run and practice mode: the run badge and its reasons, and what an attempt remembers of the game's settings.
namespace p2sr::run_mode {
	namespace {
		constexpr const char* reason_texts[]{
		    "Practice mode: practice tools work and no attempt counts as a PB",
		    "sv_cheats is on",
		    "host_timescale isn't 1",
		    "sv_cheats was on in this run",
		    "host_timescale wasn't 1 in this run",
		    "Practice was on during this run",
		    "sv_cheats or host_timescale can't be read",
		    "Unverified plugins loaded: a server plugin such as SAR runs in the game",
		    "Unverified mods loaded",
		    "Unverified content mod loaded: its files aren't on the approved list",
		    "Unverified fixes on",
		    "Unverified modpack loaded: it changes files outside the allowed textures and isn't approved",
		    "Test mode: started with -p2sr_test, whose commands move and drive players",
		    "A development command was used in Run mode, or was on when it began",
		    "A setting is outside the rules, or was in this run",
		    "Development build: its demos carry the development key, which verifiers don't accept",
		    "Instant savestates: the game started with its memory allocator replaced, which runs can't have",
		};
		static_assert( sizeof( reason_texts ) / sizeof( reason_texts[ 0 ] ) ==
		                   static_cast< std::size_t >( reason_t::count ),
		               "every reason needs a text" );

		void run_mode_command( const sdk::CCommand& command ) {
			RunMode& run_mode = g_client.get< RunMode >( );
			run_mode.mode_command( command.ArgC( ), command.Arg( 1 ), &console_print_line, nullptr );
		}

		constexpr std::uint32_t bit_if( bool holds, reason_t reason ) noexcept {
			return holds ? reason_bit( reason ) : 0u;
		}

		// one reason is named; several share the general word.
		const char* unverified_text( std::uint32_t reasons ) noexcept {
			switch( reasons ) {
			case reason_bit( reason_t::fixes ):
				return "Fixes not verified";
			case reason_bit( reason_t::content_mods ):
				return "Unverified mods";
			case reason_bit( reason_t::modpacks ):
				return "Unverified modpack";
			default:
				return "Run is unverified";
			}
		}

		// what changes gameplay or can't be vouched for: the game's settings, on now or earlier in the run or unreadable,
		// Practice earlier in it, a test run, development commands, settings outside the rules, and code that isn't ours: a
		// server plugin or a native mod. a content mod or modpack that isn't approved only makes the run unverified.
		constexpr std::uint32_t not_legal_reasons =
		    reason_bit( reason_t::cheats ) | reason_bit( reason_t::timescale ) | reason_bit( reason_t::cheats_earlier ) |
		    reason_bit( reason_t::timescale_earlier ) | reason_bit( reason_t::practice_earlier ) | reason_bit( reason_t::test_mode ) |
		    reason_bit( reason_t::development ) | reason_bit( reason_t::rules ) | reason_bit( reason_t::development_build ) |
		    reason_bit( reason_t::instant_savestates ) | reason_bit( reason_t::game_unknown ) | reason_bit( reason_t::plugins ) |
		    reason_bit( reason_t::mods );
	}

	bool same_badge( const badge_t& left, const badge_t& right ) noexcept {
		return left.m_level == right.m_level && left.m_text == right.m_text && left.m_reasons == right.m_reasons &&
		       left.m_rules == right.m_rules && left.m_rules_earlier == right.m_rules_earlier &&
		       left.m_restart == right.m_restart;
	}

	const char* level_class( badge_level_t level ) noexcept {
		switch( level ) {
		case badge_level_t::legal:
			return "legal";
		case badge_level_t::unverified:
			return "unverified";
		case badge_level_t::not_legal:
			return "not-legal";
		case badge_level_t::practice:
			break;
		}

		return "practice";
	}

	badge_t make_badge( run_mode_t mode, const feature_values_t& values, const feature_flags_t& available,
	                    bool unverified_mods, bool unapproved_modpack, const game_setup_t& game ) noexcept {
		// practice_only rows are never active in run mode, so in a run the
		// strictest status is at most pending_approval.
		const bool pending = strictest_run_status( values, available, mode ) == run_status_t::pending_approval;

		// a setting outside the rules earlier in the run still marks it.
		const run_history_t& earlier       = game.m_history;
		const std::uint32_t  rules_earlier = earlier.m_rules & ~game.m_rules;

		// every reason that holds now.
		std::uint32_t reasons{ };
		reasons |= bit_if( mode == run_mode_t::practice, reason_t::practice );
		reasons |= bit_if( game.m_cheats, reason_t::cheats );
		reasons |= bit_if( game.m_timescale, reason_t::timescale );
		reasons |= bit_if( earlier.m_cheats && !game.m_cheats, reason_t::cheats_earlier );
		reasons |= bit_if( earlier.m_timescale && !game.m_timescale, reason_t::timescale_earlier );
		reasons |= bit_if( earlier.m_practice, reason_t::practice_earlier );
		reasons |= bit_if( game.m_unknown, reason_t::game_unknown );
		reasons |= bit_if( game.m_plugins, reason_t::plugins );
		reasons |= bit_if( unverified_mods, reason_t::mods );
		reasons |= bit_if( game.m_content_mods, reason_t::content_mods );
		reasons |= bit_if( pending, reason_t::fixes );
		reasons |= bit_if( unapproved_modpack, reason_t::modpacks );
		reasons |= bit_if( game.m_test_mode, reason_t::test_mode );
		reasons |= bit_if( earlier.m_development, reason_t::development );
		reasons |= bit_if( game.m_rules || rules_earlier, reason_t::rules );
		reasons |= bit_if( game.m_development_build, reason_t::development_build );
		reasons |= bit_if( game.m_instant_savestates, reason_t::instant_savestates );

		badge_t badge{ };
		badge.m_reasons       = reasons;
		badge.m_rules         = game.m_rules;
		badge.m_rules_earlier = rules_earlier;

		// which restart would change the instant savestates?
		if( game.m_restart_possible && game.m_instant_savestates )
			badge.m_restart = restart_offer_t::for_runs;
		else if( game.m_restart_possible )
			badge.m_restart = restart_offer_t::with_instant;

		// the level, the strictest first.
		if( mode == run_mode_t::practice ) {
			badge.m_level = badge_level_t::practice;
			badge.m_text  = "Practice";
		}
		else if( reasons & not_legal_reasons ) {
			badge.m_level = badge_level_t::not_legal;
			badge.m_text  = "Run isn't legal";
		}
		else if( reasons ) {
			badge.m_level = badge_level_t::unverified;
			badge.m_text  = unverified_text( reasons );
		}
		else {
			badge.m_level = badge_level_t::legal;
			badge.m_text  = "Run is legal";
		}

		return badge;
	}

	run_status_t setup_run_status( run_mode_t mode, const feature_values_t& values,
	                               const feature_flags_t& available ) noexcept {
		return strictest_run_status( values, available, mode );
	}

	const char* reason_text( reason_t reason ) noexcept {
		const auto index = static_cast< std::size_t >( reason );
		return index < static_cast< std::size_t >( reason_t::count ) ? reason_texts[ index ] : "";
	}

	float game_value( const rule_t& rule, float start ) noexcept {
		// NaN lies in no range.
		const bool from_game = rule.m_kind == rule_kind_t::game && start >= rule.m_min && start <= rule.m_max;

		return from_game ? start : rule.m_value;
	}

	bool inside_rule( const rule_t& rule, float value, float start ) noexcept {
		switch( rule.m_kind ) {
		case rule_kind_t::range:
			// NaN is inside nothing.
			return value >= rule.m_min && value <= rule.m_max && ( !rule.m_whole || value == std::floor( value ) );
		case rule_kind_t::finite:
			return std::isfinite( value );
		case rule_kind_t::game:
			// the list's own value always is.
			return value == rule.m_value || value == game_value( rule, start );
		case rule_kind_t::tickrate:
			break;
		}

		// ticks per second from a float interval: 1 / ( 1 / 60.0f ) isn't 60.
		return std::fabs( value - rule.m_value ) <= 0.01f;
	}

	float nearest_allowed( const rule_t& rule, float value, float start ) noexcept {
		if( rule.m_kind != rule_kind_t::range )
			return game_value( rule, start );

		// into the range from below (NaN too) or above.
		if( !( value >= rule.m_min ) )
			return rule.m_min;

		if( value > rule.m_max )
			return rule.m_max;

		return rule.m_whole ? std::floor( value + 0.5f ) : value;
	}

	float fix_value( const rule_t& rule, float value, float start ) noexcept {
		// a best value that is NaN is none.
		if( rule.m_kind == rule_kind_t::range && rule.m_best == rule.m_best )
			return rule.m_best;

		return nearest_allowed( rule, value, start );
	}

	bool fixable( const rule_t& rule ) noexcept {
		return rule.m_kind != rule_kind_t::tickrate;
	}

	void allowed_text( const rule_t& rule, float start, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		const double low  = static_cast< double >( rule.m_min );
		const double high = static_cast< double >( rule.m_max );

		if( rule.m_kind == rule_kind_t::finite )
			std::snprintf( out, size, "any number" );
		else if( rule.m_kind != rule_kind_t::range )
			std::snprintf( out, size, "%g", static_cast< double >( game_value( rule, start ) ) );
		else if( rule.m_min == rule.m_max )
			std::snprintf( out, size, "%g", low );
		else if( rule.m_whole && rule.m_max - rule.m_min == 1.0f )
			std::snprintf( out, size, "%g or %g", low, high );
		else
			std::snprintf( out, size, "%g\xE2\x80\x93%g", low, high );
	}

	void rule_text( const rule_t& rule, float start, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		char allowed[ 32 ];
		allowed_text( rule, start, allowed, sizeof( allowed ) );

		switch( rule.m_kind ) {
		case rule_kind_t::range:
			std::snprintf( out, size, "%s is outside the rules (allowed %s)", rule.m_name, allowed );
			break;
		case rule_kind_t::finite:
			std::snprintf( out, size, "%s isn't a number (the rules ban NaN and infinite values)", rule.m_name );
			break;
		case rule_kind_t::game:
			std::snprintf( out, size, "%s was changed from the game's %s (the rules ban changing it)", rule.m_name,
			               allowed );
			break;
		case rule_kind_t::tickrate:
			std::snprintf( out, size, "the tickrate isn't the game's %s (the rules ban changing it)", allowed );
			break;
		}
	}

	std::uint32_t rules_broken( const float* values, const bool* known, const float* starts ) noexcept {
		std::uint32_t broken{ };

		for( std::size_t index = 0; values && known && starts && index < rule_count; ++index ) {
			if( known[ index ] && !inside_rule( rules[ index ], values[ index ], starts[ index ] ) )
				broken |= 1u << index;
		}

		return broken;
	}

	bool parse_mode( const char* text, run_mode_t& mode ) noexcept {
		if( !text )
			return false;

		if( std::strcmp( text, "run" ) == 0 )
			mode = run_mode_t::run;
		else if( std::strcmp( text, "practice" ) == 0 )
			mode = run_mode_t::practice;
		else
			return false;

		return true;
	}

	bool require_practice( run_mode_t mode, const char* tool ) {
		if( mode == run_mode_t::practice )
			return true;

		console_print(
		    "[p2sr] Run mode blocks %s. Choose Practice in the pause menu.\n",
		    tool ? tool : "this tool" );

		return false;
	}

	// -- its start and end --

	RunMode::RunMode( ) : SelfAdding{ "run_mode", stage_t::mods } {
		// it reads the mods and the modpacks, and its badge goes to screens that are there by then.
		after< mods::ModLoader >( );
		after< modpacks::Modpacks >( );

		m_rule_starts.fill( ( std::numeric_limits< float >::quiet_NaN )( ) );
	}

	void RunMode::install( ) {
		m_installed = events( ).add_listener< frame_event_t >( member_callback< &RunMode::on_frame >, this ) &&
		              events( ).add_listener< map_loaded_event_t >( member_callback< &RunMode::on_map_loaded >, this ) &&
		              events( ).add_listener< timer_start_event_t >( member_callback< &RunMode::on_timer_start >, this ) &&
		              events( ).add_listener< timer_reset_event_t >( member_callback< &RunMode::on_timer_reset >, this ) &&
		              events( ).add_listener< timer_finish_event_t >( member_callback< &RunMode::on_timer_finish >, this );

		// without them the badge still shows, but knows less.
		if( !m_installed ) {
			events( ).remove_listeners( this );
			client( ).require( false, "run mode couldn't start: no room for its event listeners; the badge doesn't see the "
			                          "game's settings" );
		}

		// a game test and a development build are never legal.
		m_game.m_test_mode         = client( ).test_mode( );
		m_game.m_development_build = update_check::dev_build( version( ) );

		// nor is a session with instant savestates: the badge offers the restart that ends it.
		m_game.m_instant_savestates = get< practice::Savestates >( ).in_this_game( );
		m_game.m_restart_possible   = get< game_restart::GameRestart >( ).can_restart( );

		// Run mode refuses development commands.
		game( ).debug( ).set_gate( component_callback< &RunMode::may_develop >, &client( ), client( ).test_mode( ) );
	}

	void RunMode::remove( ) {
		events( ).remove_listeners( this );

		if( m_connected )
			game( ).set_variable_listener( nullptr, nullptr );

		// back to how it began.
		m_installed = false;
		m_connected = false;
		m_cheats    = nullptr;
		m_timescale = nullptr;
		m_modpack.clear( );
		m_game      = { };
		m_badge     = { };
		m_playing   = false;
		m_runs      = { };
		m_challenge = false;
		m_rule_variables.fill( nullptr );
		m_rule_values.fill( 0.0f );
		m_rule_starts.fill( ( std::numeric_limits< float >::quiet_NaN )( ) );
		m_tick_known = false;
	}

	void RunMode::first_frame( ) {
		game( ).add_word_command( "p2sr_mode", "Print the mode and the run badge, or switch between run and practice mode",
		                          "run|practice", &run_mode_command );
	}

	// the badge follows the mode and the features.
	void RunMode::follow( ) {
		const bool begins = client( ).mode( ) != m_mode;
		m_mode            = client( ).mode( );

		if( in_run_mode( ) )
			m_visit = visit_t::none;

		// another mode starts afresh: what a run had belongs to the old one, but a run still going when Run mode begins
		// had Practice on. Run mode beginning also looks at the rules' settings again, and at development commands left
		// on from practice.
		if( begins ) {
			for( run_t& run : m_runs ) {
				run.m_history            = new_history( );
				run.m_history.m_practice = in_run_mode( ) && run.m_going;
			}

			check_rules( );
		}

		refresh( );

		// what a development command left on has marked the run by now, and goes no further.
		if( begins && in_run_mode( ) )
			end_development( );
	}

	// the first frame: the bridge has reached the console by now.
	void RunMode::connect( ) {
		m_connected = true;

		// the game's two settings, without which nothing can vouch for a run, and its plugins.
		m_cheats         = game( ).find_variable( "sv_cheats" );
		m_timescale      = game( ).find_variable( "host_timescale" );
		m_game.m_unknown = !m_cheats || !m_timescale;
		m_game.m_plugins = game( ).server_plugins_loaded( );
		check_variables( );

		// the rules' settings: read now, then again only when one is set. what each holds now is what the game gave it:
		// rate's start value comes from Steam's own setting (docs/re/rules.md).
		for( std::size_t index = 0; index < rule_count; ++index ) {
			if( rules[ index ].m_kind == rule_kind_t::tickrate )
				continue;

			const sdk::ConVar* const variable = game( ).find_variable( rules[ index ].m_name );
			m_rule_variables[ index ]         = variable;

			if( variable )
				m_rule_starts[ index ] = variable->GetFloat( );
		}

		check_rules( );
		game( ).set_variable_listener( member_callback< &RunMode::on_variable >, this );

		// without both settings there is nothing to read per frame.
		if( m_game.m_unknown )
			events( ).remove_listener< frame_event_t >( member_callback< &RunMode::on_frame >, this );
	}

	// -- for the rest of the client --

	bool RunMode::in_run_mode( ) const {
		return client( ).mode( ) == run_mode_t::run;
	}

	void RunMode::play_in_run_mode( ) {
		client( ).set_mode( run_mode_t::run );
	}

	bool RunMode::timer_running( ) const {
		const bool attempt = get< timer::Timer >( ).state( ) == timer::timer_state_t::running;
		const bool run     = get< fullgame::Timer >( ).state( ) == timer::timer_state_t::running;

		return attempt || run;
	}

	std::uint32_t RunMode::attempt_not_legal( ) const noexcept {
		return not_counting( timer_kind_t::challenge_mode );
	}

	std::uint32_t RunMode::fullgame_not_legal( ) const noexcept {
		return not_counting( timer_kind_t::fullgame );
	}

	std::uint32_t RunMode::not_counting( timer_kind_t timer ) const noexcept {
		if( !m_installed )
			return reason_bit( reason_t::game_unknown );

		return counting_reasons( m_runs[ static_cast< std::size_t >( timer ) ].m_reasons );
	}

	void RunMode::set_unapproved_modpack( const std::string& name ) {
		if( name == m_modpack )
			return;

		m_modpack = name;
		refresh( );
	}

	// -- development commands --

	bool RunMode::may_develop( const char* command ) {
		if( m_mode == run_mode_t::practice )
			return true;

		console_print( "[p2sr] %s is a development command and is off in run mode; switch with Run / Practice in the pause "
		               "menu\n",
		               command );

		// mark what goes on. with nothing going, the badge says it until the next start or map.
		for( run_t& run : m_runs )
			run.m_history.m_development = true;

		refresh( );
		return false;
	}

	bool RunMode::commands_left_on( ) const {
		return game( ).debug( ).on( ) || get< CoopSpawn >( ).test( ) ||
		       get< FrameLimiter >( ).forced_pace_interval( ) > 0.0;
	}

	void RunMode::end_development( ) {
		const bool changed = commands_left_on( );
		const bool logged  = game( ).debug( ).stop( );

		get< CoopSpawn >( ).set_test( false );
		get< FrameLimiter >( ).force_pace_interval( 0.0 );

		if( changed || logged )
			console_print( "[p2sr] run mode: what development commands left on is off\n" );
	}

	// -- the badge --

	// it only goes out when it changed, so neither the HUD nor the menu formats or pushes anything for an unchanged setup.
	void RunMode::refresh( ) {
		// mods load only at start.
		const mods::ModLoader& loader = get< mods::ModLoader >( );
		const bool             mods   = loader.unverified_loaded( );
		m_game.m_content_mods         = loader.unapproved_content_loaded( );

		// the attempt and the full game run are each judged by what they had.
		std::array< badge_t, 2 > badges{ };

		for( std::size_t timer = 0; timer < badges.size( ); ++timer ) {
			run_t& run       = m_runs[ timer ];
			m_game.m_history = run.m_history;
			badges[ timer ]  = make_badge( m_mode, client( ).features( ), client( ).available( ), mods,
			                               !m_modpack.empty( ), m_game );
			run.m_reasons    = badges[ timer ].m_reasons;
		}

		// in a challenge mode map the badge is about the attempt, anywhere else about the run.
		const timer_kind_t shown = m_challenge ? timer_kind_t::challenge_mode : timer_kind_t::fullgame;
		const badge_t&     badge = badges[ static_cast< std::size_t >( shown ) ];
		if( same_badge( badge, m_badge ) )
			return;

		m_badge = badge;
		show_badge( );
	}

	// every place that shows it follows.
	void RunMode::show_badge( ) {
		// the chip on the HUD.
		get< hud::StatusElement >( ).set_badge( m_badge.m_text, m_badge.m_level );

		// the tag on each screen.
		for( Component* const component : client( ).components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->set_badge( m_badge );
		}

		// those that open by themselves aren't among them.
		get< menu::MenuScreen >( ).set_badge( m_badge );
		get< pause::PauseScreen >( ).set_badge( m_badge );
		get< loading::LoadingScreen >( ).set_badge( m_badge );

		// and the pre-run check, which lists the same reasons.
		get< preflight::PreflightScreen >( ).refresh( );
	}

	void RunMode::mode_command( int arguments, const char* argument, print_fn_t print, void* context ) {
		run_mode_t mode{ };
		if( arguments > 2 || ( arguments == 2 && !parse_mode( argument, mode ) ) ) {
			print( context, "[p2sr] usage: p2sr_mode run|practice" );
			return;
		}

		// switch, then say what it is now.
		if( arguments == 2 )
			client( ).set_mode( mode );

		char line[ 64 ];
		std::snprintf( line, sizeof( line ), "[p2sr] %s mode", run_mode_name( m_mode ) );
		print( context, line );
		print_status( print, context );
	}

	void RunMode::print_status( print_fn_t print, void* context ) const {
		char line[ 160 ];
		std::snprintf( line, sizeof( line ), "[p2sr]   badge: %s", m_badge.m_text ? m_badge.m_text : "-" );
		print( context, line );

		for( std::size_t index = 0; index < static_cast< std::size_t >( reason_t::count ); ++index ) {
			const auto reason = static_cast< reason_t >( index );
			if( !m_badge.has( reason ) )
				continue;

			// the modpack by its name.
			if( reason == reason_t::modpacks ) {
				std::snprintf( line, sizeof( line ), "[p2sr]     - %s: %s", reason_text( reason ), m_modpack.c_str( ) );
				print( context, line );
				continue;
			}

			// every other reason is one sentence; the rules list their settings.
			if( reason != reason_t::rules ) {
				std::snprintf( line, sizeof( line ), "[p2sr]     - %s", reason_text( reason ) );
				print( context, line );
				continue;
			}

			print_rules( print, context );
		}
	}

	void RunMode::print_rules( print_fn_t print, void* context ) const {
		for( std::size_t rule = 0; rule < rule_count; ++rule ) {
			const bool now     = ( m_badge.m_rules >> rule & 1u ) != 0;
			const bool earlier = ( m_badge.m_rules_earlier >> rule & 1u ) != 0;
			if( !now && !earlier )
				continue;

			char text[ 112 ];
			char line[ 160 ];
			rule_text( rules[ rule ], m_rule_starts[ rule ], text, sizeof( text ) );
			std::snprintf( line, sizeof( line ), "[p2sr]     - %s%s", earlier ? "earlier in this run: " : "", text );
			print( context, line );
		}
	}

	// -- the game's settings --

	// a few loads and compares; refresh( ) only when one changed.
	void RunMode::check_variables( ) {
		// Solo Co-op's runs keep sv_cheats on for the robot switch, as the rules allow only there.
		const bool cheats_on = m_cheats && m_cheats->GetInt( ) != 0;
		const bool cheats    = cheats_on && !get< fullgame::Timer >( ).solo_coop_run( );

		// the wait for a run's start isn't part of it (rush_t::run_start).
		const bool timescale_on = m_timescale && m_timescale->GetFloat( ) != 1.0f;
		const bool timescale    = timescale_on && !game( ).run_start_waits( );

		// each attempt or run going on remembers what it has while a map is played: between maps Solo Co-op's allowance
		// can't be told, so a load never marks its run. the badge shows it only once it is set back.
		for( run_t& run : m_runs ) {
			if( !m_playing || !run.m_going )
				continue;

			run.m_history.m_cheats    = run.m_history.m_cheats || cheats;
			run.m_history.m_timescale = run.m_history.m_timescale || timescale;
		}

		if( cheats == m_game.m_cheats && timescale == m_game.m_timescale )
			return;

		m_game.m_cheats    = cheats;
		m_game.m_timescale = timescale;
		refresh( );
	}

	void RunMode::set_tick_interval( float interval ) {
		m_tick_known                      = interval > 0.0f;
		m_rule_values[ tickrate_rule( ) ] = m_tick_known ? 1.0f / interval : 0.0f;
		check_rules( );
	}

	// one read per rule.
	void RunMode::check_rules( ) {
		std::array< bool, rule_count > known{ };

		for( std::size_t index = 0; index < rule_count; ++index ) {
			if( rules[ index ].m_kind == rule_kind_t::tickrate ) {
				known[ index ] = m_tick_known;
				continue;
			}

			// a setting the game hasn't counts as inside.
			known[ index ]         = m_rule_variables[ index ] != nullptr;
			m_rule_values[ index ] = known[ index ] ? m_rule_variables[ index ]->GetFloat( ) : 0.0f;
		}

		// a load's lifted cap isn't the player's setting. theirs is read as it comes back.
		if( m_rule_values[ frame_cap_rule( ) ] == 0.0f && get< LoadUncap >( ).lifted( ) )
			known[ frame_cap_rule( ) ] = false;

		m_game.m_rules = rules_broken( m_rule_values.data( ), known.data( ), m_rule_starts.data( ) );
		remember_rules( );
		refresh( );
	}

	// each attempt or run going on remembers every setting that was outside the rules while a map was played, the way it
	// remembers sv_cheats.
	void RunMode::remember_rules( ) {
		for( run_t& run : m_runs ) {
			if( m_playing && run.m_going )
				run.m_history.m_rules |= m_game.m_rules;
		}
	}

	void RunMode::on_variable( const sdk::ConVar* variable ) {
		const bool watched = std::find( m_rule_variables.begin( ), m_rule_variables.end( ), variable ) !=
		                     m_rule_variables.end( );

		if( variable && watched )
			check_rules( );
	}

	// -- what an attempt or run remembers --

	RunMode::run_t& RunMode::run_of( timer_kind_t timer ) noexcept {
		return m_runs[ static_cast< std::size_t >( timer ) ];
	}

	// what an attempt or run begins with: nothing but a development command still on.
	run_history_t RunMode::new_history( ) const {
		run_history_t history{ };
		history.m_development = m_mode == run_mode_t::run && commands_left_on( );

		return history;
	}

	// an attempt or run is over, or a map comes in: what one had that isn't going any more is forgotten.
	void RunMode::forget_ended( ) {
		for( run_t& run : m_runs ) {
			if( !run.m_going )
				run.m_history = new_history( );
		}

		refresh( );
	}

	// -- practice for one start --

	void RunMode::practise_until_menu( ) {
		if( m_mode == run_mode_t::practice )
			return;

		client( ).set_mode( run_mode_t::practice );

		// a coop host may have kept it.
		if( m_mode == run_mode_t::practice )
			m_visit = visit_t::begins;
	}

	void RunMode::end_visit( ) {
		if( m_visit == visit_t::none )
			return;

		m_visit = visit_t::none;
		client( ).set_mode( run_mode_t::run );
	}

	void RunMode::follow_visit( const game_state_t& state ) {
		if( state.m_map[ 0 ] || state.m_loading || get< coop_lobby::CoopLobbyScreen >( ).showing( ) )
			m_visit = visit_t::away;
		else if( m_visit == visit_t::away )
			m_visit = visit_t::back;
		else if( m_visit == visit_t::back )
			end_visit( );
	}

	// -- the events --

	void RunMode::on_frame( const frame_event_t& event ) {
		if( m_visit != visit_t::none )
			follow_visit( *event.m_state );

		const bool playing = event.m_state->m_map[ 0 ] && !event.m_state->m_loading;
		if( playing != m_playing ) {
			m_playing = playing;

			// a map came in: its tick interval, read once per map; the
			// check also marks the run going on with any setting outside.
			if( playing )
				set_tick_interval( event.m_state->m_interval_per_tick );
		}

		// a load may turn challenge mode off until the level starts, a restart's too.
		const bool challenge = event.m_state->m_challenge_mode || ( m_challenge && event.m_state->m_loading );
		if( challenge != m_challenge ) {
			m_challenge = challenge;
			refresh( );
		}

		// the first frame reaches the console.
		if( !m_connected ) {
			connect( );
			return;
		}

		// a setting changed for a moment still marks the running attempt.
		check_variables( );
	}

	// a plugin loaded at the console shows at the next map load at the latest. a map load also forgets what a finished
	// attempt or run had; a full game run that is going goes on across loads.
	void RunMode::on_map_loaded( const map_loaded_event_t& ) {
		if( m_connected )
			m_game.m_plugins = game( ).server_plugins_loaded( );

		forget_ended( );
	}

	// a start begins afresh with what the game has right now.
	void RunMode::on_timer_start( const timer_start_event_t& event ) {
		run_t& run    = run_of( event.m_timer );
		run.m_going   = true;
		run.m_history = new_history( );
		remember_rules( );

		if( m_connected )
			check_variables( );

		refresh( );
	}

	// a reset ends the attempt or run and what it had.
	void RunMode::on_timer_reset( const timer_reset_event_t& event ) {
		run_of( event.m_timer ).m_going = false;
		forget_ended( );
	}

	// a finish keeps it, so the badge agrees with the finish panel until the
	// next start, a map load or a mode switch.
	void RunMode::on_timer_finish( const timer_finish_event_t& event ) {
		run_of( event.m_timer ).m_going = false;
	}
}
