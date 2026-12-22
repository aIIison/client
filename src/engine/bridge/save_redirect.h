#pragma once

#include "abi.h"
#include "hook.h"

#include <atomic>
#include <cstddef>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	namespace sdk {
		class IFileSystem;
	}

	// the run saves: a single player run may start from the Vault
	// save or the Container Ride save, which the client bundles under these
	// names in its own folder's saves/, never the game's save folder. moving
	// where a file lives changes no gameplay, so they work in run mode too.
	inline constexpr const char* vault_save_name{ "p2sr_vault" };
	inline constexpr const char* container_ride_save_name{ "p2sr_containerride" };

	// the redirected name for a file name the game's save or load passes to
	// the file system, when name is a run save's file in the game's save
	// folder ("SAVE/<steam id>/<file>", either slash, any case, optionally
	// after a "//<path id>/" prefix, <file> vault_save_name or
	// container_ride_save_name, then an extension or nothing):
	// run_saves/<file>, true. false for every other name, for a null or
	// empty run_saves and for a redirect that doesn't fit in size: the
	// caller keeps the name, so the game's own saves (its vault.sav too),
	// the level state files a save packs and every other file are untouched.
	bool redirect_save_name( const char* name, const char* run_saves, char* out, std::size_t size ) noexcept;

	// keeps the client's run saves out of the game folder (docs/re/practice.md): the game's save and load name their
	// files after the game's save folder, and these hooks on the file
	// system's open, size, exists, rename, remove and asynchronous write
	// give the file system the same file in the client's own folder
	// instead. every other name passes through untouched. the hooks run on
	// any thread the file system is called on.
	class SaveRedirect {
	public:
		~SaveRedirect( );
		SaveRedirect( )                                = default;
		SaveRedirect( const SaveRedirect& )            = delete;
		SaveRedirect& operator=( const SaveRedirect& ) = delete;

		// run_saves is the folder they live in; it must be a search path
		// of the file system already, or it refuses to write there. false,
		// with nothing hooked, when a slot is unknown on this OS or doesn't point
		// into the file system's module.
		bool install( sdk::IFileSystem* file_system, const game::engine_signatures_t& signatures,
		              const char* run_saves );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		static constexpr std::size_t max_path{ 260 };

	private:
		using open_ex_fn_t = void*(P2SR_THISCALL*)( void* self, const char* name, const char* options, unsigned flags,
		                                            const char* path_id, char** resolved );
		using remove_fn_t  = bool( P2SR_THISCALL* )( void* self, const char* name, const char* path_id );
		using rename_fn_t  = bool( P2SR_THISCALL* )( void* self, const char* old_name, const char* new_name,
                                                    const char* path_id );
		using async_write_fn_t = int( P2SR_THISCALL* )( void* self, const char* name, const void* source, int bytes,
		                                                bool free_memory, bool append, void** control );
		using size_fn_t        = unsigned( P2SR_THISCALL* )( void* self, const char* name, const char* path_id );
		using exists_fn_t      = bool( P2SR_THISCALL* )( void* self, const char* name, const char* path_id );

		// read on file system threads: the folder is written before the
		// hooks go in and never changes while they are in.
		static char m_run_saves[ max_path ];

		// the originals outlive remove( ): when another tool hooked on top of
		// ours, our function stays in its chain and must keep forwarding.
		static std::atomic< open_ex_fn_t >     m_original_open_ex;
		static std::atomic< remove_fn_t >      m_original_remove;
		static std::atomic< rename_fn_t >      m_original_rename;
		static std::atomic< async_write_fn_t > m_original_async_write;
		static std::atomic< size_fn_t >        m_original_size;
		static std::atomic< exists_fn_t >      m_original_exists;

		static void* P2SR_THISCALL_HOOK OpenEx( void* self P2SR_EDX, const char* name, const char* options,
		                                        unsigned flags, const char* path_id, char** resolved );
		static bool P2SR_THISCALL_HOOK  RemoveFile( void* self P2SR_EDX, const char* name, const char* path_id );
		static bool P2SR_THISCALL_HOOK  RenameFile( void* self P2SR_EDX, const char* old_name, const char* new_name,
		                                            const char* path_id );
		static int P2SR_THISCALL_HOOK AsyncWrite( void* self P2SR_EDX, const char* name, const void* source, int bytes,
		                                          bool free_memory, bool append, void** control );
		static unsigned P2SR_THISCALL_HOOK Size( void* self P2SR_EDX, const char* name, const char* path_id );
		static bool P2SR_THISCALL_HOOK     FileExists( void* self P2SR_EDX, const char* name, const char* path_id );

		// name itself, or its redirect written to buffer.
		static const char* redirected( const char* name, char ( &buffer )[ max_path ] ) noexcept;

		VmtHook m_open_ex;
		VmtHook m_remove;
		VmtHook m_rename;
		VmtHook m_async_write;
		VmtHook m_size;
		VmtHook m_exists;
		bool    m_installed{ };
	};

}
