#include "run_mode.h"

#include "console.h"
#include "bridge/engine_bridge.h"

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

		constexpr std::uint32_t bit( reason_t reason ) noexcept {
			return 1u << static_cast< std::uint32_t >( reason );
		}

		constexpr std::uint32_t bit_if( bool holds, reason_t reason ) noexcept {
			return holds ? bit( reason ) : 0u;
		}

		constexpr std::uint8_t timer_bit( timer_kind_t timer ) noexcept {
			return static_cast< std::uint8_t >( 1u << static_cast< std::uint32_t >( timer ) );
		}

		// one reason is named; several share the general word.
		const char* unverified_text( std::uint32_t reasons ) noexcept {
			switch( reasons ) {
			case bit( reason_t::fixes ):
				return "Run \xC2\xB7 fixes not verified";
			case bit( reason_t::mods ):
			case bit( reason_t::content_mods ):
			case bit( reason_t::mods ) | bit( reason_t::content_mods ):
				return "Run \xC2\xB7 unverified mods";
			case bit( reason_t::plugins ):
				return "Run \xC2\xB7 unverified plugins";
			case bit( reason_t::modpacks ):
				return "Run \xC2\xB7 unverified modpack";
			default:
				return "Run \xC2\xB7 unverified";
			}
		}

		// what changes gameplay or can't be vouched for: the game's settings, on now or earlier in the run, Practice
		// earlier in it, a test run, development commands and settings outside the rules. a content mod or modpack that
		// isn't approved only makes the run unverified.
		constexpr std::uint32_t not_legal_reasons =
		    bit( reason_t::cheats ) | bit( reason_t::timescale ) | bit( reason_t::cheats_earlier ) |
		    bit( reason_t::timescale_earlier ) | bit( reason_t::practice_earlier ) | bit( reason_t::test_mode ) |
		    bit( reason_t::development ) | bit( reason_t::rules ) | bit( reason_t::development_build ) |
		    bit( reason_t::instant_savestates );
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
		const std::uint32_t rules_earlier = game.m_rules_seen & ~game.m_rules;

		// every reason that holds now.
		std::uint32_t reasons{ };
		reasons |= bit_if( mode == run_mode_t::practice, reason_t::practice );
		reasons |= bit_if( game.m_cheats, reason_t::cheats );
		reasons |= bit_if( game.m_timescale, reason_t::timescale );
		reasons |= bit_if( game.m_cheats_seen && !game.m_cheats, reason_t::cheats_earlier );
		reasons |= bit_if( game.m_timescale_seen && !game.m_timescale, reason_t::timescale_earlier );
		reasons |= bit_if( game.m_practice_seen, reason_t::practice_earlier );
		reasons |= bit_if( game.m_unknown, reason_t::game_unknown );
		reasons |= bit_if( game.m_plugins, reason_t::plugins );
		reasons |= bit_if( unverified_mods, reason_t::mods );
		reasons |= bit_if( game.m_content_mods, reason_t::content_mods );
		reasons |= bit_if( pending, reason_t::fixes );
		reasons |= bit_if( unapproved_modpack, reason_t::modpacks );
		reasons |= bit_if( game.m_test_mode, reason_t::test_mode );
		reasons |= bit_if( game.m_development, reason_t::development );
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
			badge.m_text  = "Run \xC2\xB7 not legal";
		}
		else if( reasons ) {
			badge.m_level = badge_level_t::unverified;
			badge.m_text  = unverified_text( reasons );
		}
		else {
			badge.m_level = badge_level_t::legal;
			badge.m_text  = "Run \xC2\xB7 legal";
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
		    "[p2sr] %s is a practice tool and is off in run mode; switch with Run / Practice in the pause menu\n",
		    tool ? tool : "this" );

		return false;
	}

	// ---- RunMode --------------------------------------------------------------------

	RunMode* RunMode::m_instance{ };

	RunMode::~RunMode( ) {
		remove( );
	}

	bool RunMode::install( const sources_t& sources ) {
		remove( );
		m_sources = sources;

		// listen to the game's and the timers' events, all of them or none.
		if( Events* events = sources.m_events ) {
			if( !events->add_listener< frame_event_t >( member_callback< &RunMode::on_frame >, this ) ||
			    !events->add_listener< map_loaded_event_t >( member_callback< &RunMode::on_map_loaded >, this ) ||
			    !events->add_listener< timer_start_event_t >( member_callback< &RunMode::on_timer_start >, this ) ||
			    !events->add_listener< timer_reset_event_t >( member_callback< &RunMode::on_timer_reset >, this ) ||
			    !events->add_listener< timer_finish_event_t >( member_callback< &RunMode::on_timer_finish >, this ) ) {
				events->remove_listeners( this );
				m_sources = { };

				return false;
			}
		}

		m_instance  = this;
		m_installed = true;

		return true;
	}

	void RunMode::remove( ) {
		// nobody calls it any more.
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_connected && m_sources.m_engine )
			m_sources.m_engine->set_variable_listener( nullptr, nullptr );

		if( m_instance == this )
			m_instance = nullptr;

		// back to how it began.
		m_sources   = { };
		m_installed = false;
		m_connected = false;
		m_problem   = nullptr;
		m_frames    = 0;
		m_cheats    = nullptr;
		m_timescale = nullptr;
		m_modpack.clear( );
		m_game      = { };
		m_badge     = { };
		m_running   = 0;
		m_playing   = false;
		m_practised = 0;
		m_challenge = false;
		m_rule_variables.fill( nullptr );
		m_rule_values.fill( 0.0f );
		m_rule_starts.fill( ( std::numeric_limits< float >::quiet_NaN )( ) );
		m_tick_known = false;
	}

	void RunMode::update( run_mode_t mode, const feature_values_t& values, const feature_flags_t& available ) {
		// another mode starts afresh: what the run had belongs to the old one, but a run still going when Run mode
		// begins had Practice on. Run mode beginning also looks at the rules' settings again, and at development
		// commands left on from practice.
		const bool begins = mode != m_mode;
		if( begins ) {
			m_game.m_cheats_seen    = false;
			m_game.m_timescale_seen = false;
			m_game.m_rules_seen     = 0;
		}

		m_mode      = mode;
		m_values    = values;
		m_available = available;

		if( begins ) {
			m_game.m_development = mode == run_mode_t::run && development_on( );
			m_practised          = mode == run_mode_t::run ? m_running : std::uint8_t{ };
			check_practice( );
			check_rules( );
		}

		refresh( );
	}

	void RunMode::set_test_mode( bool test_mode ) {
		m_game.m_test_mode = test_mode;
		refresh( );
	}

	void RunMode::set_development_build( bool development_build ) {
		m_game.m_development_build = development_build;
		refresh( );
	}

	void RunMode::set_instant_savestates( bool session, bool restart_possible ) {
		m_game.m_instant_savestates = session;
		m_game.m_restart_possible   = restart_possible;
		refresh( );
	}

	void RunMode::set_development_source( bool ( *on )( void* context ), void* context ) {
		m_development_on      = on;
		m_development_context = context;
	}

	bool RunMode::development_on( ) const {
		return m_development_on && m_development_on( m_development_context );
	}

	bool RunMode::allow_development( const char* command, print_fn_t print, void* context ) {
		if( m_mode == run_mode_t::practice )
			return true;

		// say that it is off.
		if( print ) {
			char line[ 192 ];
			std::snprintf( line, sizeof( line ),
			               "[p2sr] %s is a development command and is off in run mode; switch with Run / Practice in "
			               "the pause menu",
			               command ? command : "this" );
			print( context, line );
		}

		// and mark the run.
		if( !m_game.m_development ) {
			m_game.m_development = true;
			refresh( );
		}

		return false;
	}

	// what each setting holds now is what the game gave it: rate's start
	// value comes from Steam's own setting (docs/re/rules.md).
	void RunMode::watch_rules( const sdk::ConVar* const* variables ) {
		for( std::size_t index = 0; index < rule_count; ++index ) {
			const bool         in_console = variables && rules[ index ].m_kind != rule_kind_t::tickrate;
			const sdk::ConVar* variable   = in_console ? variables[ index ] : nullptr;

			m_rule_variables[ index ] = variable;
			m_rule_starts[ index ]    = variable ? variable->GetFloat( ) : ( std::numeric_limits< float >::quiet_NaN )( );
		}

		check_rules( );
	}

	void RunMode::variable_changed( const sdk::ConVar* variable ) {
		if( !variable )
			return;

		for( const sdk::ConVar* watched : m_rule_variables ) {
			if( watched == variable ) {
				check_rules( );
				return;
			}
		}
	}

	void RunMode::set_tick_interval( float interval ) {
		m_tick_known                      = interval > 0.0f;
		m_rule_values[ tickrate_rule( ) ] = m_tick_known ? 1.0f / interval : 0.0f;
		check_rules( );
	}

	// one read per rule; refresh( ) only when the broken set changed.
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

		// did the set of broken ones change?
		const std::uint32_t broken = rules_broken( m_rule_values.data( ), known.data( ), m_rule_starts.data( ) );
		if( broken == m_game.m_rules ) {
			remember_rules( );
			return;
		}

		m_game.m_rules = broken;
		remember_rules( );
		refresh( );
	}

	// the attempt or run going on remembers each setting that was outside
	// the rules while a map was played, the way it remembers sv_cheats.
	void RunMode::remember_rules( ) {
		if( m_running == 0 || !m_playing )
			return;

		const std::uint32_t seen = m_game.m_rules_seen | m_game.m_rules;
		if( seen == m_game.m_rules_seen )
			return;

		m_game.m_rules_seen = seen;
		refresh( );
	}

	void RunMode::set_mods_source( bool ( *native )( void* context ), bool ( *content )( void* context ),
	                               void* context ) {
		m_unverified_mods    = native;
		m_unapproved_content = content;
		m_mods_context       = context;
		refresh( );
	}

	void RunMode::watch( const sdk::ConVar* cheats, const sdk::ConVar* timescale ) {
		m_connected      = true;
		m_cheats         = cheats;
		m_timescale      = timescale;
		m_game.m_unknown = !cheats || !timescale;
		m_frames         = 0;
		check_variables( );
		refresh( );
	}

	void RunMode::set_cheats_source( bool ( *allowed )( void* context ), void* context ) {
		m_cheats_allowed = allowed;
		m_cheats_context = context;
	}

	void RunMode::set_plugins( bool loaded ) {
		if( loaded == m_game.m_plugins )
			return;

		m_game.m_plugins = loaded;
		refresh( );
	}

	void RunMode::set_unapproved_modpack( const std::string& name ) {
		if( name == m_modpack )
			return;

		m_modpack = name;
		refresh( );
	}

	// the badge only goes out when it changed, so neither the HUD nor the
	// menu formats or pushes anything for an unchanged setup.
	void RunMode::refresh( ) {
		const bool mods       = m_unverified_mods && m_unverified_mods( m_mods_context );
		m_game.m_content_mods = m_unapproved_content && m_unapproved_content( m_mods_context );

		const badge_t badge = make_badge( m_mode, m_values, m_available, mods, !m_modpack.empty( ), m_game );
		if( same_badge( badge, m_badge ) )
			return;

		m_badge = badge;
		if( m_sources.m_badge )
			m_sources.m_badge( m_sources.m_context, m_badge );
	}

	// a few loads and compares; refresh( ) only when one changed.
	void RunMode::check_variables( ) {
		// Solo Co-op's runs keep sv_cheats on, as the rules allow.
		const bool cheats_on = m_cheats && m_cheats->GetInt( ) != 0;
		const bool cheats    = cheats_on && !( m_cheats_allowed && m_cheats_allowed( m_cheats_context ) );

		// the wait for a run's start isn't part of it (rush_t::run_start).
		const bool timescale_on = m_timescale && m_timescale->GetFloat( ) != 1.0f;
		const bool timescale    = timescale_on && !( m_sources.m_engine && m_sources.m_engine->run_start_waits( ) );

		// the attempt or run going on remembers what it had while a map was
		// played: between maps Solo Co-op's allowance can't be told, so a
		// load never marks its run.
		const bool remember       = m_running != 0 && m_playing;
		const bool cheats_seen    = m_game.m_cheats_seen || ( remember && cheats );
		const bool timescale_seen = m_game.m_timescale_seen || ( remember && timescale );

		const bool same_now  = cheats == m_game.m_cheats && timescale == m_game.m_timescale;
		const bool same_seen = cheats_seen == m_game.m_cheats_seen && timescale_seen == m_game.m_timescale_seen;
		if( same_now && same_seen )
			return;

		m_game.m_cheats         = cheats;
		m_game.m_timescale      = timescale;
		m_game.m_cheats_seen    = cheats_seen;
		m_game.m_timescale_seen = timescale_seen;
		refresh( );
	}

	// Practice in what the badge is about: the attempt in a challenge mode map, else the full game run.
	void RunMode::check_practice( ) {
		const timer_kind_t shown = m_challenge ? timer_kind_t::challenge_mode : timer_kind_t::fullgame;
		const bool         seen  = ( m_practised & timer_bit( shown ) ) != 0;
		if( seen == m_game.m_practice_seen )
			return;

		m_game.m_practice_seen = seen;
		refresh( );
	}

	// a new attempt or run, or none going: nothing is remembered but a
	// development command still on.
	void RunMode::forget( ) {
		const bool development = m_mode == run_mode_t::run && development_on( );

		const bool remembers = m_game.m_cheats_seen || m_game.m_timescale_seen || m_game.m_rules_seen != 0;
		if( !remembers && development == m_game.m_development )
			return;

		m_game.m_cheats_seen    = false;
		m_game.m_timescale_seen = false;
		m_game.m_rules_seen     = 0;
		m_game.m_development    = development;
		refresh( );
	}

	// an attempt or run is over, or a map comes in: its own Practice goes, and the rest once nothing goes on.
	void RunMode::forget_ended( ) {
		m_practised &= m_running;
		check_practice( );

		if( m_running == 0 )
			forget( );
	}

	// the first frame: the bridge has reached the console by now. p2sr_mode
	// lives in the bridge's registry and goes with its commands at the
	// game's shutdown; after remove( ) it does nothing.
	void RunMode::connect( ) {
		EngineBridge& engine = *m_sources.m_engine;
		if( !engine.add_word_command( "p2sr_mode",
		                              "Print the mode and the run badge, or switch between run and practice mode",
		                              "run|practice", &ModeCommand ) )
			m_problem = "run mode: the console couldn't be reached; p2sr_mode is missing";

		// the game's two settings and its plugins.
		watch( engine.find_variable( "sv_cheats" ), engine.find_variable( "host_timescale" ) );
		set_plugins( engine.server_plugins_loaded( ) );

		// the rules' settings: read now, then again only when one is set.
		std::array< const sdk::ConVar*, rule_count > variables{ };

		for( std::size_t index = 0; index < rule_count; ++index )
			variables[ index ] = engine.find_variable( rules[ index ].m_name );

		watch_rules( variables.data( ) );
		engine.set_variable_listener( member_callback< &RunMode::on_variable >, this );

		// without both settings there is nothing to read per frame.
		if( m_game.m_unknown && m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( member_callback< &RunMode::on_frame >, this );
	}

	void RunMode::mode_command( int arguments, const char* argument, print_fn_t print, void* context ) {
		if( !print )
			return;

		run_mode_t mode{ };
		if( arguments > 2 || ( arguments == 2 && !parse_mode( argument, mode ) ) ) {
			print( context, "[p2sr] usage: p2sr_mode run|practice" );
			return;
		}

		// switch, then say what it is now.
		if( arguments == 2 && m_sources.m_set_mode )
			m_sources.m_set_mode( m_sources.m_context, mode );

		char line[ 64 ];
		std::snprintf( line, sizeof( line ), "[p2sr] %s mode", run_mode_name( m_mode ) );
		print( context, line );
		print_status( print, context );
	}

	void RunMode::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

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

		if( m_problem ) {
			std::snprintf( line, sizeof( line ), "[p2sr]     - %s", m_problem );
			print( context, line );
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

	void RunMode::ModeCommand( const sdk::CCommand& command ) {
		if( RunMode* run_mode = m_instance )
			run_mode->mode_command( command.ArgC( ), command.Arg( 1 ), &console_print_line, nullptr );
	}

	void RunMode::on_frame( const frame_event_t& event ) {
		const bool playing = event.m_state->m_map[ 0 ] && !event.m_state->m_loading;
		if( playing != m_playing ) {
			m_playing = playing;

			// a map came in: its tick interval, read once per map; the
			// check also marks the run going on with any setting outside.
			if( playing )
				set_tick_interval( event.m_state->m_interval_per_tick );
		}

		// a load may turn challenge mode off until the level starts, a restart's too.
		m_challenge = event.m_state->m_challenge_mode || ( m_challenge && event.m_state->m_loading );
		check_practice( );

		// the first frame reaches the console.
		if( !m_connected ) {
			if( m_sources.m_engine )
				connect( );

			return;
		}

		if( ++m_frames < check_interval_frames )
			return;

		m_frames = 0;
		check_variables( );
	}

	// a plugin loaded at the console shows at the next map load at the
	// latest. a map loaded outside a run forgets the last one's settings; a
	// fullgame run goes on across loads.
	void RunMode::on_map_loaded( const map_loaded_event_t& ) {
		if( m_connected && m_sources.m_engine )
			set_plugins( m_sources.m_engine->server_plugins_loaded( ) );

		forget_ended( );
	}

	void RunMode::on_variable( const sdk::ConVar* variable ) {
		variable_changed( variable );
	}

	// a start begins afresh with what the game has right now.
	void RunMode::on_timer_start( const timer_start_event_t& event ) {
		m_running |= timer_bit( event.m_timer );
		m_practised &= static_cast< std::uint8_t >( ~timer_bit( event.m_timer ) );
		check_practice( );
		forget( );
		remember_rules( );

		if( m_connected )
			check_variables( );
	}

	// a reset ends the attempt and what it had, unless the other timer's
	// run still goes on.
	void RunMode::on_timer_reset( const timer_reset_event_t& event ) {
		m_running &= static_cast< std::uint8_t >( ~timer_bit( event.m_timer ) );
		forget_ended( );
	}

	// a finish keeps it, so the badge agrees with the finish panel until the
	// next start, a map load or a mode switch.
	void RunMode::on_timer_finish( const timer_finish_event_t& event ) {
		m_running &= static_cast< std::uint8_t >( ~timer_bit( event.m_timer ) );
	}
}
