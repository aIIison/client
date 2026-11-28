#pragma once

#include "interface.h"

namespace p2sr::sdk {

	// VFileSystem017, filesystem_stdio's file system. The engine only writes
	// under a search path, so the client adds its own folders as search paths
	// before the engine writes there (docs/re/engine_events.md, "Recording a
	// demo to a path").
	class IFileSystem final : public Interface {
	public:
		static constexpr const char* version{ "VFileSystem017" };
		static constexpr std::size_t add_search_path_slot{ 10 };
		static constexpr std::size_t remove_search_path_slot{ 11 };

		// at_tail: searched after every game folder, so the game's own files
		// always win.
		void AddSearchPath( const char* path, const char* path_id, bool at_tail ) {
			using function_t = void( P2SR_THISCALL* )( void*, const char*, const char*, int );
			invoke< add_search_path_slot, function_t >( path, path_id, at_tail ? 1 : 0 );
		}

		bool RemoveSearchPath( const char* path, const char* path_id ) {
			using function_t = bool( P2SR_THISCALL* )( void*, const char*, const char* );
			return invoke< remove_search_path_slot, function_t >( path, path_id );
		}
	};

}
