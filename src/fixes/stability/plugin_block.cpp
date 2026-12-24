#include "plugin_block.h"

#include "address.h"
#include "engine_signatures.h"
#include "os.h"
#include "snapshot_memory.h"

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

	PluginBlock::~PluginBlock( ) {
		remove( );
	}

	bool PluginBlock::install( ) {
		if( m_instance || hooked( ) )
			return false;

		m_problem.store( nullptr, std::memory_order_release );
		m_instance = this;

		// the client starts before the engine. were the engine loaded already, its plugins may be in too,
		// and this would only keep out later ones.
		const Module engine{ game::portal2_engine_signatures( ).engine_module };
		if( engine )
			return place( engine );

		// the watch can't be taken back, but does nothing once this is removed.
		if( !m_watching && !os::watch_library_loads( &library_loaded, nullptr ) ) {
			m_instance = nullptr;
			m_problem.store( "module loads can't be watched", std::memory_order_release );

			return false;
		}

		m_watching = true;
		return true;
	}

	void PluginBlock::remove( ) {
		m_LoadPlugin.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void PluginBlock::library_loaded( const char* name, std::uintptr_t base, std::size_t, void* ) {
		PluginBlock* const instance = m_instance;
		const char* const  engine   = game::portal2_engine_signatures( ).engine_module;
		if( !instance || instance->hooked( ) )
			return;

		if( !engine || std::strcmp( name, engine ) != 0 )
			return;

		instance->place( Module{ Address{ base } } );
	}

	bool PluginBlock::place( const Module& engine ) {
		// LoadPlugins' one call, which has to go to LoadPlugin.
		const marked_code_t call = load_plugin_call.find( engine ).mark( 1 );
		if( !sdk::CServerPlugin::LoadPlugin.signature( ).fits( call.lead( ), engine ) ) {
			m_problem.store( "the engine's plugin loader wasn't found", std::memory_order_release );
			return false;
		}

		if( !m_LoadPlugin.install_at_call< &LoadPlugin >( call ) ) {
			m_problem.store( "the engine's plugin loader couldn't be patched", std::memory_order_release );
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
