#pragma once

#include "engine_signatures.h"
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
			call_virtual< void, const char*, const char*, int >( this, add_search_path_slot, path, path_id,
			                                                     at_tail ? 1 : 0 );
		}

		bool RemoveSearchPath( const char* path, const char* path_id ) {
			return call_virtual< bool, const char*, const char* >( this, remove_search_path_slot, path, path_id );
		}

		// the VPK's path without "_dir.vpk" (docs/re/modpacks.md).
		void AddVPKFile( const char* base, int add_type ) {
			call_virtual< void, const char*, int >(
			    this, game::portal2_engine_signatures( ).file_system_add_vpk_file_slot, base, add_type );
		}

		void RemoveVPKFile( const char* base ) {
			call_virtual< void, const char* >(
			    this, game::portal2_engine_signatures( ).file_system_remove_vpk_file_slot, base );
		}

		void AsyncFinishAll( int priority ) {
			call_virtual< void, int >( this, game::portal2_engine_signatures( ).file_system_async_finish_all_slot,
			                           priority );
		}

		// the handle every spelling of one file name shares.
		void* FindOrAddFileName( const char* name ) {
			return call_virtual< void*, const char* >(
			    this, game::portal2_engine_signatures( ).file_system_find_or_add_file_name_slot, name );
		}

		bool AsyncSuspend( ) {
			return call_virtual< bool >( this, game::portal2_engine_signatures( ).file_system_async_suspend_slot );
		}

		bool AsyncResume( ) {
			return call_virtual< bool >( this, game::portal2_engine_signatures( ).file_system_async_resume_slot );
		}
	};

	// IFileList as the material system's ReloadFilesInList asks it:
	// IsFileInList (slot 0) for every material's "materials/<name>.vmt" and
	// every texture's "materials/<name>.vtf", then nothing else; Release
	// (slot 1) is never called by it (docs/re/modpacks.md). the caller owns
	// it, so Release does nothing. no virtual destructor, which would add a
	// slot; final, so nothing deletes it through a base.
	class FileList final {
	public:
		using contains_fn_t = bool ( * )( void* context, const char* name );

		FileList( contains_fn_t contains, void* context ) noexcept : m_contains{ contains }, m_context{ context } {
		}

		FileList( const FileList& )            = delete;
		FileList& operator=( const FileList& ) = delete;

		virtual bool IsFileInList( const char* name ) {
			return name && m_contains( m_context, name );
		}

		virtual void Release( ) {
		}

	private:
		contains_fn_t m_contains;
		void*         m_context;
	};

}
