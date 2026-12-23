// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "guards.h"

#include "abi.h"
#include "call_site.h"
#include "os.h"
#include "page_array.h"
#include "patches.h"
#include "pin_set.h"

#include <cstring>
#include <mutex>

namespace p2sr::savestates::guards::steam {

	// the game gets Steam's notifications through CCallback and CCallResult
	// objects (in the arena or a module's data) it registers with steam_api,
	// which keeps the pointers on its own heap. a restore would leave it
	// with registrations the restored game doesn't know: an object
	// registered after the save is freed or reverted, and its notification
	// calls into garbage. so the game's own registrations are tracked, each
	// savestate records them, and around a restore the ones the restored
	// savestate didn't have are withdrawn (before the copy, while their
	// objects are intact) and the ones it had that were withdrawn since are
	// registered again (after it).
	namespace {

		// steam_api's flat exports, cdecl; a SteamAPICall_t is a uint64 by value.
		using register_fn_t    = void( P2SR_CDECL* )( void* object, int id );
		using unregister_fn_t  = void( P2SR_CDECL* )( void* object );
		using call_result_fn_t = void( P2SR_CDECL* )( void* object, std::uint64_t call );
		constexpr const char* exports[]{ "SteamAPI_RegisterCallback", "SteamAPI_UnregisterCallback",
		                                 "SteamAPI_RegisterCallResult", "SteamAPI_UnregisterCallResult" };

		struct callback_t {
			void* m_object;
			int   m_id;
		};

		struct call_result_t {
			void*         m_object;
			std::uint64_t m_call;
		};

		constexpr std::size_t max_callbacks{ 4096 };
		constexpr std::size_t max_call_results{ 1024 };

		function_hook_t g_register;
		function_hook_t g_unregister;
		function_hook_t g_register_result;
		function_hook_t g_unregister_result;
		bool            g_hooked{ };
		bool            g_overflow{ };
		std::mutex      g_mutex;

		// what the current timeline has registered. call results delivered by
		// steam_api never leave the list, so the oldest are forgotten when it
		// is full: they were delivered long ago, and withdrawing one is a no-op.
		callback_t    g_callbacks[ max_callbacks ]{ };
		std::size_t   g_callback_count{ };
		call_result_t g_results[ max_call_results ]{ };
		std::size_t   g_result_count{ };

		// the same, as each savestate saw it (pages of their own).
		struct slot_t {
			callback_t*    m_callbacks;
			std::size_t    m_callback_count;
			call_result_t* m_results;
			std::size_t    m_result_count;

			bool allocate( ) noexcept {
				if( !m_callbacks )
					m_callbacks = allocate_array< callback_t >( max_callbacks );

				if( !m_results )
					m_results = allocate_array< call_result_t >( max_call_results );

				return m_callbacks && m_results;
			}
		};

		slot_t        g_slots[ max_slots ]{ };
		callback_t    g_work_callbacks[ max_callbacks ]{ };
		call_result_t g_work_results[ max_call_results ]{ };

		bool has_callback( const callback_t* list, std::size_t count, void* object, int id ) {
			for( std::size_t index = 0; index < count; ++index )
				if( list[ index ].m_object == object && list[ index ].m_id == id )
					return true;

			return false;
		}

		std::size_t find_result( const call_result_t* list, std::size_t count, void* object, std::uint64_t call ) {
			for( std::size_t index = 0; index < count; ++index )
				if( list[ index ].m_object == object && list[ index ].m_call == call )
					return index;

			return count;
		}

		void P2SR_CDECL register_callback( void* object, int id ) {
			reinterpret_cast< register_fn_t >( g_register.original( ) )( object, id );

			// steam_api registers objects of its own too.
			if( !object || !call_site::game_caller( ) )
				return;

			std::lock_guard< std::mutex > guard{ g_mutex };

			if( has_callback( g_callbacks, g_callback_count, object, id ) )
				return;

			if( g_callback_count < max_callbacks )
				g_callbacks[ g_callback_count++ ] = callback_t{ object, id };
			else
				g_overflow = true;
		}

		void P2SR_CDECL unregister_callback( void* object ) {
			if( object && call_site::game_caller( ) ) {
				std::lock_guard< std::mutex > guard{ g_mutex };

				for( std::size_t index = 0; index < g_callback_count; ) {
					if( g_callbacks[ index ].m_object == object )
						g_callbacks[ index ] = g_callbacks[ --g_callback_count ];
					else
						++index;
				}
			}

			reinterpret_cast< unregister_fn_t >( g_unregister.original( ) )( object );
		}

		void P2SR_CDECL register_result( void* object, std::uint64_t call ) {
			reinterpret_cast< call_result_fn_t >( g_register_result.original( ) )( object, call );

			if( !object || !call_site::game_caller( ) )
				return;

			// a full list forgets its oldest.
			std::lock_guard< std::mutex > guard{ g_mutex };
			if( g_result_count == max_call_results ) {
				--g_result_count;
				std::memmove( g_results, g_results + 1, g_result_count * sizeof( call_result_t ) );
			}

			g_results[ g_result_count++ ] = call_result_t{ object, call };
		}

		void P2SR_CDECL unregister_result( void* object, std::uint64_t call ) {
			if( object && call_site::game_caller( ) ) {
				std::lock_guard< std::mutex > guard{ g_mutex };
				const std::size_t             index = find_result( g_results, g_result_count, object, call );
				if( index < g_result_count ) {
					--g_result_count;
					std::memmove( g_results + index, g_results + index + 1,
					              ( g_result_count - index ) * sizeof( call_result_t ) );
				}
			}

			reinterpret_cast< call_result_fn_t >( g_unregister_result.original( ) )( object, call );
		}

		bool valid( std::size_t slot ) {
			return g_hooked && slot < max_slots;
		}

	}

	bool hook( std::uintptr_t base ) {
		if( g_hooked )
			return true;

		// the hooks made so far only track; nothing acts until all are in.
		g_hooked = g_register.install( base, exports[ 0 ], reinterpret_cast< void* >( &register_callback ) ) &&
		           g_unregister.install( base, exports[ 1 ], reinterpret_cast< void* >( &unregister_callback ) ) &&
		           g_register_result.install( base, exports[ 2 ], reinterpret_cast< void* >( &register_result ) ) &&
		           g_unregister_result.install( base, exports[ 3 ], reinterpret_cast< void* >( &unregister_result ) );

		return g_hooked;
	}

	bool hooked( ) noexcept {
		return g_hooked && !g_overflow;
	}

	void on_save( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		slot_t& saved = g_slots[ slot ];
		if( !saved.allocate( ) ) {
			g_overflow = true;
			return;
		}

		std::lock_guard< std::mutex > guard{ g_mutex };
		std::memcpy( saved.m_callbacks, g_callbacks, g_callback_count * sizeof( callback_t ) );
		saved.m_callback_count = g_callback_count;
		std::memcpy( saved.m_results, g_results, g_result_count * sizeof( call_result_t ) );
		saved.m_result_count = g_result_count;
	}

	void before_restore( std::size_t slot ) {
		if( !valid( slot ) || !g_slots[ slot ].m_callbacks || !g_slots[ slot ].m_results )
			return;

		const slot_t& saved     = g_slots[ slot ];
		std::size_t   results   = 0;
		std::size_t   callbacks = 0;
		{
			std::lock_guard< std::mutex > guard{ g_mutex };

			// what the savestate didn't have.
			for( std::size_t index = 0; index < g_result_count; ++index ) {
				const call_result_t& result = g_results[ index ];
				if( find_result( saved.m_results, saved.m_result_count, result.m_object, result.m_call ) ==
				    saved.m_result_count )
					g_work_results[ results++ ] = result;
			}

			for( std::size_t index = 0; index < g_callback_count; ++index ) {
				const callback_t& callback = g_callbacks[ index ];
				if( !has_callback( saved.m_callbacks, saved.m_callback_count, callback.m_object, callback.m_id ) )
					g_work_callbacks[ callbacks++ ] = callback;
			}
		}

		// the objects still hold their current state, which steam_api reads to find them.
		for( std::size_t index = 0; index < results; ++index )
			reinterpret_cast< call_result_fn_t >( g_unregister_result.original( ) )( g_work_results[ index ].m_object,
			                                                                         g_work_results[ index ].m_call );

		for( std::size_t index = 0; index < callbacks; ++index )
			reinterpret_cast< unregister_fn_t >( g_unregister.original( ) )( g_work_callbacks[ index ].m_object );
	}

	void after_restore( std::size_t slot ) {
		if( !valid( slot ) || !g_slots[ slot ].m_callbacks || !g_slots[ slot ].m_results )
			return;

		const slot_t& saved = g_slots[ slot ];
		std::size_t   again = 0;
		{
			std::lock_guard< std::mutex > guard{ g_mutex };

			// what was withdrawn since the save.
			for( std::size_t index = 0; index < saved.m_callback_count; ++index ) {
				const callback_t& callback = saved.m_callbacks[ index ];
				if( !has_callback( g_callbacks, g_callback_count, callback.m_object, callback.m_id ) )
					g_work_callbacks[ again++ ] = callback;
			}

			// the lists are the savestate's now.
			std::memcpy( g_callbacks, saved.m_callbacks, saved.m_callback_count * sizeof( callback_t ) );
			g_callback_count = saved.m_callback_count;
			std::memcpy( g_results, saved.m_results, saved.m_result_count * sizeof( call_result_t ) );
			g_result_count = saved.m_result_count;
		}

		for( std::size_t index = 0; index < again; ++index )
			reinterpret_cast< register_fn_t >( g_register.original( ) )( g_work_callbacks[ index ].m_object,
			                                                             g_work_callbacks[ index ].m_id );
	}

	void on_drop( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		free_array( g_slots[ slot ].m_callbacks, max_callbacks );
		free_array( g_slots[ slot ].m_results, max_call_results );
		g_slots[ slot ] = slot_t{ };
	}

}
