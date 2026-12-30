#include "plugin_block.h"

#include "address.h"
#include "client.h"
#include "console.h"
#include "game_modules.h"
#include "os.h"
#include "report.h"
#include "snapshot_memory.h"
#include "ui.h"

#include <cstdio>
#include <cstring>

namespace p2sr {

	PluginBlock* PluginBlock::m_instance{ };

	bool add_blocked_plugin( blocked_plugins_t& blocked, const char* file ) noexcept {
		if( !file || !file[ 0 ] )
			return false;

		// is it listed already?
		const std::size_t count = blocked.m_count.load( std::memory_order_relaxed );

		for( std::size_t index = 0; index < count; ++index ) {
			if( std::strcmp( blocked.m_files[ index ], file ) == 0 )
				return true;
		}

		// a full list only counts.
		if( count == blocked_plugins_t::max_plugins ) {
			++blocked.m_dropped;
			return true;
		}

		// the count goes up last, so another thread never reads a half-written name.
		std::snprintf( blocked.m_files[ count ], blocked_plugins_t::max_file, "%s", file );
		blocked.m_count.store( count + 1, std::memory_order_release );

		return true;
	}

	void plugin_name( const char* file, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		out[ 0 ] = '\0';

		if( !file )
			return;

		// the last part of the path.
		const char* start = file;

		for( const char* at = file; *at; ++at ) {
			if( *at == '/' || *at == '\\' )
				start = at + 1;
		}

		// up to its extension, if it has one.
		const char* const dot    = std::strrchr( start, '.' );
		const std::size_t length = dot && dot != start ? static_cast< std::size_t >( dot - start )
		                                               : std::strlen( start );
		std::snprintf( out, size, "%.*s", static_cast< int >( length ), start );
	}

	void plugin_block_status( const blocked_plugins_t& blocked, bool hooked, const char* problem, char* out,
	                          std::size_t size ) noexcept {
		if( !out || !size )
			return;

		// nothing was blocked: is that because nothing can be?
		const std::size_t count = blocked.m_count.load( std::memory_order_acquire );
		if( !hooked && !count ) {
			std::snprintf( out, size, "not blocked, %s; a plugin that loads makes the run unverified",
			               problem ? problem : "waiting for the engine" );

			return;
		}

		// it can be, but there was no plugin.
		if( !count ) {
			std::snprintf( out, size, "blocked, none tried to load" );
			return;
		}

		// how many, then each one's name and file, as far as there is room.
		int written = std::snprintf( out, size, "blocked %u:", static_cast< unsigned >( count + blocked.m_dropped ) );

		for( std::size_t index = 0; index < count; ++index ) {
			if( written <= 0 || static_cast< std::size_t >( written ) >= size )
				return;

			char name[ 64 ];
			plugin_name( blocked.m_files[ index ], name, sizeof( name ) );
			written += std::snprintf( out + written, size - static_cast< std::size_t >( written ), "%s %s (%s)",
			                          index ? "," : "", name, blocked.m_files[ index ] );
		}
	}

	void report_plugin_block( Report& report, const blocked_plugins_t& blocked, bool hooked, const char* problem ) {
		// without a problem the engine never came by.
		const char* const missing = problem ? "unavailable" : "unknown";
		const std::size_t count   = blocked.m_count.load( std::memory_order_acquire ) + blocked.m_dropped;

		report.state( "server_plugin_block", hooked ? "installed" : missing );
		report.value( "blocked", static_cast< int >( count ) );
	}

	PluginBlock::PluginBlock( ) : SelfAdding{ "plugin_block", stage_t::start } {
	}

	PluginBlock::~PluginBlock( ) {
		remove( );
	}

	// without it the bridge's detection still marks a run with one.
	void PluginBlock::install( ) {
		// a test's client runs without the game.
		if( &client( ) != &g_client || wait_for_engine( ) )
			return;

		const char* const why     = m_why_not.load( std::memory_order_acquire );
		const std::string problem = why ? why : "the block couldn't start";

		client( ).require(
		    false,
		    ( "server plugins aren't blocked: " + problem + "; one that loads makes the run unverified" ).c_str( ) );
	}

	bool PluginBlock::wait_for_engine( ) {
		if( m_instance || hooked( ) )
			return false;

		m_why_not.store( nullptr, std::memory_order_release );
		m_instance = this;

		// the client starts before the engine. were the engine loaded already, its plugins may be in too,
		// and this would only keep out later ones.
		const Module engine{ sdk::module_files::engine };
		if( engine )
			return place( engine );

		// the watch can't be taken back, but does nothing once this is removed.
		if( !m_watching && !os::watch_library_loads( &library_loaded, nullptr ) ) {
			m_instance = nullptr;
			m_why_not.store( "module loads can't be watched", std::memory_order_release );

			return false;
		}

		m_watching = true;
		return true;
	}

	void PluginBlock::remove( ) {
		if( m_instance != this )
			return;

		m_LoadPlugin.remove( );
		m_instance = nullptr;
	}

	void PluginBlock::first_frame( ) {
		const std::size_t plugins = m_blocked.m_count.load( std::memory_order_acquire );

		if( !plugins )
			return;

		// each by name in the console.
		for( std::size_t index = 0; index < plugins; ++index )
			console_print( "[p2sr] server plugin %s wasn't loaded: the client keeps server plugins out\n",
			               m_blocked.m_files[ index ] );

		// one toast for all of them; the list holds only so many, the rest are counted.
		const std::size_t total = plugins + m_blocked.m_dropped;
		char              toast[ 160 ];

		if( total == 1 ) {
			char name[ 64 ];

			plugin_name( m_blocked.m_files[ 0 ], name, sizeof( name ) );
			std::snprintf( toast, sizeof( toast ),
			               "Blocked the server plugin %s: P2SR Client doesn't load other plugins", name );
		}
		else {
			std::snprintf( toast, sizeof( toast ), "Blocked %u server plugins: P2SR Client doesn't load other plugins",
			               static_cast< unsigned >( total ) );
		}

		ui( ).toast( toast, toast_t::warning );
	}

	std::string PluginBlock::status( ) const {
		char plugins[ 400 ];
		plugin_block_status( m_blocked, hooked( ), m_why_not.load( std::memory_order_acquire ), plugins,
		                     sizeof( plugins ) );

		return std::string{ "server plugins: " } + plugins;
	}

	void PluginBlock::report( Report& report ) const {
		report_plugin_block( report, m_blocked, hooked( ), m_why_not.load( std::memory_order_acquire ) );
	}

	void PluginBlock::library_loaded( const char* name, std::uintptr_t base, std::size_t, void* ) {
		PluginBlock* const instance = m_instance;
		if( !instance || instance->hooked( ) )
			return;

		if( std::strcmp( name, sdk::module_files::engine ) == 0 )
			instance->place( Module{ Address{ base } } );
	}

	bool PluginBlock::place( const Module& engine ) {
		// LoadPlugins' one call of LoadPlugin.
		const marked_code_t call = sdk::CServerPlugin::load_plugin_call.find( engine ).mark( 1 );
		if( !engine.contains( call.lead( ) ) ) {
			m_why_not.store( "the engine's plugin loader wasn't found", std::memory_order_release );
			return false;
		}

		if( !m_LoadPlugin.install_at_call< &LoadPlugin >( call ) ) {
			m_why_not.store( "the engine's plugin loader couldn't be patched", std::memory_order_release );
			return false;
		}

		return true;
	}

	bool PluginBlock::LoadPlugin( sdk::CServerPlugin*, const char* file ) {
		// without the block the engine is on its way out, and nothing should load then either.
		PluginBlock* const instance = m_instance;
		if( instance )
			add_blocked_plugin( instance->m_blocked, file );

		return false;
	}

}
