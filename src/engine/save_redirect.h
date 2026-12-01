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

	// what every savestate's name starts with: the practice tools save and
	// load p2sr_savestate_<slot> through the game's own save and load (#208).
	inline constexpr const char* savestate_prefix{ "p2sr_savestate_" };

	// the redirected name for a file name the game's save or load passes to
	// the file system: folder/<file> when name is a savestate's file in the
	// game's save folder ("SAVE/<steam id>/p2sr_savestate_1.sav", either
	// slash, any case, any extension, optionally after a "//<path id>/"
	// prefix), true. false for every other name, and for a redirect that
	// doesn't fit in size: the caller keeps the name, so the game's own
	// saves, the level state files a save packs and every other file are
	// untouched.
	bool redirect_save_name( const char* name, const char* folder, char* out, std::size_t size ) noexcept;

	// keeps the client's savestates out of the game folder (#208,
	// docs/re/practice.md): the game's save and load name a savestate's
	// files after the game's save folder, and these hooks on the file
	// system's open, size, exists, rename, remove and asynchronous write
	// give the file system the same file in the client's own folder instead.
	// every other name passes through untouched. the hooks run on any thread
	// the file system is called on; while switched off they cost one relaxed
	// atomic load.
	class SaveRedirect {
	public:
		~SaveRedirect( );
		SaveRedirect( )                                = default;
		SaveRedirect( const SaveRedirect& )            = delete;
		SaveRedirect& operator=( const SaveRedirect& ) = delete;

		// folder is where savestates live; it must be a search path of the
		// file system already, or it refuses to write there. false, with
		// nothing hooked, when a slot is unknown on this OS or doesn't point
		// into the file system's module.
		bool install( sdk::IFileSystem* file_system, const game::engine_signatures_t& signatures, const char* folder );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// whether savestate names are redirected; off, they reach the game's
		// own save folder like any other save's.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		static constexpr std::size_t max_path{ 260 };

	private:
		using open_ex_fn_t     = void*(P2SR_THISCALL*)( void* self, const char* name, const char* options, unsigned flags, const char* path_id, char** resolved );
		using remove_fn_t      = bool( P2SR_THISCALL* )( void* self, const char* name, const char* path_id );
		using rename_fn_t      = bool( P2SR_THISCALL* )( void* self, const char* old_name, const char* new_name, const char* path_id );
		using async_write_fn_t = int( P2SR_THISCALL* )( void* self, const char* name, const void* source, int bytes, bool free_memory, bool append, void** control );
		using size_fn_t        = unsigned( P2SR_THISCALL* )( void* self, const char* name, const char* path_id );
		using exists_fn_t      = bool( P2SR_THISCALL* )( void* self, const char* name, const char* path_id );

		// read on file system threads: the folder is written before the
		// hooks go in and never changes while they are in.
		static std::atomic_bool m_enabled;
		static char             m_folder[ max_path ];

		// the originals outlive remove( ): when another tool hooked on top of
		// ours, our function stays in its chain and must keep forwarding.
		static std::atomic< open_ex_fn_t >     m_original_open_ex;
		static std::atomic< remove_fn_t >      m_original_remove;
		static std::atomic< rename_fn_t >      m_original_rename;
		static std::atomic< async_write_fn_t > m_original_async_write;
		static std::atomic< size_fn_t >        m_original_size;
		static std::atomic< exists_fn_t >      m_original_exists;

		static void* P2SR_THISCALL_HOOK    OpenEx( void* self P2SR_EDX, const char* name, const char* options, unsigned flags, const char* path_id, char** resolved );
		static bool P2SR_THISCALL_HOOK     RemoveFile( void* self P2SR_EDX, const char* name, const char* path_id );
		static bool P2SR_THISCALL_HOOK     RenameFile( void* self P2SR_EDX, const char* old_name, const char* new_name, const char* path_id );
		static int P2SR_THISCALL_HOOK      AsyncWrite( void* self P2SR_EDX, const char* name, const void* source, int bytes, bool free_memory, bool append, void** control );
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
