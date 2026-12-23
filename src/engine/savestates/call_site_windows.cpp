// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see THIRD_PARTY_NOTICES.md for the full notice.
#include "call_site.h"

#include "abi.h"
#include "os.h"
#include "pattern.h"
#include "snapshot_memory.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdint>
#include <cstring>

namespace p2sr::savestates::call_site {

	namespace {

		enum class kind_t : std::uint8_t {
			api,     // a thin layer between the game and ntdll
			client,  // our own code
			tier0,   // the game's thread library, which only its modules call
			game,
			other,
			hooker,  // the Steam overlay's detours
		};

		// the modules seen so far, appended to only; an entry is visible once
		// m_ready is set.
		struct module_entry_t {
			std::uintptr_t   m_base;
			std::size_t      m_size;
			kind_t           m_kind;
			char             m_name[ 24 ];
			std::atomic_bool m_ready;
		};

		constexpr std::size_t max_modules{ 256 };
		module_entry_t        g_modules[ max_modules ];
		std::atomic< long >   g_module_count{ };
		char                  g_game_modules[ 1100 ]{ " " };  // lower case, space padded: " engine.dll client.dll "
		std::uintptr_t        g_client_base{ };

		bool game_module( const char* name ) noexcept {
			char key[ 40 ];
			if( std::strlen( name ) > 36 )
				return false;

			std::snprintf( key, sizeof( key ), " %s ", name );
			return std::strstr( g_game_modules, key ) != nullptr;
		}

		bool api_layer( const char* name ) noexcept {
			constexpr const char* layers[]{ "kernelbase.dll", "kernel32.dll", "apphelp.dll",
			                                "acgenral.dll",   "aclayers.dll", "acspecfc.dll" };
			for( const char* const layer : layers )
				if( !std::strcmp( name, layer ) )
					return true;

			return false;
		}

		kind_t kind_of( const char* name ) noexcept {
			if( !*name )
				return kind_t::other;

			if( api_layer( name ) )
				return kind_t::api;

			if( !std::strcmp( name, "gameoverlayrenderer.dll" ) )
				return kind_t::hooker;

			if( !std::strcmp( name, "tier0.dll" ) )
				return kind_t::tier0;

			return game_module( name ) ? kind_t::game : kind_t::other;
		}

		std::size_t known_modules( ) noexcept {
			return std::min( static_cast< std::size_t >( g_module_count.load( ) ), max_modules );
		}

		// a module seen before that stays loaded, so its range is all it takes: asking the OS about an address walks
		// the module's pages, which costs tens of microseconds in a large one.
		const module_entry_t* resident_at( std::uintptr_t address ) noexcept {
			for( std::size_t index = 0; index < known_modules( ); ++index ) {
				const module_entry_t& entry = g_modules[ index ];
				if( entry.m_ready.load( ) && entry.m_kind != kind_t::other && address - entry.m_base < entry.m_size )
					return &entry;
			}

			return nullptr;
		}

		const module_entry_t* known_at( std::uintptr_t base ) noexcept {
			for( std::size_t index = 0; index < known_modules( ); ++index )
				if( g_modules[ index ].m_ready.load( ) && g_modules[ index ].m_base == base )
					return &g_modules[ index ];

			return nullptr;
		}

		// null once there is no more room.
		const module_entry_t* remember( std::uintptr_t base, kind_t kind, const char* name ) noexcept {
			const long index = g_module_count.fetch_add( 1 );
			if( index >= static_cast< long >( max_modules ) )
				return nullptr;

			module_entry_t& entry = g_modules[ index ];
			entry.m_base          = base;
			entry.m_size          = kind == kind_t::other ? 0 : pattern::image_size( base );
			entry.m_kind          = kind;
			std::snprintf( entry.m_name, sizeof( entry.m_name ), "%s", name );
			entry.m_ready.store( true );

			return &entry;
		}

		kind_t classify( std::uintptr_t address, const char*& name ) noexcept {
			name                         = "";
			const module_entry_t* module = resident_at( address );

			// not one of those: ask the OS which it is.
			std::uintptr_t base = 0;
			if( !module ) {
				os::pages_t pages{ };
				if( !os::query_pages( reinterpret_cast< const void* >( address ), pages ) || !pages.m_image )
					return kind_t::other;

				base   = pages.m_allocation;
				module = known_at( base );
			}

			if( module ) {
				name = module->m_name;
				return module->m_kind;
			}

			// the first time: go by its name.
			char found[ 64 ]{ };
			os::image_name( base, found, sizeof( found ) );
			const kind_t kind = base == g_client_base ? kind_t::client : kind_of( found );
			if( const module_entry_t* const added = remember( base, kind, found ) )
				name = added->m_name;

			return kind;
		}

		// did a game module make the call, or one of the other kind given?
		bool called_by( kind_t also, char* owner, std::size_t size ) {
			void*             frames[ 24 ]{ };
			const std::size_t count   = os::capture_stack( frames, 24 );
			bool              leading = true;
			kind_t            previous{ kind_t::other };

			for( std::size_t index = 0; index < count; ++index ) {
				const char*  name{ };
				const kind_t kind = classify( reinterpret_cast< std::uintptr_t >( frames[ index ] ), name );

				// our frames at the top are the hook; one further down means the
				// client made the call.
				if( kind == kind_t::client ) {
					if( leading )
						continue;

					return false;
				}

				leading = false;

				if( kind == kind_t::api ) {
					previous = kind;
					continue;
				}

				// a detour frame forwards the game's call only when it called the
				// API layer itself; two in a row are the overlay's own call.
				if( kind == kind_t::hooker ) {
					if( previous != kind_t::api )
						return false;

					previous = kind;
					continue;
				}

				if( kind != kind_t::game && kind != also )
					return false;

				if( owner && size )
					std::snprintf( owner, size, "%s", name );

				return true;
			}

			return false;
		}

	}

	void set_game_modules( const char* modules ) {
		g_client_base = os::module_containing( reinterpret_cast< const void* >( &set_game_modules ) );
		char        list[ sizeof( g_game_modules ) ]{ };
		std::size_t length = 0;
		list[ length++ ]   = ' ';

		// in lower case, as image names are compared.
		for( const char* character = modules; *character && length + 2 < sizeof( list ); ++character ) {
			const char value = *character;
			list[ length++ ] = value >= 'A' && value <= 'Z' ? static_cast< char >( value + 32 ) : value;
		}

		// a space on both sides of every name.
		list[ length ] = ' ';
		std::memcpy( g_game_modules, list, sizeof( list ) );
	}

	P2SR_NOINLINE bool wait_object_caller( ) {
		return called_by( kind_t::tier0, nullptr, 0 );
	}

	P2SR_NOINLINE bool game_caller( char* owner, std::size_t size ) {
		return called_by( kind_t::game, owner, size );
	}

}
