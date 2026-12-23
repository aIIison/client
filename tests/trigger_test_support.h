#pragma once

#include "test_support.h"
#include "text.h"
#include "triggers/triggers.h"
#include "world/world_view.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

// what the test files split from test_triggers.cpp share.
namespace p2sr::tests {
	using namespace triggers;

	namespace fs = std::filesystem;

	inline std::string trigger_fixture( const char* name ) {
		return fixture_path( ( std::string{ "data/triggers/" } + name ).c_str( ) );
	}

	inline bool import_fixture( const char* name, trigger_set_t& set ) {
		const std::string            text = read_text( trigger_fixture( name ) );
		std::vector< trigger_set_t > sets;
		std::string                  error;

		if( text.empty( ) || !import_sar( text.data( ), text.size( ), sets, error ) || sets.size( ) != 1 ) {
			std::printf( "  %s: %s\n", name, error.c_str( ) );
			return false;
		}

		set = sets[ 0 ];
		return true;
	}

	// center, size and angle with each number written the one way; other tokens as they are.
	inline std::string normalized_token( const std::string& token ) {
		const std::size_t equals = token.find( '=' );
		const std::string key    = equals == std::string::npos ? "" : token.substr( 0, equals );
		if( key != "center" && key != "size" && key != "angle" )
			return token;

		// each comma-separated number.
		std::string numbers;

		for( std::size_t start = equals + 1; start <= token.size( ); ) {
			const std::size_t comma = token.find( ',', start );
			const float       value = std::strtof( token.substr( start, comma - start ).c_str( ), nullptr );
			numbers += ( numbers.empty( ) ? "" : "," ) + format_decimal( value );

			if( comma == std::string::npos )
				break;

			start = comma + 1;
		}

		return key + "=" + numbers;
	}

	// splits a command line at blanks, dropping the quotes; key=value options go apart, to be sorted.
	inline void split_command( const std::string& line, std::vector< std::string >& tokens,
	                           std::vector< std::string >& options ) {
		std::string token;
		bool        quoted = false;

		for( const char value : line + ' ' ) {
			if( value == '"' ) {
				quoted = !quoted;
				continue;
			}

			if( quoted || ( value != ' ' && value != '\t' && value != '\r' ) ) {
				token += value;
				continue;
			}

			if( token.empty( ) )
				continue;

			const bool option = token.find( '=' ) != std::string::npos && !tokens.empty( ) &&
			                    tokens[ 0 ] != "sar_on_load";
			( option ? options : tokens ).push_back( normalized_token( token ) );
			token.clear( );
		}
	}

	// a cfg as comparable lines: comments and blank lines dropped, every
	// command's key=value options sorted and numbers written the one way,
	// so a re-export matches whatever order and spelling the original used.
	inline std::vector< std::string > normalized( const std::string& text ) {
		std::vector< std::string > lines;
		std::istringstream         stream( text );
		std::string                line;

		while( std::getline( stream, line ) ) {
			const std::size_t comment = line.find( "//" );
			if( comment != std::string::npos )
				line.erase( comment );

			// the command and its sorted options, as one line.
			std::vector< std::string > tokens;
			std::vector< std::string > options;
			split_command( line, tokens, options );

			if( tokens.empty( ) )
				continue;

			std::sort( options.begin( ), options.end( ) );
			std::string joined;

			for( const std::string& part : tokens )
				joined += part + "|";

			for( const std::string& part : options )
				joined += part + "|";

			lines.push_back( joined );
		}

		return lines;
	}

	// import, export, import again: the same set and the same commands.
	inline bool round_trips( const std::string& original, const char* label ) {
		std::vector< trigger_set_t > sets, again;
		std::string                  error;

		if( !import_sar( original.data( ), original.size( ), sets, error ) || sets.empty( ) ) {
			std::printf( "  %s: import failed: %s\n", label, error.c_str( ) );
			return false;
		}

		std::string exported;

		for( const trigger_set_t& set : sets )
			exported += export_sar( set );

		if( !import_sar( exported.data( ), exported.size( ), again, error ) || again.size( ) != sets.size( ) ) {
			std::printf( "  %s: re-import failed: %s\n", label, error.c_str( ) );
			return false;
		}

		for( std::size_t index = 0; index < sets.size( ); ++index ) {
			if( write_set( sets[ index ] ) != write_set( again[ index ] ) ) {
				std::printf( "  %s: the set changed on the way through\n", label );
				return false;
			}
		}

		if( normalized( original ) != normalized( exported ) ) {
			std::printf( "  %s: the exported commands differ from the original\n", label );
			return false;
		}

		// and through our own format.
		for( const trigger_set_t& set : sets ) {
			const std::string json = write_set( set );
			trigger_set_t     read;

			if( !read_set( json.data( ), json.size( ), read, error ) || write_set( read ) != json ) {
				std::printf( "  %s: JSON round trip failed: %s\n", label, error.c_str( ) );
				return false;
			}
		}

		return true;
	}

	// what a matcher reported, in order.
	struct recorder_t {
		std::string m_log;

		void add( const char* what, std::int32_t tick ) {
			m_log += what + std::string{ "@" } + std::to_string( tick ) + " ";
		}

		static void on_start( void* context, std::int32_t tick ) {
			static_cast< recorder_t* >( context )->add( "start", tick );
		}

		static void on_split( void* context, const char* name, std::int32_t tick ) {
			static_cast< recorder_t* >( context )->add( name, tick );
		}

		static void on_stop( void* context, std::int32_t tick ) {
			static_cast< recorder_t* >( context )->add( "stop", tick );
		}

		static void on_pause( void* context, std::int32_t tick ) {
			static_cast< recorder_t* >( context )->add( "pause", tick );
		}

		static void on_resume( void* context, std::int32_t tick ) {
			static_cast< recorder_t* >( context )->add( "resume", tick );
		}

		listener_t listener( ) {
			listener_t out{ };
			out.m_context = this;
			out.m_start   = on_start;
			out.m_split   = on_split;
			out.m_stop    = on_stop;
			out.m_pause   = on_pause;
			out.m_resume  = on_resume;

			return out;
		}
	};

	inline game_state_t state_at( std::int32_t tick, vector_t blue, vector_t orange, bool orange_known = true ) {
		game_state_t state{ };
		state.m_tick               = tick;
		state.m_player.m_position  = blue;
		state.m_player.m_known     = true;
		state.m_partner.m_position = orange;
		state.m_partner.m_known    = orange_known;

		return state;
	}

	inline rule_t rule_of( const char* name, rule_kind_t kind, action_t action = action_t::inherit ) {
		rule_t made;
		made.m_name   = name;
		made.m_kind   = kind;
		made.m_action = action;

		return made;
	}

	// appends a rule and hands it back to be filled in.
	inline rule_t& add_rule( trigger_set_t& set, const char* name, rule_kind_t kind,
	                         action_t action = action_t::inherit ) {
		set.m_rules.push_back( rule_of( name, kind, action ) );

		return set.m_rules.back( );
	}

	// test_engine.cpp's camera: at (10, 20, 30) looking along +x, 90
	// degrees wide, near 4 and far 4096, on a 1280 x 720 screen.
	inline view_matrix_t camera( ) {
		const float near_plane = 4.0f, far_plane = 4096.0f;
		const float a = far_plane / ( far_plane - near_plane ),
		            b = -near_plane * far_plane / ( far_plane - near_plane );

		return { { { 0, -1, 0, 20 }, { 0, 0, 1, -30 }, { a, 0, 0, -10 * a + b }, { 1, 0, 0, -10 } } };
	}
}
