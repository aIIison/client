// mod.json read and checked.
#include "mod_manifest.h"

#include "json.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <utility>

namespace p2sr::mods {
	const char* current_platform( ) noexcept {
		return P2SR_MOD_PLATFORM;
	}

	namespace {
		// -- the patterns --

		// whole numbers without leading zeros, separated by dots.
		bool numbers( const std::string& text, std::size_t count, std::size_t& consumed ) {
			std::size_t position = 0;
			for( std::size_t part = 0; part < count; ++part ) {
				if( part > 0 ) {
					if( position >= text.size( ) || text[ position ] != '.' )
						return false;

					++position;
				}

				const std::size_t start = position;
				while( position < text.size( ) && text[ position ] >= '0' && text[ position ] <= '9' )
					++position;

				if( position == start || ( text[ start ] == '0' && position - start > 1 ) )
					return false;
			}

			consumed = position;
			return true;
		}

		// "1.2.3", with a pre-release tag or without.
		bool valid_version( const std::string& version ) {
			std::size_t consumed = 0;
			if( !numbers( version, 3, consumed ) )
				return false;
			if( consumed == version.size( ) )
				return true;

			// a pre-release tag: -[0-9A-Za-z.-]+
			if( version[ consumed ] != '-' || consumed + 1 == version.size( ) )
				return false;

			for( std::size_t index = consumed + 1; index < version.size( ); ++index ) {
				const char value  = version[ index ];
				const bool letter = ( value >= 'a' && value <= 'z' ) || ( value >= 'A' && value <= 'Z' );
				const bool digit  = value >= '0' && value <= '9';
				if( !letter && !digit && value != '.' && value != '-' )
					return false;
			}

			return true;
		}

		// inside the mod folder: forward slashes, not absolute, no "..".
		bool valid_relative_path( const std::string& path ) {
			if( path.empty( ) || path.size( ) > 200 )
				return false;
			if( path[ 0 ] == '/' || path.find( '\\' ) != std::string::npos )
				return false;
			if( path.size( ) >= 2 && path[ 1 ] == ':' )
				return false;

			std::size_t start = 0;

			// no part of it goes up.
			while( start <= path.size( ) ) {
				const std::size_t slash = path.find( '/', start );
				const std::string part  = path.substr( start, slash - start );
				if( part == ".." )
					return false;
				if( slash == std::string::npos )
					break;

				start = slash + 1;
			}

			return true;
		}

		// -- the keys --

		bool only_keys( const json::value_t& object, std::initializer_list< const char* > keys, const char* where,
		                std::string& error ) {
			for( const std::string& key : object.m_keys ) {
				const auto same = [ &key ]( const char* allowed ) { return key == allowed; };
				if( std::none_of( keys.begin( ), keys.end( ), same ) ) {
					error = std::string( "unknown key \"" ) + key + "\" in " + where;
					return false;
				}
			}

			return true;
		}

		// a text of an object, and where it goes.
		struct text_key_t {
			const char*  m_key;
			std::string* m_out;
			bool         m_required;
			std::size_t  m_maximum;  // characters
		};

		bool read_text( const json::value_t& object, const text_key_t& wanted, std::string& error ) {
			const std::string    name  = std::string( "\"" ) + wanted.m_key + "\"";
			const json::value_t* value = json::member( object, wanted.m_key );
			if( !value ) {
				if( wanted.m_required )
					error = name + " is missing";

				return !wanted.m_required;
			}

			const bool empty = wanted.m_required && value->m_text.empty( );
			if( value->m_type != json::type_t::string || empty || value->m_text.size( ) > wanted.m_maximum ) {
				error = name + " must be text of at most " + std::to_string( wanted.m_maximum ) + " characters";
				return false;
			}

			*wanted.m_out = value->m_text;
			return true;
		}

		// each in turn; the first that is wrong ends it.
		bool read_texts( const json::value_t& object, std::initializer_list< text_key_t > wanted, std::string& error ) {
			for( const text_key_t& key : wanted ) {
				if( !read_text( object, key, error ) )
					return false;
			}

			return true;
		}

		// a list, which may be missing (list is null then).
		bool read_list( const json::value_t& root, const char* key, const json::value_t*& list, std::string& error ) {
			list = json::member( root, key );
			if( !list || list->m_type == json::type_t::array )
				return true;

			error = std::string( "\"" ) + key + "\" must be a list";
			return false;
		}

		// -- the lists --

		// one screen, or one HUD element.
		bool read_document( const json::value_t& item, const std::string& where, bool hud, mod_document_t& document,
		                    std::string& error ) {
			if( item.m_type != json::type_t::object ) {
				error = where + " must be an object";
				return false;
			}

			const bool known = hud ? only_keys( item, { "id", "document", "label", "x", "y" }, where.c_str( ), error )
			                       : only_keys( item, { "id", "document", "title" }, where.c_str( ), error );
			if( !known )
				return false;

			// clang-format off
			const bool read = read_texts( item, {
				{ "id",                    &document.m_id,       true, 32 },
				{ "document",              &document.m_document, true, 200 },
				{ hud ? "label" : "title", &document.m_title,    true, 64 },
			}, error );
			// clang-format on
			if( !read )
				return false;

			const bool rml = valid_relative_path( document.m_document ) && ends_with( document.m_document, ".rml" );
			if( !rml || !valid_identifier( document.m_id, 1, 32 ) ) {
				error = where + " needs a snake_case id and a relative .rml path";
				return false;
			}

			if( !hud )
				return true;

			// where the element starts.
			document.m_x         = static_cast< float >( json::number( item, "x", 0.0 ) );
			document.m_y         = static_cast< float >( json::number( item, "y", 0.0 ) );
			const bool on_screen = document.m_x >= 0.0f && document.m_x <= 1.0f && document.m_y >= 0.0f &&
			                       document.m_y <= 1.0f;
			if( !on_screen )
				error = where + ": x and y are fractions of the screen, 0 to 1";

			return on_screen;
		}

		bool documents( const json::value_t& root, const char* key, bool hud, std::vector< mod_document_t >& out,
		                std::string& error ) {
			const json::value_t* list{ };
			if( !read_list( root, key, list, error ) )
				return false;
			if( !list )
				return true;

			const std::string where = std::string( "an entry of \"" ) + key + "\"";
			for( const json::value_t& item : list->m_items ) {
				mod_document_t document;
				if( !read_document( item, where, hud, document, error ) )
					return false;

				out.push_back( std::move( document ) );
			}

			return true;
		}

		bool paths( const json::value_t& root, const char* key, const char* extension, std::vector< std::string >& out,
		            std::string& error ) {
			const json::value_t* list{ };
			if( !read_list( root, key, list, error ) )
				return false;
			if( !list )
				return true;

			for( const json::value_t& item : list->m_items ) {
				const bool path = item.m_type == json::type_t::string && valid_relative_path( item.m_text );
				if( !path || !ends_with( item.m_text, extension ) ) {
					error = std::string( "\"" ) + key + "\" holds relative " + extension + " paths";
					return false;
				}

				out.push_back( item.m_text );
			}

			return true;
		}

		// -- the version, the platforms and the libraries --

		bool parse_api_version( const std::string& text, mod_manifest_t& manifest, std::string& error ) {
			std::size_t consumed = 0;
			if( !numbers( text, 2, consumed ) || consumed != text.size( ) ) {
				error = "\"api_version\" must look like 1.0";
				return false;
			}

			const std::size_t dot = text.find( '.' );
			manifest.m_api_major  = static_cast< std::uint32_t >( std::stoul( text.substr( 0, dot ) ) );
			manifest.m_api_minor  = static_cast< std::uint32_t >( std::stoul( text.substr( dot + 1 ) ) );

			return true;
		}

		bool parse_run_status( const std::string& text, mod_manifest_t& manifest, std::string& error ) {
			const bool practice_only = text == "practice_only";
			if( !practice_only && text != "allowed" ) {
				error = "\"run_status\" must be \"allowed\" or \"practice_only\"";
				return false;
			}

			manifest.m_run_status = practice_only ? mod_run_status_t::practice_only : mod_run_status_t::allowed;
			return true;
		}

		bool parse_platforms( const json::value_t& root, mod_manifest_t& manifest, std::string& error ) {
			const json::value_t* platforms = json::member( root, "platforms" );
			if( !platforms || platforms->m_type != json::type_t::array || platforms->m_items.empty( ) ) {
				error = "\"platforms\" must list \"windows\" and/or \"linux\"";
				return false;
			}

			for( const json::value_t& platform : platforms->m_items ) {
				const bool windows = platform.m_text == "windows";
				const bool known = platform.m_type == json::type_t::string && ( windows || platform.m_text == "linux" );
				bool&      flag  = windows ? manifest.m_windows : manifest.m_linux;
				if( !known || flag ) {
					error = "\"platforms\" must list \"windows\" and/or \"linux\", each once";
					return false;
				}

				flag = true;
			}

			return true;
		}

		bool inside_or_empty( const std::string& path ) {
			return path.empty( ) || valid_relative_path( path );
		}

		// after the platforms: each one needs its library.
		bool parse_native( const json::value_t& root, mod_manifest_t& manifest, std::string& error ) {
			const json::value_t* native = json::member( root, "native" );
			if( !native )
				return true;

			// an object with the known systems.
			if( native->m_type != json::type_t::object || native->m_keys.empty( ) ) {
				error = "\"native\" must name a library per OS";
				return false;
			}

			if( !only_keys( *native, { "windows", "linux" }, "\"native\"", error ) )
				return false;

			// their paths.
			std::string& windows_library = manifest.m_native_windows;
			std::string& linux_library   = manifest.m_native_linux;
			if( !read_texts( *native,
			                 { { "windows", &windows_library, false, 200 }, { "linux", &linux_library, false, 200 } },
			                 error ) )
				return false;

			// inside the mod's folder, and one for each system it runs on.
			if( !inside_or_empty( windows_library ) || !inside_or_empty( linux_library ) ) {
				error = "\"native\" paths must stay inside the mod folder";
				return false;
			}

			if( ( manifest.m_windows && windows_library.empty( ) ) || ( manifest.m_linux && linux_library.empty( ) ) ) {
				error = "\"native\" needs a library for every OS in \"platforms\"";
				return false;
			}

			return true;
		}
	}

	bool parse_manifest( const char* text_data, std::size_t size, mod_manifest_t& manifest, std::string& error ) {
		manifest = { };
		json::value_t root;
		std::string   parse_error;

		if( !json::parse( text_data, size, root, &parse_error ) ) {
			error = "mod.json isn't valid JSON: " + parse_error;
			return false;
		}

		if( root.m_type != json::type_t::object ) {
			error = "mod.json must hold one object";
			return false;
		}

		const std::initializer_list< const char* > keys{
		    "$schema",     "id",        "name",       "version", "author",  "description",  "license",     "homepage",
		    "api_version", "platforms", "run_status", "native",  "screens", "hud_elements", "stylesheets", "fonts" };
		if( !only_keys( root, keys, "mod.json", error ) )
			return false;

		std::string api_version;
		std::string run_status;
		std::string schema;

		// clang-format off
		const bool read = read_texts( root, {
			{ "id",          &manifest.m_id,          true,  32 },
			{ "name",        &manifest.m_name,        true,  64 },
			{ "version",     &manifest.m_version,     true,  64 },
			{ "author",      &manifest.m_author,      true,  64 },
			{ "description", &manifest.m_description, false, 200 },
			{ "license",     &manifest.m_license,     false, 64 },
			{ "homepage",    &manifest.m_homepage,    false, 512 },
			{ "api_version", &api_version,            true,  16 },
			{ "run_status",  &run_status,             true,  32 },
			{ "$schema",     &schema,                 false, 512 },
		}, error );
		// clang-format on
		if( !read )
			return false;

		if( !valid_identifier( manifest.m_id, 2, 32 ) ) {
			error = "\"id\" must be 2 to 32 lowercase letters, digits and underscores, starting with a letter";
			return false;
		}

		if( !valid_version( manifest.m_version ) ) {
			error = "\"version\" must look like 1.2.3";
			return false;
		}

		if( !parse_api_version( api_version, manifest, error ) || !parse_run_status( run_status, manifest, error ) )
			return false;
		if( !parse_platforms( root, manifest, error ) || !parse_native( root, manifest, error ) )
			return false;

		return documents( root, "screens", false, manifest.m_screens, error ) &&
		       documents( root, "hud_elements", true, manifest.m_hud_elements, error ) &&
		       paths( root, "stylesheets", ".rcss", manifest.m_stylesheets, error ) &&
		       paths( root, "fonts", ".ttf", manifest.m_fonts, error );
	}

	const std::string& native_library( const mod_manifest_t& manifest ) noexcept {
		return std::strcmp( current_platform( ), "windows" ) == 0 ? manifest.m_native_windows : manifest.m_native_linux;
	}

	bool supports_platform( const mod_manifest_t& manifest ) noexcept {
		return std::strcmp( current_platform( ), "windows" ) == 0 ? manifest.m_windows : manifest.m_linux;
	}
}
