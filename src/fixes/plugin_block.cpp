#include "plugin_block.h"

#include "address.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "os.h"
#include "snapshot_memory.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace p2sr {

	PluginBlock* PluginBlock::m_instance{ };

	bool add_blocked_plugin( blocked_plugins_t& blocked, const char* file ) noexcept {
		if( !file || !file[ 0 ] )
			return false;

		const std::size_t count = blocked.m_count.load( std::memory_order_relaxed );
		for( std::size_t index = 0; index < count; ++index )
			if( std::strcmp( blocked.m_files[ index ], file ) == 0 )
				return true;

		if( count == blocked_plugins_t::max_plugins ) {
			++blocked.m_dropped;
			return true;
		}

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

		const char* start = file;
		for( const char* at = file; *at; ++at )
			if( *at == '/' || *at == '\\' )
				start = at + 1;
		const char* const dot    = std::strrchr( start, '.' );
		const std::size_t length = dot && dot != start ? static_cast< std::size_t >( dot - start ) : std::strlen( start );
		std::snprintf( out, size, "%.*s", static_cast< int >( length ), start );
	}

	void plugin_block_status( const blocked_plugins_t& blocked, bool hooked, const char* problem, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		const std::size_t count = blocked.m_count.load( std::memory_order_acquire );
		if( !hooked && !count ) {
			std::snprintf( out, size, "not blocked, %s; a plugin that loads makes the run unverified", problem ? problem : "waiting for the engine" );
			return;
		}

		if( !count ) {
			std::snprintf( out, size, "blocked, none tried to load" );
			return;
		}

		int written = std::snprintf( out, size, "blocked %u:", static_cast< unsigned >( count + blocked.m_dropped ) );
		for( std::size_t index = 0; index < count && written > 0 && static_cast< std::size_t >( written ) < size; ++index ) {
			char name[ 64 ];
			plugin_name( blocked.m_files[ index ], name, sizeof( name ) );
			written += std::snprintf( out + written, size - static_cast< std::size_t >( written ), "%s %s (%s)", index ? "," : "", name, blocked.m_files[ index ] );
		}
	}

	PluginBlock::~PluginBlock( ) {
		remove( );
	}

	bool PluginBlock::install( ) {
		if( m_instance || m_call.installed( ) )
			return false;

		const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
		if( !game.server_plugin_load_call || !game.server_plugin_load ) {
			m_problem.store( "its signatures aren't known on this OS yet", std::memory_order_release );
			return false;
		}

		m_problem.store( nullptr, std::memory_order_release );
		m_command_site = game.server_plugin_command_call != nullptr;
		m_instance     = this;
		// the core starts before the engine; were it already loaded, its
		// plugins may be in too, and the call only keeps out later loads.
		const Module engine{ game::portal2_engine_signatures( ).engine_module };
		if( engine )
			return place( engine );

		// the watch lasts for the process; once removed it does nothing.
		if( !m_watching && !os::watch_library_loads( &library_loaded, nullptr ) ) {
			m_instance = nullptr;
			m_problem.store( "module loads can't be watched", std::memory_order_release );
			return false;
		}

		m_watching = true;
		return true;
	}

	void PluginBlock::remove( ) {
		m_command.remove( );
		m_call.remove( );
		if( m_instance == this )
			m_instance = nullptr;
	}

	void PluginBlock::library_loaded( const char* name, std::uintptr_t base, std::size_t, void* ) {
		PluginBlock* const instance = m_instance;
		const char* const  engine   = game::portal2_engine_signatures( ).engine_module;
		if( !instance || instance->hooked( ) || !engine || std::strcmp( name, engine ) != 0 )
			return;

		instance->place( Module{ Address{ base } } );
	}

	namespace {
		// the call at signature + xref in the engine, when it is there and
		// calls LoadPlugin; empty otherwise.
		Address load_plugin_call( const Module& engine, const char* signature, std::ptrdiff_t xref, const char* load_plugin ) {
			const Address site   = engine.find( signature );
			const Address call   = site ? site.add( xref ) : Address{ };
			const Address target = call ? call.call_target( ) : Address{ };
			return call && engine.matches( target, load_plugin ) ? call : Address{ };
		}

		bool patch_call( CallSitePatch& patch, const Address& call, void* replacement ) {
			const std::uint8_t*               bytes = call.as< const std::uint8_t* >( );
			const std::vector< std::uint8_t > expected( bytes, bytes + 5 );
			return patch.install( call.as< void* >( ), expected, replacement );
		}
	}

	bool PluginBlock::place( const Module& engine ) {
		const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
		// LoadPlugins' call to LoadPlugin and, where the engine still has
		// plugin_load, the command's: each checked by its callee, and both
		// found before either is written.
		const Address vdfs    = load_plugin_call( engine, game.server_plugin_load_call, game.xref_server_plugin_load_call, game.server_plugin_load );
		const Address command = m_command_site ? load_plugin_call( engine, game.server_plugin_command_call, game.xref_server_plugin_command_call, game.server_plugin_load ) : Address{ };
		if( !vdfs || ( m_command_site && !command ) ) {
			m_problem.store( "the engine's plugin loader wasn't found", std::memory_order_release );
			return false;
		}

		void* const replacement = reinterpret_cast< void* >( &LoadPlugin );
		if( !patch_call( m_call, vdfs, replacement ) || ( m_command_site && !patch_call( m_command, command, replacement ) ) ) {
			m_call.remove( );
			m_problem.store( "the engine's plugin loader couldn't be patched", std::memory_order_release );
			return false;
		}

		return true;
	}

	bool P2SR_THISCALL_HOOK PluginBlock::LoadPlugin( void* P2SR_EDX, const char* file ) {
		// with the block removed the engine is going away; nothing loads.
		PluginBlock* const instance = m_instance;
		if( instance )
			add_blocked_plugin( instance->m_blocked, file );

		return false;
	}

}
