#include "mod_manifest.h"

#include "json.h"
#include "text.h"

#include <cstring>

namespace p2sr::mods {
	const char* current_platform( ) noexcept {
		return P2SR_MOD_PLATFORM;
	}

	namespace {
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
				const char value = version[ index ];
				if( !( ( value >= '0' && value <= '9' ) || ( value >= 'a' && value <= 'z' ) ||
				       ( value >= 'A' && value <= 'Z' ) || value == '.' || value == '-' ) )
					return false;
			}

			return true;
		}

		// inside the mod folder: forward slashes, not absolute, no "..".
		bool valid_relative_path( const std::string& path ) {
			if( path.empty( ) || path.size( ) > 200 || path[ 0 ] == '/' || path.find( '\\' ) != std::string::npos )
				return false;
			if( path.size( ) >= 2 && path[ 1 ] == ':' )
				return false;

			std::size_t start = 0;
			while( start <= path.size( ) ) {
				const std::size_t slash = path.find( '/', start );
				const std::string part  = path.substr( start,
                                                      slash == std::string::npos ? std::string::npos : slash - start );
				if( part == ".." )
					return false;
				if( slash == std::string::npos )
					break;

				start = slash + 1;
			}

			return true;
		}

		bool only_keys( const json::value_t& object, std::initializer_list< const char* > keys, const char* where,
		                std::string& error ) {
			for( const std::string& key : object.m_keys ) {
				bool known = false;
				for( const char* allowed : keys )
					known = known || key == allowed;

				if( !known ) {
					error = std::string( "unknown key \"" ) + key + "\" in " + where;
					return false;
				}
			}

			return true;
		}

		bool text( const json::value_t& object, const char* key, std::string& out, bool required, std::size_t maximum,
		           std::string& error ) {
			const json::value_t* value = json::member( object, key );
			if( !value ) {
				if( required )
					error = std::string( "\"" ) + key + "\" is missing";

				return !required;
			}

			if( value->m_type != json::type_t::string || ( required && value->m_text.empty( ) ) ||
			    value->m_text.size( ) > maximum ) {
				error = std::string( "\"" ) + key + "\" must be text of at most " + std::to_string( maximum ) +
				        " characters";
				return false;
			}

			out = value->m_text;
			return true;
		}

		bool documents( const json::value_t& root, const char* key, bool hud, std::vector< mod_document_t >& out,
		                std::string& error ) {
			const json::value_t* list = json::member( root, key );
			if( !list )
				return true;
			if( list->m_type != json::type_t::array ) {
				error = std::string( "\"" ) + key + "\" must be a list";
				return false;
			}

			for( const json::value_t& item : list->m_items ) {
				const std::string where = std::string( "an entry of \"" ) + key + "\"";
				if( item.m_type != json::type_t::object ) {
					error = where + " must be an object";
					return false;
				}

				if( !( hud ? only_keys( item, { "id", "document", "label", "x", "y" }, where.c_str( ), error )
				           : only_keys( item, { "id", "document", "title" }, where.c_str( ), error ) ) )
					return false;

				mod_document_t document;
				if( !text( item, "id", document.m_id, true, 32, error ) ||
				    !text( item, "document", document.m_document, true, 200, error ) ||
				    !text( item, hud ? "label" : "title", document.m_title, true, 64, error ) )
					return false;
				if( !valid_identifier( document.m_id, 1, 32 ) || !valid_relative_path( document.m_document ) ||
				    !ends_with( document.m_document, ".rml" ) ) {
					error = where + " needs a snake_case id and a relative .rml path";
					return false;
				}

				if( hud ) {
					document.m_x = static_cast< float >( json::number( item, "x", 0.0 ) );
					document.m_y = static_cast< float >( json::number( item, "y", 0.0 ) );
					if( document.m_x < 0.0f || document.m_x > 1.0f || document.m_y < 0.0f || document.m_y > 1.0f ) {
						error = where + ": x and y are fractions of the screen, 0 to 1";
						return false;
					}
				}

				out.push_back( std::move( document ) );
			}

			return true;
		}

		bool paths( const json::value_t& root, const char* key, const char* extension, std::vector< std::string >& out,
		            std::string& error ) {
			const json::value_t* list = json::member( root, key );
			if( !list )
				return true;
			if( list->m_type != json::type_t::array ) {
				error = std::string( "\"" ) + key + "\" must be a list";
				return false;
			}

			for( const json::value_t& item : list->m_items ) {
				if( item.m_type != json::type_t::string || !valid_relative_path( item.m_text ) ||
				    !ends_with( item.m_text, extension ) ) {
					error = std::string( "\"" ) + key + "\" holds relative " + extension + " paths";
					return false;
				}

				out.push_back( item.m_text );
			}

			return true;
		}

		bool parse_platforms( const json::value_t& root, mod_manifest_t& manifest, std::string& error ) {
			const json::value_t* platforms = json::member( root, "platforms" );
			if( !platforms || platforms->m_type != json::type_t::array || platforms->m_items.empty( ) ) {
				error = "\"platforms\" must list \"windows\" and/or \"linux\"";
				return false;
			}

			for( const json::value_t& platform : platforms->m_items ) {
				bool& flag = platform.m_text == "windows" ? manifest.m_windows : manifest.m_linux;
				if( platform.m_type != json::type_t::string ||
				    ( platform.m_text != "windows" && platform.m_text != "linux" ) || flag ) {
					error = "\"platforms\" must list \"windows\" and/or \"linux\", each once";
					return false;
				}

				flag = true;
			}

			return true;
		}

		// after the platforms: each one needs its library.
		bool parse_native( const json::value_t& root, mod_manifest_t& manifest, std::string& error ) {
			const json::value_t* native = json::member( root, "native" );
			if( !native )
				return true;

			if( native->m_type != json::type_t::object || native->m_keys.empty( ) ||
			    !only_keys( *native, { "windows", "linux" }, "\"native\"", error ) )
				return error.empty( ) ? ( error = "\"native\" must name a library per OS", false ) : false;
			if( !text( *native, "windows", manifest.m_native_windows, false, 200, error ) ||
			    !text( *native, "linux", manifest.m_native_linux, false, 200, error ) )
				return false;
			if( ( !manifest.m_native_windows.empty( ) && !valid_relative_path( manifest.m_native_windows ) ) ||
			    ( !manifest.m_native_linux.empty( ) && !valid_relative_path( manifest.m_native_linux ) ) ) {
				error = "\"native\" paths must stay inside the mod folder";
				return false;
			}

			if( ( manifest.m_windows && manifest.m_native_windows.empty( ) ) ||
			    ( manifest.m_linux && manifest.m_native_linux.empty( ) ) ) {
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

		if( !only_keys( root,
		                { "$schema", "id", "name", "version", "author", "description", "license", "homepage",
		                  "api_version", "platforms", "run_status", "native", "screens", "hud_elements", "stylesheets",
		                  "fonts" },
		                "mod.json", error ) )
			return false;

		std::string api_version, run_status, schema;
		if( !text( root, "id", manifest.m_id, true, 32, error ) ||
		    !text( root, "name", manifest.m_name, true, 64, error ) ||
		    !text( root, "version", manifest.m_version, true, 64, error ) ||
		    !text( root, "author", manifest.m_author, true, 64, error ) ||
		    !text( root, "description", manifest.m_description, false, 200, error ) ||
		    !text( root, "license", manifest.m_license, false, 64, error ) ||
		    !text( root, "homepage", manifest.m_homepage, false, 512, error ) ||
		    !text( root, "api_version", api_version, true, 16, error ) ||
		    !text( root, "run_status", run_status, true, 32, error ) ||
		    !text( root, "$schema", schema, false, 512, error ) )
			return false;

		if( !valid_identifier( manifest.m_id, 2, 32 ) ) {
			error = "\"id\" must be 2 to 32 lowercase letters, digits and underscores, starting with a letter";
			return false;
		}

		if( !valid_version( manifest.m_version ) ) {
			error = "\"version\" must look like 1.2.3";
			return false;
		}

		std::size_t consumed = 0;
		if( !numbers( api_version, 2, consumed ) || consumed != api_version.size( ) ) {
			error = "\"api_version\" must look like 1.0";
			return false;
		}

		manifest.m_api_major =
		    static_cast< std::uint32_t >( std::stoul( api_version.substr( 0, api_version.find( '.' ) ) ) );
		manifest.m_api_minor =
		    static_cast< std::uint32_t >( std::stoul( api_version.substr( api_version.find( '.' ) + 1 ) ) );

		if( run_status == "allowed" )
			manifest.m_run_status = mod_run_status_t::allowed;
		else if( run_status == "practice_only" )
			manifest.m_run_status = mod_run_status_t::practice_only;
		else {
			error = "\"run_status\" must be \"allowed\" or \"practice_only\"";
			return false;
		}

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
