// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "call_site.h"

#include "abi.h"
#include "os.h"
#include "snapshot_memory.h"

#include <atomic>
#include <cstdio>
#include <cstdint>
#include <cstring>

namespace p2sr::savestates::call_site {

	namespace {

		enum class kind_t : std::uint8_t {
			api,     // a thin layer between the game and ntdll
			client,  // our own code
			game,
			other,
			hooker,  // the Steam overlay's detours
		};

		// the modules seen so far, appended to only; an entry is visible once
		// m_ready is set.
		struct module_entry_t {
			std::uintptr_t   m_base;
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
			return !std::strcmp( name, "kernelbase.dll" ) || !std::strcmp( name, "kernel32.dll" ) ||
			       !std::strcmp( name, "apphelp.dll" ) || !std::strcmp( name, "acgenral.dll" ) ||
			       !std::strcmp( name, "aclayers.dll" ) || !std::strcmp( name, "acspecfc.dll" );
		}

		kind_t classify( std::uintptr_t address, const char*& name ) noexcept {
			name = "";
			os::pages_t pages{ };
			if( !os::query_pages( reinterpret_cast< const void* >( address ), pages ) || !pages.m_image )
				return kind_t::other;

			const std::uintptr_t base = pages.m_allocation;
			if( base == g_client_base )
				return kind_t::client;

			const long count = g_module_count.load( ) < static_cast< long >( max_modules )
			                       ? g_module_count.load( )
			                       : static_cast< long >( max_modules );
			for( long index = 0; index < count; ++index ) {
				if( g_modules[ index ].m_ready.load( ) && g_modules[ index ].m_base == base ) {
					name = g_modules[ index ].m_name;
					return g_modules[ index ].m_kind;
				}
			}

			char found[ 64 ]{ };
			os::image_name( base, found, sizeof( found ) );
			const kind_t kind = !found[ 0 ]                                        ? kind_t::other
			                    : api_layer( found )                               ? kind_t::api
			                    : !std::strcmp( found, "gameoverlayrenderer.dll" ) ? kind_t::hooker
			                    : game_module( found )                             ? kind_t::game
			                                                                       : kind_t::other;

			const long index = g_module_count.fetch_add( 1 );
			if( index < static_cast< long >( max_modules ) ) {
				module_entry_t& entry = g_modules[ index ];
				entry.m_base          = base;
				entry.m_kind          = kind;
				std::snprintf( entry.m_name, sizeof( entry.m_name ), "%s", found );
				entry.m_ready.store( true );
				name = entry.m_name;
			}

			return kind;
		}

	}

	void set_game_modules( const char* modules ) {
		g_client_base = os::module_containing( reinterpret_cast< const void* >( &set_game_modules ) );
		char        list[ sizeof( g_game_modules ) ]{ };
		std::size_t length = 0;
		list[ length++ ]   = ' ';

		for( const char* character = modules; *character && length + 2 < sizeof( list ); ++character ) {
			const char value = *character;
			list[ length++ ] = value >= 'A' && value <= 'Z' ? static_cast< char >( value + 32 ) : value;
		}

		list[ length ] = ' ';
		std::memcpy( g_game_modules, list, sizeof( list ) );
	}

	P2SR_NOINLINE bool game_caller( char* owner, std::size_t size ) {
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

			if( kind != kind_t::game )
				return false;

			if( owner && size )
				std::snprintf( owner, size, "%s", name );

			return true;
		}

		return false;
	}

}
