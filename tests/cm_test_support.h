#pragma once

#include "challenge_mode/cm_model.h"
#include "events.h"
#include "store.h"
#include "test_support.h"
#include "text.h"
#include "run/timer.h"

#include <cstdio>
#include <cstring>
#include <string>

// what the test files split from test_cm.cpp share.
namespace p2sr::tests {
	inline constexpr const char* dash = "\xE2\x80\x94";

	// prints the checks that failed, by their place in the list.
	inline bool all_checks( const char* what, std::initializer_list< bool > results ) {
		bool        all   = true;
		std::size_t index = 0;

		for( const bool result : results ) {
			if( !result )
				std::printf( "  %s check %zu failed\n", what, index );

			all = all && result;
			++index;
		}

		return all;
	}

	// a store in a temp folder, read back after the worker wrote it.
	struct cm_store_t {
		TempFolder m_folder{ "cm" };
		Store      m_store;

		~cm_store_t( ) {
			m_store.close( );
		}

		void record( const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t started_at = 0 ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, map );
			copy_text( attempt.m_category, timer::cm_category );
			attempt.m_result     = result;
			attempt.m_ticks      = ticks;
			attempt.m_started_at = started_at;
			m_store.record_attempt( attempt, nullptr, 0 );
		}

		// chapter 1: Container Ride and Portal Carousel (9.41, three
		// attempts) have PBs. chapter 9: every chamber has one.
		bool fill( ) {
			if( !m_store.open( m_folder.path( ) ) )
				return false;

			record( "sp_a1_intro1", attempt_result_t::finished, 835 );
			record( "sp_a1_intro2", attempt_result_t::reset, 300 );
			record( "sp_a1_intro2", attempt_result_t::finished, 572 );
			record( "sp_a1_intro2", attempt_result_t::finished, 565 );

			for( const char* map : { "sp_a4_finale1", "sp_a4_finale2", "sp_a4_finale3", "sp_a4_finale4" } )
				record( map, attempt_result_t::finished, 1000 );

			m_store.close( );
			return m_store.open( m_folder.path( ) );
		}
	};

	// the boards know Portal Carousel: WR 8.83 (530 ticks), rank 142.
	inline bool fake_board( void*, const char* map, cm::board_entry_t& entry ) {
		if( std::strcmp( map, "sp_a1_intro2" ) != 0 )
			return false;

		entry = { 530, 142 };
		return true;
	}

	// what the panel's buttons did, in order.
	struct finish_log_t {
		std::string m_log;
		bool        m_can_pause{ true };  // what m_pause answers
		bool        m_paused{ };          // what m_paused answers
	};

	inline bool finish_action( void* context, const char* name ) {
		static_cast< finish_log_t* >( context )->m_log += std::string( name ) + ";";
		return true;
	}

	// the finish screen's actions, logged by name.
	inline bool log_restart( void* context ) {
		return finish_action( context, "restart" );
	}

	inline bool log_leave( void* context ) {
		return finish_action( context, "leave" );
	}

	inline bool log_next( void* context, const char* map ) {
		return finish_action( context, ( std::string( "next " ) + map ).c_str( ) );
	}

	inline bool log_pause( void* context ) {
		finish_action( context, "pause" );
		return static_cast< finish_log_t* >( context )->m_can_pause;
	}

	inline void log_resume( void* context ) {
		finish_action( context, "resume" );
	}

	inline bool log_paused( void* context ) {
		return static_cast< finish_log_t* >( context )->m_paused;
	}

	// one frame with the game in that state.
	inline void step_frame( Events& events, game_state_t& state ) {
		events.dispatch( frame_event_t{ 0, 0.0f, &state } );
	}
}
