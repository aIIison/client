#include "save_redirect.h"

#include "address.h"
#include "engine_signatures.h"
#include "interfaces/filesystem.h"
#include "module.h"
#include "text.h"
#include "vmt.h"

#include <cstdio>
#include <cstring>

namespace p2sr {
	std::atomic_bool SaveRedirect::m_savestates_enabled{ };
	char             SaveRedirect::m_savestates[ SaveRedirect::max_path ]{ };
	char             SaveRedirect::m_run_saves[ SaveRedirect::max_path ]{ };

	std::atomic< SaveRedirect::open_ex_fn_t >     SaveRedirect::m_original_open_ex{ };
	std::atomic< SaveRedirect::remove_fn_t >      SaveRedirect::m_original_remove{ };
	std::atomic< SaveRedirect::rename_fn_t >      SaveRedirect::m_original_rename{ };
	std::atomic< SaveRedirect::async_write_fn_t > SaveRedirect::m_original_async_write{ };
	std::atomic< SaveRedirect::size_fn_t >        SaveRedirect::m_original_size{ };
	std::atomic< SaveRedirect::exists_fn_t >      SaveRedirect::m_original_exists{ };

	namespace {
		bool separator( char value ) noexcept {
			return value == '/' || value == '\\';
		}

		bool digit( char value ) noexcept {
			return value >= '0' && value <= '9';
		}

		// the part of text up to its first separator, or its end.
		const char* component_end( const char* text ) noexcept {
			while( *text && !separator( *text ) )
				++text;
			return text;
		}

		bool starts_without_case( const char* text, const char* prefix ) noexcept {
			for( ; *prefix; ++text, ++prefix ) {
				if( lowercase( *text ) != lowercase( *prefix ) )
					return false;
			}
			return true;
		}

		// file is save's: its name, then an extension or nothing.
		bool file_of_save( const char* file, const char* save ) noexcept {
			const std::size_t length = std::strlen( save );
			return starts_without_case( file, save ) && ( !file[ length ] || file[ length ] == '.' );
		}

		bool set( const char* folder ) noexcept {
			return folder && folder[ 0 ];
		}
	}

	bool redirect_save_name( const char* name, const char* savestates, const char* run_saves, char* out, std::size_t size ) noexcept {
		if( !name || !out || !size || ( !set( savestates ) && !set( run_saves ) ) )
			return false;

		// "//<path id>/" in front, as some of the save code writes its names.
		if( separator( name[ 0 ] ) && separator( name[ 1 ] ) ) {
			name = component_end( name + 2 );
			if( !*name )
				return false;
			++name;
		}

		// the game's save folder: SAVE/, then the Steam ID's folder when the
		// game runs with one (docs/re/practice.md).
		if( !starts_without_case( name, "save" ) || !separator( name[ 4 ] ) )
			return false;

		const char* file = name + 5;
		const char* end  = component_end( file );
		if( *end ) {
			for( const char* character = file; character != end; ++character ) {
				if( !digit( *character ) )
					return false;
			}
			if( end == file )
				return false;
			file = end + 1;
		}
		if( *component_end( file ) )
			return false;

		const char* folder = nullptr;
		if( starts_without_case( file, savestate_prefix ) )
			folder = savestates;
		else if( file_of_save( file, vault_save_name ) || file_of_save( file, container_ride_save_name ) )
			folder = run_saves;
		if( !set( folder ) )
			return false;

		const int written = std::snprintf( out, size, "%s/%s", folder, file );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	SaveRedirect::~SaveRedirect( ) {
		remove( );
	}

	bool SaveRedirect::install( sdk::IFileSystem* file_system, const game::engine_signatures_t& signatures, const char* savestates, const char* run_saves ) {
		remove( );
		// the redirected name is a folder plus a save's file name.
		if( !file_system || !signatures.file_system_open_ex_slot || !set( savestates ) || !set( run_saves ) || std::strlen( savestates ) + 64 > max_path ||
		    std::strlen( run_saves ) + 64 > max_path )
			return false;

		// every slot must still point into the file system's own module: an
		// unknown build fails closed instead of hooking something else.
		const Module module = Module::containing( file_system );
		void*        base   = Address{ file_system }.add( signatures.file_system_base_offset ).as< void* >( );
		void**       slots[]{
            vmt_slot( file_system, signatures.file_system_open_ex_slot ),
            vmt_slot( file_system, signatures.file_system_remove_file_slot ),
            vmt_slot( file_system, signatures.file_system_rename_file_slot ),
            vmt_slot( file_system, signatures.file_system_async_write_slot ),
            vmt_slot( base, signatures.base_file_system_size_slot ),
            vmt_slot( base, signatures.base_file_system_file_exists_slot ),
        };
		for( void** slot : slots ) {
			if( !slot || !module.contains( Address{ slot } ) || !module.contains( Address{ *slot } ) )
				return false;
		}

		copy_text( m_savestates, savestates );
		copy_text( m_run_saves, run_saves );
		m_original_open_ex.store( reinterpret_cast< open_ex_fn_t >( *slots[ 0 ] ), std::memory_order_release );
		m_original_remove.store( reinterpret_cast< remove_fn_t >( *slots[ 1 ] ), std::memory_order_release );
		m_original_rename.store( reinterpret_cast< rename_fn_t >( *slots[ 2 ] ), std::memory_order_release );
		m_original_async_write.store( reinterpret_cast< async_write_fn_t >( *slots[ 3 ] ), std::memory_order_release );
		m_original_size.store( reinterpret_cast< size_fn_t >( *slots[ 4 ] ), std::memory_order_release );
		m_original_exists.store( reinterpret_cast< exists_fn_t >( *slots[ 5 ] ), std::memory_order_release );
		// all or nothing: remove( ) takes out whichever went in.
		m_installed = true;
		if( !m_open_ex.install( slots[ 0 ], reinterpret_cast< void* >( &OpenEx ) ) || !m_remove.install( slots[ 1 ], reinterpret_cast< void* >( &RemoveFile ) ) ||
		    !m_rename.install( slots[ 2 ], reinterpret_cast< void* >( &RenameFile ) ) || !m_async_write.install( slots[ 3 ], reinterpret_cast< void* >( &AsyncWrite ) ) ||
		    !m_size.install( slots[ 4 ], reinterpret_cast< void* >( &Size ) ) || !m_exists.install( slots[ 5 ], reinterpret_cast< void* >( &FileExists ) ) ) {
			remove( );
			return false;
		}

		return true;
	}

	void SaveRedirect::remove( ) {
		if( !m_installed )
			return;

		m_savestates_enabled.store( false, std::memory_order_relaxed );
		m_exists.remove( );
		m_size.remove( );
		m_async_write.remove( );
		m_rename.remove( );
		m_remove.remove( );
		m_open_ex.remove( );
		m_installed = false;
	}

	// run saves always; savestates only while their row is on.
	const char* SaveRedirect::redirected( const char* name, char ( &buffer )[ max_path ] ) noexcept {
		const char* savestates = m_savestates_enabled.load( std::memory_order_relaxed ) ? m_savestates : nullptr;
		return redirect_save_name( name, savestates, m_run_saves, buffer, sizeof( buffer ) ) ? buffer : name;
	}

	// every open: IBaseFileSystem::Open forwards here too (docs/re/practice.md).
	void* P2SR_THISCALL_HOOK SaveRedirect::OpenEx( void* self P2SR_EDX, const char* name, const char* options, unsigned flags, const char* path_id, char** resolved ) {
		char buffer[ max_path ];
		return m_original_open_ex.load( std::memory_order_acquire )( self, redirected( name, buffer ), options, flags, path_id, resolved );
	}

	bool P2SR_THISCALL_HOOK SaveRedirect::RemoveFile( void* self P2SR_EDX, const char* name, const char* path_id ) {
		char buffer[ max_path ];
		return m_original_remove.load( std::memory_order_acquire )( self, redirected( name, buffer ), path_id );
	}

	bool P2SR_THISCALL_HOOK SaveRedirect::RenameFile( void* self P2SR_EDX, const char* old_name, const char* new_name, const char* path_id ) {
		char old_buffer[ max_path ], new_buffer[ max_path ];
		return m_original_rename.load( std::memory_order_acquire )( self, redirected( old_name, old_buffer ), redirected( new_name, new_buffer ), path_id );
	}

	// the write job copies the name (docs/re/practice.md), so the buffer
	// only has to outlive the call.
	int P2SR_THISCALL_HOOK SaveRedirect::AsyncWrite( void* self P2SR_EDX, const char* name, const void* source, int bytes, bool free_memory, bool append, void** control ) {
		char buffer[ max_path ];
		return m_original_async_write.load( std::memory_order_acquire )( self, redirected( name, buffer ), source, bytes, free_memory, append, control );
	}

	unsigned P2SR_THISCALL_HOOK SaveRedirect::Size( void* self P2SR_EDX, const char* name, const char* path_id ) {
		char buffer[ max_path ];
		return m_original_size.load( std::memory_order_acquire )( self, redirected( name, buffer ), path_id );
	}

	bool P2SR_THISCALL_HOOK SaveRedirect::FileExists( void* self P2SR_EDX, const char* name, const char* path_id ) {
		char buffer[ max_path ];
		return m_original_exists.load( std::memory_order_acquire )( self, redirected( name, buffer ), path_id );
	}

}
