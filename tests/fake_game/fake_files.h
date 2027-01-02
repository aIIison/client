#pragma once

#include "abi.h"
#include "filesystem/file_system.h"

#include <string>
#include <utility>

namespace p2sr::tests {
	// the game's file system, as far as the search paths use it: what was added and taken out, in order.
	struct fake_files_t {
		void** m_vtable{ m_methods };
		void*  m_methods[ 12 ]{ };

		static inline std::string m_log;

		fake_files_t( ) {
			m_methods[ 10 ] = reinterpret_cast< void* >( &AddSearchPath );
			m_methods[ 11 ] = reinterpret_cast< void* >( &RemoveSearchPath );
		}

		fake_files_t( const fake_files_t& )            = delete;
		fake_files_t& operator=( const fake_files_t& ) = delete;

		sdk::IFileSystem* files( ) noexcept {
			return reinterpret_cast< sdk::IFileSystem* >( this );
		}

		// what was logged since the last call.
		static std::string log( ) {
			return std::exchange( m_log, { } );
		}

		static void __fastcall AddSearchPath( void*, __edx, const char* path, const char* id, sdk::SearchPathAdd_t place ) {
			m_log += std::string{ place == sdk::PATH_ADD_TO_TAIL ? "+" : "head " } + path + ' ' + id + ';';
		}

		static bool __fastcall RemoveSearchPath( void*, __edx, const char* path, const char* id ) {
			m_log += std::string{ "-" } + path + ' ' + id + ';';
			return true;
		}
	};
}
