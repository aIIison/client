#pragma once

#include "component.h"
#include "engine/server_plugin.h"
#include "module.h"
#include "typed_hook.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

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

	// the state of the block, for the demos: whether it is there, and how many plugins it kept out, never which.
	void report_plugin_block( Report& report, const blocked_plugins_t& blocked, bool hooked, const char* problem );

	// keeps other server plugins, such as SourceAutoRecord, out of the game (docs/re/server_plugins.md): the call that
	// loads each addons/*.vdf is rewritten as soon as the engine is mapped, before its code runs. without the call
	// plugins load as before, and the engine bridge marks such a run unverified.
	class PluginBlock : public SelfAdding< PluginBlock, Component > {
	public:
		PluginBlock( );
		~PluginBlock( ) override;

		void install( ) override;
		void remove( ) override;

		// tells the player what it kept out.
		void        first_frame( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// the call is rewritten: from here on no plugin loads.
		bool hooked( ) const noexcept {
			return m_LoadPlugin.installed( );
		}

	private:
		// before the engine loads: the call is rewritten once the engine is mapped, or at once when it already is.
		// false, with m_why_not, when that fails or module loads can't be watched.
		bool wait_for_engine( );

		// lists the plugin instead of loading it, and the engine goes on to the next vdf.
		static bool LoadPlugin( sdk::CServerPlugin* plugins, const char* file );

		// a module was mapped. this runs under the loader lock.
		static void library_loaded( const char* name, std::uintptr_t base, std::size_t size, void* context );

		// rewrites the call in the mapped engine. false, with m_why_not, when it isn't found or can't be patched.
		bool place( const Module& engine );

		static PluginBlock*                                            m_instance;
		static inline Hook< bool( sdk::CServerPlugin*, const char* ) > m_LoadPlugin;

		blocked_plugins_t          m_blocked{ };
		std::atomic< const char* > m_why_not{ };  // null while the call is rewritten, or waits for the engine
		bool                       m_watching{ };
	};

}
