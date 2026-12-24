#include "startup_picture.h"

#include "engine_signatures.h"
#include "interface_factory.h"
#include "module.h"
#include "text.h"

#include <cstring>

namespace p2sr {
	char                         StartupPicture::m_background[ StartupPicture::max_path ]{ };
	char                         StartupPicture::m_title[ StartupPicture::max_path ]{ };
	std::atomic< std::uint32_t > StartupPicture::m_redirected{ };

	namespace {
		// the stages around the picture (docs/re/boot.md): SetupStartupGraphic logs the first before it
		// reads a file, and the second comes once the picture was drawn and freed.
		constexpr const char* picture_start{ "CVideoMode_Common::Init  SetupStartupGraphic" };
		constexpr const char* picture_end{ "DrawStartupGraphic - Finish" };

		// what comes after expected in name, or null when name doesn't start with it. expected is lower
		// case with '/', while name may have either slash and any case.
		const char* after_path( const char* name, const char* expected ) noexcept {
			for( ; *expected; ++name, ++expected ) {
				const char character = *name == '\\' ? '/' : lowercase( *name );
				if( character != *expected )
					return nullptr;
			}

			return name;
		}
	}

	startup_picture_t startup_picture_of( const char* name ) noexcept {
		if( !name )
			return startup_picture_t::none;

		// the background: portal2_product_<number><variant>.vtf, directly in that folder.
		if( const char* rest = after_path( name, "materials/console/portal2_product_" ) ) {
			const std::size_t length = std::strlen( rest );
			if( length > 4 && equal_without_case( rest + length - 4, ".vtf" ) && !std::strpbrk( rest, "/\\" ) )
				return startup_picture_t::background;
		}

		// the title is one file.
		const char* rest = after_path( name, "materials/vgui/portal2logo.vtf" );
		if( rest && !*rest )
			return startup_picture_t::title;

		return startup_picture_t::none;
	}

	StartupPicture::~StartupPicture( ) {
		remove( );
	}

	bool StartupPicture::install( const char* background, const char* title ) {
		remove( );

		// both paths have to fit.
		const auto fits = []( const char* path ) { return path && std::strlen( path ) < max_path; };
		if( !fits( background ) || !fits( title ) ) {
			m_problem = "the client's folder path is too long";
			return false;
		}

		// from here on stage( ) hooks it.
		copy_text( m_background, background );
		copy_text( m_title, title );
		m_problem   = nullptr;
		m_done      = false;
		m_installed = true;

		return true;
	}

	void StartupPicture::remove( ) {
		m_OpenEx.remove( );
		m_installed = false;
	}

	void StartupPicture::stage( const char* stage ) {
		if( !m_installed || m_done || !stage )
			return;

		if( std::strcmp( stage, picture_start ) == 0 && !m_OpenEx.installed( ) )
			hook( );
		else if( std::strcmp( stage, picture_end ) == 0 ) {
			m_OpenEx.remove( );
			m_done = true;
		}
	}

	// with another tool's hook on the open already, the game's picture shows.
	void StartupPicture::hook( ) {
		// the game isn't known yet, so this asks for the module by its name.
		const Module            module{ game::portal2_engine_signatures( ).file_system_module };
		sdk::IFileSystem* const files = module ? sdk::InterfaceFactory{ module }.get< sdk::IFileSystem >( ) : nullptr;
		if( !files ) {
			m_problem = "the file system wasn't found";
			m_done    = true;

			return;
		}

		if( !m_OpenEx.install< &OpenEx >( &files->OpenEx, module ) ) {
			m_problem = "the file system's open couldn't be hooked";
			m_done    = true;
		}
	}

	void* StartupPicture::OpenEx( sdk::IFileSystem* files, const char* name, const char* options, unsigned flags,
	                              const char* path_id, char** resolved ) {
		// the client's files have full paths, so they need no path_id.
		const startup_picture_t picture = startup_picture_of( name );
		if( picture != startup_picture_t::none ) {
			m_redirected.fetch_add( 1, std::memory_order_relaxed );
			name    = picture == startup_picture_t::background ? m_background : m_title;
			path_id = nullptr;
		}

		return m_OpenEx.original( files, name, options, flags, path_id, resolved );
	}

}
