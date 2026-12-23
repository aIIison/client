#pragma once

#include "abi.h"
#include "hook.h"
#include "module.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the server plugins the engine was kept from loading: the file each addons/*.vdf named, as written
	// there, in the order they came.
	struct blocked_plugins_t {
		static constexpr std::size_t max_plugins{ 8 };
		static constexpr std::size_t max_file{ 160 };

		char                       m_files[ max_plugins ][ max_file ];
		std::atomic< std::size_t > m_count;
		std::size_t                m_dropped;  // blocked past the list's room
	};

	// lists one more blocked plugin's file. one that is listed already counts once. false without a file.
	bool add_blocked_plugin( blocked_plugins_t& blocked, const char* file ) noexcept;

	// the plugin as a player knows it: the last part of the path without its extension, so "addons/sar" and
	// "addons\sar.dll" are both "sar".
	void plugin_name( const char* file, char* out, std::size_t size ) noexcept;

	// the p2sr_status text: what was blocked, or why nothing can be.
	void plugin_block_status( const blocked_plugins_t& blocked, bool hooked, const char* problem, char* out,
	                          std::size_t size ) noexcept;

	// keeps other server plugins, such as SourceAutoRecord, out of the game (docs/re/server_plugins.md). as
	// the engine starts, CServerPlugin::LoadPlugins loads the one each addons/*.vdf names. that call is
	// rewritten as soon as the engine is mapped, before its code runs, so no plugin module ever loads. the
	// client and its mods aren't server plugins. without the call the engine loads plugins as before, and
	// the engine bridge marks such a run unverified.
	class PluginBlock {
	public:
		PluginBlock( ) = default;
		~PluginBlock( );
		PluginBlock( const PluginBlock& )            = delete;
		PluginBlock& operator=( const PluginBlock& ) = delete;

		// call it before the engine loads: the call is rewritten once the engine is mapped, or at once when
		// it already is. false, with problem( ) saying why, when this OS has no signatures or can't report
		// module loads.
		bool install( );
		void remove( );

		// the call is rewritten: from here on no plugin loads.
		bool hooked( ) const noexcept {
			return m_call.installed( );
		}

		// why the block isn't in place. null while it is, or while it waits for the engine.
		const char* problem( ) const noexcept {
			return m_problem.load( std::memory_order_acquire );
		}

		const blocked_plugins_t& blocked( ) const noexcept {
			return m_blocked;
		}

	private:
		// stands in for CServerPlugin::LoadPlugin( file ): it lists the plugin instead of loading it, and
		// the engine goes on to the next vdf.
		static bool P2SR_THISCALL_HOOK LoadPlugin( void* handler P2SR_EDX, const char* file );

		// a module was mapped. this runs under the loader lock.
		static void library_loaded( const char* name, std::uintptr_t base, std::size_t size, void* context );

		// rewrites the call in the mapped engine. false, with the problem set, when its signatures don't
		// match.
		bool place( const Module& engine );

		static PluginBlock* m_instance;

		CallSitePatch              m_call;
		blocked_plugins_t          m_blocked{ };
		std::atomic< const char* > m_problem{ };
		bool                       m_watching{ };
	};

}
