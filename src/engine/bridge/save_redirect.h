#pragma once

#include "filesystem/file_system.h"
#include "loaded_save.h"
#include "typed_hook.h"

#include <cstddef>

namespace p2sr {

	// the run saves: a single player run may start from the Vault save or the Container Ride save,
	// which the client bundles under these names in its own folder's saves/, never the game's save
	// folder. moving where a file lives changes no gameplay, so they work in run mode too.
	inline constexpr const char* vault_save_name{ "p2sr_vault" };
	inline constexpr const char* container_ride_save_name{ "p2sr_containerride" };

	// run_saves/<file> for a run save's file in the game's save folder
	// ("SAVE/<steam id>/<file>", either slash, any case, optionally after "//<path id>/").
	// false for every other name, or when it doesn't fit: the caller keeps the name.
	bool redirect_save_name( const char* name, const char* run_saves, char* out, std::size_t size ) noexcept;

	// keeps the client's run saves out of the game folder (docs/re/practice.md): these hooks on
	// the file system give it the same file in the client's own folder. every other name passes
	// through untouched. they run on any thread the file system is called on.
	class SaveRedirect {
	public:
		~SaveRedirect( );
		SaveRedirect( )                                = default;
		SaveRedirect( const SaveRedirect& )            = delete;
		SaveRedirect& operator=( const SaveRedirect& ) = delete;

		// run_saves is the folder they live in; it must be a search path of the file system
		// already, or it refuses to write there. false, with nothing hooked, when one of its
		// functions isn't the file system module's own any more.
		bool install( sdk::IFileSystem* file_system, const char* run_saves );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// the run save the level came from.
		static LoadedSave& loaded_save( ) noexcept {
			return m_loaded_save;
		}

		static constexpr std::size_t max_path{ 260 };

	private:
		// read on file system threads: the folder is written before the
		// hooks go in and never changes while they are in.
		static char m_run_saves[ max_path ];

		static inline LoadedSave m_loaded_save;

		static void* OpenEx( sdk::IFileSystem* files, const char* name, const char* options, unsigned flags,
		                     const char* path_id, char** resolved );
		static bool  RemoveFile( sdk::IFileSystem* files, const char* name, const char* path_id );
		static bool  RenameFile( sdk::IFileSystem* files, const char* old_name, const char* new_name,
		                         const char* path_id );
		static int   AsyncWrite( sdk::IFileSystem* files, const char* name, const void* source, int bytes,
		                         bool free_memory, bool append, void** control );

		static unsigned Size( sdk::IBaseFileSystem* files, const char* name, const char* path_id );
		static bool     FileExists( sdk::IBaseFileSystem* files, const char* name, const char* path_id );

		using open_ex_t     = void*( sdk::IFileSystem* files, const char* name, const char* options, unsigned flags,
                                 const char* path_id, char** resolved );
		using remove_t      = bool( sdk::IFileSystem* files, const char* name, const char* path_id );
		using rename_t      = bool( sdk::IFileSystem* files, const char* old_name, const char* new_name,
                               const char* path_id );
		using async_write_t = int( sdk::IFileSystem* files, const char* name, const void* source, int bytes,
		                           bool free_memory, bool append, void** control );

		static inline Hook< open_ex_t >     m_OpenEx;
		static inline Hook< remove_t >      m_RemoveFile;
		static inline Hook< rename_t >      m_RenameFile;
		static inline Hook< async_write_t > m_AsyncWrite;

		static inline Hook< unsigned( sdk::IBaseFileSystem* files, const char* name, const char* path_id ) > m_Size;
		static inline Hook< bool( sdk::IBaseFileSystem* files, const char* name, const char* path_id ) >     m_FileExists;

		// name itself, or its redirect written to buffer.
		static const char* redirected( const char* name, char ( &buffer )[ max_path ] ) noexcept;

		bool m_installed{ };
	};

}
