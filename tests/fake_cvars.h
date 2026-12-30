#pragma once

#include "abi.h"
#include "tier1/convar.h"
#include "vstdlib/cvar.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace p2sr::tests {
	// a stand-in for the engine's ICvar: slots 9, 10 and 13 (RegisterConCommand,
	// UnregisterConCommand, FindCommandBase) over a list, and listdemo, whose
	// command VMT the registry borrows.
	struct fake_cvar_t {
		void**                                            m_vmt;
		static inline std::vector< sdk::ConCommandBase* > m_registered;
		static inline sdk::ConCommandBase                 m_listdemo{ "listdemo", "", 0 };
		static inline void*                               m_fake_vmt[ 1 ]{ };

		static void __fastcall Register( void*, __edx, void* command ) {
			m_registered.push_back( static_cast< sdk::ConCommandBase* >( command ) );
		}

		static void __fastcall Unregister( void*, __edx, void* command ) {
			m_registered.erase( std::remove( m_registered.begin( ), m_registered.end( ), command ), m_registered.end( ) );
		}

		static void* __fastcall Find( void*, __edx, const char* name ) {
			if( std::strcmp( name, "listdemo" ) == 0 )
				return &m_listdemo;

			for( sdk::ConCommandBase* command : m_registered ) {
				if( std::strcmp( command->m_pszName, name ) == 0 )
					return command;
			}

			return nullptr;
		}

		// an engine that has only listdemo.
		static sdk::ICvar* start( ) {
			static void*       table[ 14 ]{ };
			static fake_cvar_t engine{ table };

			table[ 9 ]       = reinterpret_cast< void* >( &Register );
			table[ 10 ]      = reinterpret_cast< void* >( &Unregister );
			table[ 13 ]      = reinterpret_cast< void* >( &Find );
			m_listdemo.m_vmt = m_fake_vmt;
			m_registered.clear( );

			return reinterpret_cast< sdk::ICvar* >( &engine );
		}
	};

	// one of its variables, with that value and those flags.
	inline sdk::ConVar fake_variable( const char* name, float value, int flags ) {
		return { { name, "", flags }, nullptr, nullptr, nullptr, nullptr, 0, value, static_cast< int >( value ) };
	}
}
