#pragma once

#include "abi.h"
#include "hook.h"
#include "module.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the server plugins the engine was kept from loading (#933): the file
	// each addons/*.vdf named, as the vdf wrote it, in the order they came.
	struct blocked_plugins_t {
		static constexpr std::size_t max_plugins{ 8 };
		static constexpr std::size_t max_file{ 160 };

		char                       m_files[ max_plugins ][ max_file ];
		std::atomic< std::size_t > m_count;
		std::size_t                m_dropped;  // blocked past the list's room
	};

	// list one more blocked plugin's file; one already listed counts once.
	// false when there was no file to list.
	bool add_blocked_plugin( blocked_plugins_t& blocked, const char* file ) noexcept;

	// the plugin a vdf's file names, as a player knows it: its last path
	// part without an extension ("addons/sar" and "addons\sar.dll" are both
	// "sar").
	void plugin_name( const char* file, char* out, std::size_t size ) noexcept;

	// the p2sr_status text: what was blocked, or why nothing can be.
	void plugin_block_status( const blocked_plugins_t& blocked, bool hooked, const char* problem, char* out, std::size_t size ) noexcept;

	// keeps other server plugins (SourceAutoRecord and the like) out of the
	// game (#933, docs/re/server_plugins.md). the engine loads every plugin
	// an addons/*.vdf names while it starts, in CServerPlugin::LoadPlugins;
	// that call is rewritten when the engine is mapped, before any of its
	// code runs, so LoadPlugin never runs and no plugin module is loaded.
	// on Linux the plugin_load command's call to it is rewritten too (#942).
	// the client and its mods aren't server plugins and load as before.
	// fails closed: without the call the engine loads plugins as before, and
	// the engine bridge's detection marks such a run unverified.
	class PluginBlock {
	public:
		PluginBlock( ) = default;
		~PluginBlock( );
		PluginBlock( const PluginBlock& )            = delete;
		PluginBlock& operator=( const PluginBlock& ) = delete;

		// before the engine loads: the call is rewritten once engine.dll is
		// mapped (at once, when it already is). false, with problem( ) saying
		// why, when this OS has no signatures or can't report module loads.
		bool install( );
		void remove( );

		// every call is rewritten: from here on no plugin loads.
		bool hooked( ) const noexcept {
			return m_call.installed( ) && ( !m_command_site || m_command.installed( ) );
		}

		// why the block isn't in place; null while it is, or is waiting
		// for the engine.
		const char* problem( ) const noexcept {
			return m_problem.load( std::memory_order_acquire );
		}

		const blocked_plugins_t& blocked( ) const noexcept {
			return m_blocked;
		}

	private:
		// CServerPlugin::LoadPlugin( file ) in place: the plugin is listed,
		// never loaded, and the engine goes on to the next vdf.
		static bool P2SR_THISCALL_HOOK LoadPlugin( void* handler P2SR_EDX, const char* file );

		// os::watch_library_loads: a module was mapped, under the loader lock.
		static void library_loaded( const char* name, std::uintptr_t base, std::size_t size, void* context );

		// rewrite the calls in the mapped engine; false (with problem set,
		// and nothing written) when their signatures don't match.
		bool place( const Module& engine );

		static PluginBlock* m_instance;

		CallSitePatch              m_call;
		CallSitePatch              m_command;       // plugin_load's call (Linux)
		bool                       m_command_site{ };  // this OS has that call
		blocked_plugins_t          m_blocked{ };
		std::atomic< const char* > m_problem{ };
		bool                       m_watching{ };
	};

}
