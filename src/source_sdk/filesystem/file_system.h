#pragma once

#include "interface.h"
#include "tier1/utl_containers.h"
#include "virtual.h"

namespace p2sr::sdk {

	// where in the search order a path or VPK goes.
	enum SearchPathAdd_t : int {
		PATH_ADD_TO_HEAD,
		PATH_ADD_TO_TAIL,
	};

	// the small file system that is part of the whole one. of its two Sizes, MSVC and GCC put a different one first.
	class IBaseFileSystem final : public Interface {
	public:
		union {
			Virtual< unsigned( const char* name, const char* path_id ), 6, 7 > Size;
			Virtual< bool( const char* name, const char* path_id ), 10 >       FileExists;
		};
	};
	static_assert( sizeof( IBaseFileSystem ) == 1, "nothing may stand before a Virtual" );

	// VFileSystem017, filesystem_stdio's file system (docs/re/practice.md, docs/re/modpacks.md). the engine only writes
	// under a search path, so the client adds its own folders as search paths before the engine writes there
	// (docs/re/engine_events.md, "Recording a demo to a path").
	class IFileSystem final : public Interface {
	public:
		static constexpr const char* version{ "VFileSystem017" };

		union {
			Virtual< void( const char* path, const char* path_id, SearchPathAdd_t add_type ), 10 > AddSearchPath;
			Virtual< bool( const char* path, const char* path_id ), 11 >                           RemoveSearchPath;

			// the folders of a path ID in their order, ";" between them. returns the text's length, longer than size when
			// it was cut.
			Virtual< int( const char* path_id, bool get_pack_files, char* path, int size ), 16 > GetSearchPath;

			Virtual< bool( const char* name, const char* path_id ), 18 >                           RemoveFile;
			Virtual< bool( const char* old_name, const char* new_name, const char* path_id ), 19 > RenameFile;

			// the handle every spelling of one file name shares.
			Virtual< void*( const char* name ), 39 > FindOrAddFileName;

			// waits for the queued asynchronous reads and writes of this priority and up.
			Virtual< void( int priority ), 44 > AsyncFinishAll;
			Virtual< bool( ), 47 >              AsyncSuspend;
			Virtual< bool( ), 48 >              AsyncResume;

			// what IBaseFileSystem's Open runs too.
			Virtual< void*( const char* name, const char* options, unsigned flags, const char* path_id, char** resolved ), 71 > OpenEx;

			// the write copies the name.
			Virtual< int( const char* name, const void* source, int bytes, bool free_memory, bool append, void** control ), 79 > AsyncWrite;

			// the list of VPKs that every relative open searches before any folder. base is the VPK's path without
			// "_dir.vpk".
			Virtual< void( const char* base, SearchPathAdd_t add_type ), 110 > AddVPKFile;
			Virtual< void( const char* base ), 111 >                           RemoveVPKFile;

			// adds the name of each VPK of that list, in its order. the texts are the caller's to free.
			Virtual< void( CUtlVector< CUtlString >& names ), 112 > GetVPKFileNames;
		};

		IBaseFileSystem* base( ) noexcept {
			return &field< IBaseFileSystem >( 4 );
		}
	};
	static_assert( sizeof( IFileSystem ) == 1, "nothing may stand before a Virtual" );

	// the IFileList the material system's ReloadFilesInList asks (docs/re/modpacks.md). it has no virtual
	// destructor, which would add a slot. the caller owns the list.
	class IFileList {
	public:
		virtual bool IsFileInList( const char* name ) = 0;
		virtual void Release( )                       = 0;

	protected:
		~IFileList( ) = default;
	};

	class FileList final : public IFileList {
	public:
		using contains_fn_t = bool ( * )( void* context, const char* name );

		FileList( contains_fn_t contains, void* context ) noexcept : m_contains{ contains }, m_context{ context } {
		}

		FileList( const FileList& )            = delete;
		FileList& operator=( const FileList& ) = delete;

		// slot 0: asked for every material's "materials/<name>.vmt" and every texture's "materials/<name>.vtf".
		bool IsFileInList( const char* name ) override {
			return name && m_contains( m_context, name );
		}

		// slot 1: the material system never calls it, and the caller owns the list.
		void Release( ) override {
		}

	private:
		contains_fn_t m_contains;
		void*         m_context;
	};

}
