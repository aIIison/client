#include "guards.h"

#include "call_site.h"
#include "os.h"
#include "page_array.h"
#include "patches.h"
#include "pin_set.h"
#include "return_address.h"
#include "steam/steam_api.h"

#include <cstring>
#include <mutex>

// adapted from ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see THIRD_PARTY_NOTICES.md).
namespace p2sr::savestates::guards::steam {

	// steam_api keeps pointers to the game's callback objects on its own heap. so
	// a load withdraws the registrations the savestate didn't have, and makes
	// the ones it had again (docs/re/savestates.md, "Guards").
	namespace {

		using register_fn_t    = decltype( &sdk::SteamAPI_RegisterCallback );
		using unregister_fn_t  = decltype( &sdk::SteamAPI_UnregisterCallback );
		using call_result_fn_t = decltype( &sdk::SteamAPI_RegisterCallResult );

		struct callback_t {
			sdk::CCallbackBase* m_object;
			int                 m_id;
		};

		struct call_result_t {
			sdk::CCallbackBase* m_object;
			std::uint64_t       m_call;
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

		bool listed( const callback_t* list, std::size_t count, sdk::CCallbackBase* object, int id ) {
			for( std::size_t index = 0; index < count; ++index )
				if( list[ index ].m_object == object && list[ index ].m_id == id )
					return true;

			return false;
		}

		std::size_t find_result( const call_result_t* list, std::size_t count, sdk::CCallbackBase* object, std::uint64_t call ) {
			for( std::size_t index = 0; index < count; ++index )
				if( list[ index ].m_object == object && list[ index ].m_call == call )
					return index;

			return count;
		}

		// a savestate leaves the client's own objects alone. a call of the client's runs on the game's stack, so the
		// one who made it is asked first.
		bool made_by_game( const void* caller ) {
			static const std::uintptr_t client = os::module_containing( reinterpret_cast< const void* >( &made_by_game ) );

			return os::module_containing( caller ) != client && call_site::game_caller( );
		}

		void register_callback( sdk::CCallbackBase* object, int id ) {
			reinterpret_cast< register_fn_t >( g_register.original( ) )( object, id );

			// steam_api registers objects of its own too.
			if( !object || !made_by_game( _ReturnAddress( ) ) )
				return;

			std::lock_guard< std::mutex > guard{ g_mutex };

			if( listed( g_callbacks, g_callback_count, object, id ) )
				return;

			if( g_callback_count < max_callbacks )
				g_callbacks[ g_callback_count++ ] = callback_t{ object, id };
			else
				g_overflow = true;
		}

		void unregister_callback( sdk::CCallbackBase* object ) {
			if( object && made_by_game( _ReturnAddress( ) ) ) {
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

		void register_result( sdk::CCallbackBase* object, std::uint64_t call ) {
			reinterpret_cast< call_result_fn_t >( g_register_result.original( ) )( object, call );

			if( !object || !made_by_game( _ReturnAddress( ) ) )
				return;

			// a full list forgets its oldest.
			std::lock_guard< std::mutex > guard{ g_mutex };
			if( g_result_count == max_call_results ) {
				--g_result_count;
				std::memmove( g_results, g_results + 1, g_result_count * sizeof( call_result_t ) );
			}

			g_results[ g_result_count++ ] = call_result_t{ object, call };
		}

		void unregister_result( sdk::CCallbackBase* object, std::uint64_t call ) {
			if( object && made_by_game( _ReturnAddress( ) ) ) {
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
		g_hooked = g_register.install( base, sdk::SteamAPI_RegisterCallback.name( ),
		                               reinterpret_cast< void* >( &register_callback ) ) &&
		           g_unregister.install( base, sdk::SteamAPI_UnregisterCallback.name( ),
		                                 reinterpret_cast< void* >( &unregister_callback ) ) &&
		           g_register_result.install( base, sdk::SteamAPI_RegisterCallResult.name( ),
		                                      reinterpret_cast< void* >( &register_result ) ) &&
		           g_unregister_result.install( base, sdk::SteamAPI_UnregisterCallResult.name( ),
		                                        reinterpret_cast< void* >( &unregister_result ) );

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
				if( !listed( saved.m_callbacks, saved.m_callback_count, callback.m_object, callback.m_id ) )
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
				if( !listed( g_callbacks, g_callback_count, callback.m_object, callback.m_id ) )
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
