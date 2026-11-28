#include "run_mode.h"

#include "console.h"
#include "engine_signatures.h"
#include "os.h"
#include "portal2_context.h"

#include <cstdio>
#include <cstring>

namespace p2sr::run_mode {
	namespace {
		constexpr const char* reason_texts[]{
		    "Practice mode: practice tools work and no attempt counts as a PB",
		    "sv_cheats is on",
		    "host_timescale isn't 1",
		    "sv_cheats or host_timescale can't be read",
		    "Unverified plugins loaded: a server plugin such as SAR runs in the game",
		    "Unverified mods loaded",
		    "Performance fixes: not verified",
		};
		static_assert( sizeof( reason_texts ) / sizeof( reason_texts[ 0 ] ) == static_cast< std::size_t >( reason_t::count ), "every reason needs a text" );

		constexpr std::uint32_t bit( reason_t reason ) noexcept {
			return 1u << static_cast< std::uint32_t >( reason );
		}

		// a server plugin answers CreateInterface with one of these (Source
		// SDK 2013, engine/iserverplugin.h); no game module does.
		constexpr const char* plugin_interfaces[]{ "ISERVERPLUGINCALLBACKS003", "ISERVERPLUGINCALLBACKS002", "ISERVERPLUGINCALLBACKS001" };

		// whether a loaded module other than the core is a server plugin. it
		// walks the module list, so it runs at map loads, never per frame.
		bool server_plugins_loaded( ) {
			struct search_t {
				std::uintptr_t m_core;
				bool           m_found;
			};
			search_t search{ os::module_containing( reinterpret_cast< const void* >( &server_plugins_loaded ) ), false };
			os::for_each_module(
			    []( const os::module_info_t& module, void* context ) {
				    auto& search = *static_cast< search_t* >( context );
				    if( module.m_base == search.m_core )
					    return true;

				    const auto factory = reinterpret_cast< sdk::create_interface_fn_t >( os::module_export( module.m_base, "CreateInterface" ) );
				    for( const char* name : plugin_interfaces )
					    search.m_found = search.m_found || ( factory && factory( name, nullptr ) );
				    return !search.m_found;
			    },
			    &search );

			return search.m_found;
		}

		void print_console_line( void*, const char* line ) {
			console_print( "%s\n", line );
		}
	}

	bool same_badge( const badge_t& left, const badge_t& right ) noexcept {
		return left.m_level == right.m_level && left.m_text == right.m_text && left.m_reasons == right.m_reasons;
	}

	badge_t make_badge( run_mode_t mode, const feature_values_t& values, const feature_flags_t& available, bool unverified_mods, const game_setup_t& game ) noexcept {
		// practice_only rows are never active in run mode, so in a run the
		// strictest status is at most pending_approval.
		const bool    pending = strictest_run_status( values, available, mode ) == run_status_t::pending_approval;
		std::uint32_t reasons = ( mode == run_mode_t::practice ? bit( reason_t::practice ) : 0u ) | ( game.m_cheats ? bit( reason_t::cheats ) : 0u ) |
		                        ( game.m_timescale ? bit( reason_t::timescale ) : 0u ) | ( game.m_unknown ? bit( reason_t::game_unknown ) : 0u ) |
		                        ( game.m_plugins ? bit( reason_t::plugins ) : 0u ) | ( unverified_mods ? bit( reason_t::mods ) : 0u ) | ( pending ? bit( reason_t::fixes ) : 0u );

		badge_t badge{ badge_level_t::legal, "Run \xC2\xB7 legal", reasons };
		if( mode == run_mode_t::practice ) {
			badge.m_level = badge_level_t::practice;
			badge.m_text  = "Practice";
		} else if( reasons & ( bit( reason_t::cheats ) | bit( reason_t::timescale ) ) ) {
			badge.m_level = badge_level_t::not_legal;
			badge.m_text  = "Run \xC2\xB7 not legal";
		} else if( reasons ) {
			// one reason is named; several share the general word.
			badge.m_level = badge_level_t::unverified;
			badge.m_text  = reasons == bit( reason_t::fixes )     ? "Run \xC2\xB7 fixes not verified"
			                : reasons == bit( reason_t::mods )    ? "Run \xC2\xB7 unverified mods"
			                : reasons == bit( reason_t::plugins ) ? "Run \xC2\xB7 unverified plugins"
			                                                      : "Run \xC2\xB7 unverified";
		}

		return badge;
	}

	const char* reason_text( reason_t reason ) noexcept {
		const auto index = static_cast< std::size_t >( reason );
		return index < static_cast< std::size_t >( reason_t::count ) ? reason_texts[ index ] : "";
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

		console_print( "[p2sr] %s is a practice tool and is off in run mode; switch with p2sr_mode practice\n", tool ? tool : "this" );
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
		if( Events* events = sources.m_events ) {
			if( !events->add_listener< frame_event_t >( &on_frame, this ) || !events->add_listener< map_loaded_event_t >( &on_map_loaded, this ) ) {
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
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		// the engine's command list points at p2sr_mode until it is taken
		// out, which is safe only while the game's modules are loaded. the
		// core outlives the game's shutdown, so after it the registry is
		// left to the process exit.
		if( m_commands ) {
			const char* client_module = game::portal2_engine_signatures( ).client_module;
			if( !client_module || !os::find_module( client_module ) )
				static_cast< void >( m_commands.release( ) );
			m_commands.reset( );
		}

		if( m_instance == this )
			m_instance = nullptr;
		m_sources   = { };
		m_installed = false;
		m_connected = false;
		m_problem   = nullptr;
		m_frames    = 0;
		m_cheats    = nullptr;
		m_timescale = nullptr;
		m_game      = { };
		m_badge     = { };
	}

	void RunMode::update( run_mode_t mode, const feature_values_t& values, const feature_flags_t& available ) {
		m_mode      = mode;
		m_values    = values;
		m_available = available;
		refresh( );
	}

	void RunMode::set_mods_source( bool ( *unverified )( void* context ), void* context ) {
		m_unverified_mods = unverified;
		m_mods_context    = context;
		refresh( );
	}

	void RunMode::watch( const con_var_t* cheats, const con_var_t* timescale ) {
		m_connected      = true;
		m_cheats         = cheats;
		m_timescale      = timescale;
		m_game.m_unknown = !cheats || !timescale;
		m_frames         = 0;
		check_variables( );
		refresh( );
	}

	void RunMode::set_plugins( bool loaded ) {
		if( loaded == m_game.m_plugins )
			return;

		m_game.m_plugins = loaded;
		refresh( );
	}

	// the badge only goes out when it changed, so neither the HUD nor the
	// menu formats or pushes anything for an unchanged setup.
	void RunMode::refresh( ) {
		const bool    mods  = m_unverified_mods && m_unverified_mods( m_mods_context );
		const badge_t badge = make_badge( m_mode, m_values, m_available, mods, m_game );
		if( same_badge( badge, m_badge ) )
			return;

		m_badge = badge;
		if( m_sources.m_badge )
			m_sources.m_badge( m_sources.m_context, m_badge );
	}

	// two loads and two compares; refresh( ) only when one changed.
	void RunMode::check_variables( ) {
		const bool cheats    = m_cheats && m_cheats->value_integer( ) != 0;
		const bool timescale = m_timescale && m_timescale->value_float( ) != 1.0f;
		if( cheats == m_game.m_cheats && timescale == m_game.m_timescale )
			return;

		m_game.m_cheats    = cheats;
		m_game.m_timescale = timescale;
		refresh( );
	}

	// the first frame: the engine is up, so the console is there.
	void RunMode::connect( ) {
		portal2_modules_t modules;
		modules.refresh( );
		Portal2Interfaces interfaces;
		interfaces.connect( modules );

		m_commands = std::make_unique< ConsoleCommandRegistry >( );
		if( m_commands->connect( interfaces.cvar( ) ) ) {
			m_commands->add( "p2sr_mode", "Switch between run and practice mode: p2sr_mode run|practice. Without an argument, print the mode and the run badge.", &ModeCommand );
			watch( m_commands->find_variable( "sv_cheats" ), m_commands->find_variable( "host_timescale" ) );
		} else {
			m_commands.reset( );
			m_problem = "run mode: the console couldn't be reached; p2sr_mode is missing";
			watch( nullptr, nullptr );
		}
		set_plugins( server_plugins_loaded( ) );

		// without both settings there is nothing to read per frame.
		if( m_game.m_unknown && m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
	}

	void RunMode::mode_command( int arguments, const char* argument, print_fn_t print, void* context ) {
		if( !print )
			return;

		run_mode_t mode{ };
		if( arguments > 2 || ( arguments == 2 && !parse_mode( argument, mode ) ) ) {
			print( context, "[p2sr] usage: p2sr_mode run|practice" );
			return;
		}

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

			std::snprintf( line, sizeof( line ), "[p2sr]     - %s", reason_text( reason ) );
			print( context, line );
		}
		if( m_problem ) {
			std::snprintf( line, sizeof( line ), "[p2sr]     - %s", m_problem );
			print( context, line );
		}
	}

	void P2SR_CDECL RunMode::ModeCommand( const sdk::CCommand& command ) {
		if( RunMode* run_mode = m_instance )
			run_mode->mode_command( command.ArgC( ), command.Arg( 1 ), &print_console_line, nullptr );
	}

	void RunMode::on_frame( void* context, const frame_event_t& ) {
		auto* run_mode = static_cast< RunMode* >( context );
		if( !run_mode->m_connected ) {
			run_mode->connect( );
			return;
		}

		if( ++run_mode->m_frames < check_interval_frames )
			return;

		run_mode->m_frames = 0;
		run_mode->check_variables( );
	}

	// a plugin loaded at the console shows at the next map load at the latest.
	void RunMode::on_map_loaded( void* context, const map_loaded_event_t& ) {
		auto* run_mode = static_cast< RunMode* >( context );
		if( run_mode->m_connected )
			run_mode->set_plugins( server_plugins_loaded( ) );
	}
}
