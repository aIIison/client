#include "save_redirect.h"

#include "module.h"
#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr {
	char SaveRedirect::m_run_saves[ SaveRedirect::max_path ]{ };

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

		// file is save's: its name, then an extension or nothing.
		bool file_of_save( const char* file, const char* save ) noexcept {
			const std::size_t length = std::strlen( save );
			return starts_without_case( file, save ) && ( !file[ length ] || file[ length ] == '.' );
		}

		bool set( const char* folder ) noexcept {
			return folder && folder[ 0 ];
		}

		// a save is opened to load it, not its screenshot, nor to save over it.
		bool loads_save( const char* path, const char* options ) noexcept {
			if( !path || !options || options[ 0 ] != 'r' )
				return false;

			const char* const extension = std::strrchr( path, '.' );
			return extension && equal_without_case( extension, ".sav" );
		}
	}

	bool redirect_save_name( const char* name, const char* run_saves, char* out, std::size_t size ) noexcept {
		if( !name || !out || !size || !set( run_saves ) )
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

		// a file right in that folder, and one of the run's saves.
		if( *component_end( file ) )
			return false;

		if( !file_of_save( file, vault_save_name ) && !file_of_save( file, container_ride_save_name ) )
			return false;

		const int written = std::snprintf( out, size, "%s/%s", run_saves, file );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	SaveRedirect::~SaveRedirect( ) {
		remove( );
	}

	bool SaveRedirect::install( sdk::IFileSystem* file_system, const char* run_saves ) {
		remove( );

		if( !file_system || !set( run_saves ) )
			return false;

		// the redirected name is a folder plus a save's file name.
		if( std::strlen( run_saves ) + 64 > max_path )
			return false;

		copy_text( m_run_saves, run_saves );

		// all or nothing: remove( ) takes out whichever went in.
		m_installed = true;

		const Module                module = Module::containing( file_system );
		sdk::IBaseFileSystem* const base   = file_system->base( );

		const bool files = m_OpenEx.install< &OpenEx >( &file_system->OpenEx, module ) &&
		                   m_RemoveFile.install< &RemoveFile >( &file_system->RemoveFile, module ) &&
		                   m_RenameFile.install< &RenameFile >( &file_system->RenameFile, module ) &&
		                   m_AsyncWrite.install< &AsyncWrite >( &file_system->AsyncWrite, module );
		const bool all = files && m_Size.install< &Size >( &base->Size, module ) &&
		                 m_FileExists.install< &FileExists >( &base->FileExists, module );
		if( !all )
			remove( );

		return all;
	}

	void SaveRedirect::remove( ) {
		if( !m_installed )
			return;

		m_FileExists.remove( );
		m_Size.remove( );
		m_AsyncWrite.remove( );
		m_RenameFile.remove( );
		m_RemoveFile.remove( );
		m_OpenEx.remove( );
		m_installed = false;
	}

	const char* SaveRedirect::redirected( const char* name, char ( &buffer )[ max_path ] ) noexcept {
		return redirect_save_name( name, m_run_saves, buffer, sizeof( buffer ) ) ? buffer : name;
	}

	// every open: IBaseFileSystem::Open forwards here too (docs/re/practice.md).
	void* SaveRedirect::OpenEx( sdk::IFileSystem* files, const char* name, const char* options, unsigned flags,
	                            const char* path_id, char** resolved ) {
		char              buffer[ max_path ];
		const char* const path = redirected( name, buffer );

		const bool loads    = loads_save( path, options );
		const bool run_save = loads && path == buffer;

		// the last save that opens before a level is the one it comes from.
		if( run_save )
			m_loaded_save.opened( path );

		void* const file = m_OpenEx.original( files, path, options, flags, path_id, resolved );

		if( loads && !( run_save && file ) )
			m_loaded_save.forget( );

		return file;
	}

	bool SaveRedirect::RemoveFile( sdk::IFileSystem* files, const char* name, const char* path_id ) {
		char buffer[ max_path ];
		return m_RemoveFile.original( files, redirected( name, buffer ), path_id );
	}

	bool SaveRedirect::RenameFile( sdk::IFileSystem* files, const char* old_name, const char* new_name,
	                               const char* path_id ) {
		char old_buffer[ max_path ], new_buffer[ max_path ];
		return m_RenameFile.original( files, redirected( old_name, old_buffer ), redirected( new_name, new_buffer ),
		                              path_id );
	}

	// the write job copies the name (docs/re/practice.md), so the buffer
	// only has to outlive the call.
	int SaveRedirect::AsyncWrite( sdk::IFileSystem* files, const char* name, const void* source, int bytes,
	                              bool free_memory, bool append, void** control ) {
		char buffer[ max_path ];
		return m_AsyncWrite.original( files, redirected( name, buffer ), source, bytes, free_memory, append, control );
	}

	unsigned SaveRedirect::Size( sdk::IBaseFileSystem* files, const char* name, const char* path_id ) {
		char buffer[ max_path ];
		return m_Size.original( files, redirected( name, buffer ), path_id );
	}

	bool SaveRedirect::FileExists( sdk::IBaseFileSystem* files, const char* name, const char* path_id ) {
		char buffer[ max_path ];
		return m_FileExists.original( files, redirected( name, buffer ), path_id );
	}

}
