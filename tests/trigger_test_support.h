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

	inline std::size_t count_lines( const std::string& text, const char* start ) {
		std::istringstream stream( text );
		std::string        line;
		std::size_t        count = 0;

		while( std::getline( stream, line ) )
			count += line.rfind( start, 0 ) == 0;

		return count;
	}

	// import, then our own format: every rule of the original is there and reads back the same.
	inline bool round_trips( const std::string& original, const char* label ) {
		std::vector< trigger_set_t > sets;
		std::string                  error;

		if( !import_sar( original.data( ), original.size( ), sets, error ) || sets.empty( ) ) {
			std::printf( "  %s: import failed: %s\n", label, error.c_str( ) );
			return false;
		}

		std::size_t rules = 0;
		for( const trigger_set_t& set : sets )
			rules += set.m_rules.size( );

		if( rules != count_lines( original, "sar_speedrun_cc_rule" ) ) {
			std::printf( "  %s: a rule is missing after the import\n", label );
			return false;
		}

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
