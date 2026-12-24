#pragma once

#include "engine/server_plugin.h"
#include "module.h"
#include "signature.h"
#include "typed_hook.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// CServerPlugin::LoadPlugins where it reads the "file" of an addons/*.vdf. [1: ] is its call of LoadPlugin with it.
	inline constexpr Signature load_plugin_call{
	    sdk::engine,
	    "6A 00 68 ? ? ? ? 8B CE E8 ? ? ? ? 85 C0 74 1A 68 ? ? ? ? 68 ? ? ? ? 8B CE E8 ? ? ? ? 8B 4D FC 50 [1: E8 ? ? ? "
	    "?]",
	    on_linux( "6A 00 68 ? ? ? ? 56 E8 ? ? ? ? 83 C4 10 85 C0 74 1F 83 EC 04 68 ? ? ? ? 68 ? ? ? ? 56 E8 ? ? ? ? 5A "
	              "59 50 57 [1: E8 ? ? ? ?]" ) };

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

	// keeps other server plugins, such as SourceAutoRecord, out of the game (docs/re/server_plugins.md): the call that
	// loads each addons/*.vdf is rewritten as soon as the engine is mapped, before its code runs. without the call
	// plugins load as before, and the engine bridge marks such a run unverified.
	class PluginBlock {
	public:
		PluginBlock( ) = default;
		~PluginBlock( );
		PluginBlock( const PluginBlock& )            = delete;
		PluginBlock& operator=( const PluginBlock& ) = delete;

		// call it before the engine loads: the call is rewritten once the engine is mapped, or at once when
		// it already is. false, with problem( ) saying why, when that fails or module loads can't be watched.
		bool install( );
		void remove( );

		// the call is rewritten: from here on no plugin loads.
		bool hooked( ) const noexcept {
			return m_LoadPlugin.installed( );
		}

		// why the block isn't in place. null while it is, or while it waits for the engine.
		const char* problem( ) const noexcept {
			return m_problem.load( std::memory_order_acquire );
		}

		const blocked_plugins_t& blocked( ) const noexcept {
			return m_blocked;
		}

	private:
		// lists the plugin instead of loading it, and the engine goes on to the next vdf.
		static bool LoadPlugin( sdk::CServerPlugin* plugins, const char* file );

		// a module was mapped. this runs under the loader lock.
		static void library_loaded( const char* name, std::uintptr_t base, std::size_t size, void* context );

		// rewrites the call in the mapped engine. false, with the problem set, when its signatures don't
		// match.
		bool place( const Module& engine );

		static PluginBlock*                                            m_instance;
		static inline Hook< bool( sdk::CServerPlugin*, const char* ) > m_LoadPlugin;

		blocked_plugins_t          m_blocked{ };
		std::atomic< const char* > m_problem{ };
		bool                       m_watching{ };
	};

}
