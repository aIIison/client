#include "share_code.h"

#include "files.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace p2sr::share {
	namespace fs = std::filesystem;

	namespace {
		constexpr const char* prefix{ "p2sr" };
		constexpr const char* alphabet{ "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_" };

		struct kind_info_t {
			const char* m_name;
			const char* m_label;
			const char* m_editor;  // where a code of the kind is imported
			const char* m_suffix;
		};

		// in kind_t's order.
		constexpr kind_info_t kinds[]{
		    { "hud", "HUD layout", "the HUD layout editor", ".p2sr-hud.txt" },
		    { "triggers", "trigger set", "the trigger editor", ".p2sr-triggers.txt" },
		    { "viewsnaps", "viewsnap routes", "the viewsnap route editor", ".p2sr-viewsnaps.txt" },
		};
		static_assert( sizeof( kinds ) / sizeof( kinds[ 0 ] ) == static_cast< std::size_t >( kind_t::count ),
		               "one entry per kind" );

		const kind_info_t* info( kind_t kind ) noexcept {
			const auto index = static_cast< std::size_t >( kind );
			return index < static_cast< std::size_t >( kind_t::count ) ? &kinds[ index ] : nullptr;
		}

		// a base64 character's value; -1 for any other.
		int sextet( char character ) noexcept {
			if( character >= 'A' && character <= 'Z' )
				return character - 'A';

			if( character >= 'a' && character <= 'z' )
				return character - 'a' + 26;

			if( character >= '0' && character <= '9' )
				return character - '0' + 52;

			if( character == '-' )
				return 62;

			return character == '_' ? 63 : -1;
		}

		// the code's parts between the dots.
		std::vector< std::string > split( const std::string& text ) {
			std::vector< std::string > parts( 1 );

			for( const char character : text ) {
				if( character == '.' )
					parts.emplace_back( );
				else
					parts.back( ) += character;
			}

			return parts;
		}

		// a version: digits only, 1 or more, small enough to compare.
		bool read_version( const std::string& text, std::int32_t& version ) noexcept {
			if( text.empty( ) || text.size( ) > 6 || text.find_first_not_of( "0123456789" ) != std::string::npos )
				return false;

			version = static_cast< std::int32_t >( std::stol( text ) );
			return version > 0;
		}

		std::string check_text( const std::string& payload ) {
			char text[ 16 ];
			std::snprintf( text, sizeof( text ), "%08x",
			               static_cast< unsigned >( crc32( payload.data( ), payload.size( ) ) ) );

			return text;
		}

		// the text without blanks, line breaks and backticks, which a chat may add.
		std::string without_blanks( const std::string& text ) {
			std::string code;

			for( const char character : text ) {
				const bool line_break = character == '\r' || character == '\n';
				const bool blank      = character == ' ' || character == '\t' || line_break;

				if( !blank && character != '`' )
					code += character;
			}

			return code;
		}

		// the kind with this name in a code; count for none.
		kind_t kind_named( const std::string& name ) noexcept {
			for( std::size_t index = 0; index < static_cast< std::size_t >( kind_t::count ); ++index ) {
				if( name == kinds[ index ].m_name )
					return static_cast< kind_t >( index );
			}

			return kind_t::count;
		}

		// whether a file's name keeps the character: a letter, a digit or one of a few marks.
		bool kept_in_name( char character ) noexcept {
			const char lower = lowercase( character );
			if( ( lower >= 'a' && lower <= 'z' ) || ( character >= '0' && character <= '9' ) )
				return true;

			for( const char mark : { ' ', '-', '_', '(', ')' } ) {
				if( character == mark )
					return true;
			}

			return false;
		}

		std::string upper_first( std::string text ) {
			if( !text.empty( ) && text[ 0 ] >= 'a' && text[ 0 ] <= 'z' )
				text[ 0 ] = static_cast< char >( text[ 0 ] - 'a' + 'A' );

			return text;
		}
	}

	const char* kind_name( kind_t kind ) noexcept {
		const kind_info_t* found = info( kind );
		return found ? found->m_name : nullptr;
	}

	const char* kind_label( kind_t kind ) noexcept {
		const kind_info_t* found = info( kind );
		return found ? found->m_label : nullptr;
	}

	std::string base64_encode( const std::string& bytes ) {
		std::string   out;
		std::uint32_t bits{ };
		int           count{ };
		out.reserve( ( bytes.size( ) * 4 + 2 ) / 3 );

		for( const char byte : bytes ) {
			bits = ( bits << 8 ) | static_cast< unsigned char >( byte );

			// a character for every six bits there are.
			count += 8;
			while( count >= 6 ) {
				count -= 6;
				out += alphabet[ ( bits >> count ) & 0x3F ];
			}
		}

		// the bits left over, filled up with zeros.
		if( count > 0 )
			out += alphabet[ ( bits << ( 6 - count ) ) & 0x3F ];

		return out;
	}

	bool base64_decode( const std::string& text, std::string& bytes ) {
		bytes.clear( );

		// a last group of one character holds no whole byte.
		if( text.size( ) % 4 == 1 )
			return false;

		std::uint32_t bits{ };
		int           count{ };

		for( const char character : text ) {
			// six bits from every character.
			const int value = sextet( character );
			if( value < 0 ) {
				bytes.clear( );
				return false;
			}

			bits = ( bits << 6 ) | static_cast< std::uint32_t >( value );
			count += 6;

			// a byte whenever eight have come together.
			if( count >= 8 ) {
				count -= 8;
				bytes += static_cast< char >( ( bits >> count ) & 0xFF );
			}
		}

		return true;
	}

	std::string encode( kind_t kind, std::int32_t version, const std::string& payload ) {
		const char* name = kind_name( kind );
		if( !name )
			return { };

		return std::string{ prefix } + "." + name + "." + std::to_string( version ) + "." + base64_encode( payload ) +
		       "." + check_text( payload );
	}

	decode_t decode( const std::string& text, kind_t kind, std::int32_t version, std::string& payload,
	                 kind_t& found_kind, std::int32_t& found_version ) {
		payload.clear( );
		found_kind    = kind_t::count;
		found_version = 0;

		const std::string code = without_blanks( text );
		if( code.empty( ) )
			return decode_t::empty;

		// is it one of our codes at all?
		const std::vector< std::string > parts = split( code );
		if( parts.size( ) < 3 || parts[ 0 ] != prefix )
			return decode_t::not_code;

		// the right kind of code?
		found_kind = kind_named( parts[ 1 ] );
		if( found_kind == kind_t::count )
			return decode_t::not_code;

		if( found_kind != kind )
			return decode_t::wrong_kind;

		// a newer client may lay out what follows its version otherwise, so
		// the version is judged before the rest.
		if( !read_version( parts[ 2 ], found_version ) )
			return decode_t::damaged;

		if( found_version > version )
			return decode_t::newer;

		// the data has to be whole.
		if( parts.size( ) != 5 || !base64_decode( parts[ 3 ], payload ) || check_text( payload ) != parts[ 4 ] ) {
			payload.clear( );
			return decode_t::damaged;
		}

		return decode_t::ok;
	}

	std::string refusal( decode_t result, kind_t kind, kind_t found_kind ) {
		const kind_info_t* wanted = info( kind );
		const kind_info_t* found  = info( found_kind );
		const std::string  label  = wanted ? wanted->m_label : "share";

		switch( result ) {
		case decode_t::ok:
			return { };
		case decode_t::empty:
			return "Nothing to import. Copy a code or pick a file first.";
		case decode_t::wrong_kind:
			if( found )
				return "That's a " + std::string{ found->m_label } + ", not a " + label + ". Import it in " +
				       found->m_editor + ".";

			[[fallthrough]];
		case decode_t::not_code:
			return "That isn't a " + label + " code. Copy the whole code and try again.";
		case decode_t::newer:
			return upper_first( "this " + label ) +
			       " comes from a newer version of the client. Update the client to import it.";
		case decode_t::damaged:
			return "This code is cut short or was changed. Copy the whole code again.";
		}

		return { };
	}

	std::string folder( const char* user_data ) {
		return std::string{ user_data ? user_data : "" } + "/shared";
	}

	const char* file_suffix( kind_t kind ) noexcept {
		const kind_info_t* found = info( kind );
		return found ? found->m_suffix : nullptr;
	}

	std::string file_stem( const std::string& name ) {
		constexpr std::size_t max_stem{ 48 };
		std::string           stem;

		for( const char character : name ) {
			if( stem.size( ) >= max_stem )
				break;

			stem += kept_in_name( character ) ? character : '_';
		}

		// no blanks at either end: Windows drops a trailing one.
		const std::size_t first = stem.find_first_not_of( ' ' );
		if( first == std::string::npos )
			return "Shared";

		return stem.substr( first, stem.find_last_not_of( ' ' ) - first + 1 );
	}

	bool save_file( const char* user_data, kind_t kind, const std::string& name, const std::string& code,
	                std::string& path ) {
		path.clear( );
		const char* suffix = file_suffix( kind );
		if( !user_data || !user_data[ 0 ] || !suffix )
			return false;

		// the folder may not be there yet.
		const std::string shared = folder( user_data );
		std::error_code   error;
		fs::create_directories( fs::u8path( shared ), error );

		// the first name not taken: "Name", "Name 2", "Name 3".
		const std::string stem = file_stem( name );

		for( int number = 1; number < 1000; ++number ) {
			const std::string candidate = shared + "/" + stem + ( number > 1 ? " " + std::to_string( number ) : "" ) +
			                              suffix;
			if( fs::exists( fs::u8path( candidate ), error ) )
				continue;

			if( !write_file( candidate, code + "\n" ) )
				return false;

			path = candidate;
			return true;
		}

		return false;
	}

	std::vector< file_t > list_files( const char* user_data, kind_t kind, std::size_t max ) {
		std::vector< file_t > files;

		const char* suffix = file_suffix( kind );
		if( !user_data || !user_data[ 0 ] || !suffix || max == 0 )
			return files;

		std::error_code              error;
		const std::string            ending{ suffix };
		const fs::directory_iterator end;

		// every file with this kind's ending.
		for( fs::directory_iterator entry{ fs::u8path( folder( user_data ) ), error }; !error && entry != end;
		     entry.increment( error ) ) {
			if( !entry->is_regular_file( error ) )
				continue;

			const std::string name = entry->path( ).filename( ).u8string( );
			if( name.size( ) <= ending.size( ) || !ends_with( name, suffix ) )
				continue;

			const auto written = entry->last_write_time( error );
			files.push_back( { name.substr( 0, name.size( ) - ending.size( ) ), entry->path( ).u8string( ),
			                   error ? 0 : static_cast< std::int64_t >( written.time_since_epoch( ).count( ) ) } );
		}

		// newest first.
		std::sort( files.begin( ), files.end( ), []( const file_t& a, const file_t& b ) {
			return a.m_time != b.m_time ? a.m_time > b.m_time : a.m_name < b.m_name;
		} );

		if( files.size( ) > max )
			files.resize( max );

		return files;
	}
}
