#include "abi.h"
#include "coop/coop_spawn.h"
#include "tests.h"

#include <cstring>
#include <string>
#include <vector>

// the hold of coop_spawn_fix at a level's start: when it comes, and the game's pause image during it.
namespace p2sr::tests {
	namespace {
		// a game with cl_showpausedimage. like the engine, it refuses to change it inside a line of the server's.
		struct fake_game_t {
			static inline sdk::ConVar m_variable{ { "", "", 0 }, nullptr, nullptr, nullptr, nullptr, 0, 0.0f, 0 };
			static inline std::string m_value;
			static inline bool        m_in_line{ };
			static inline int         m_refused{ };

			static void set( const std::string& value ) {
				m_value                = value;
				m_variable.m_pParent   = &m_variable;
				m_variable.m_pszString = m_value.data( );
			}

			// cl_showpausedimage <value>.
			static void __fastcall execute( void*, __edx, const char* line ) {
				if( m_in_line )
					++m_refused;
				else
					set( std::strchr( line, ' ' ) + 1 );
			}
		};

		// the seconds from the notice to the hold, at this frame rate; -1 when it never comes.
		float seconds_to_hold( int fps ) {
			const float frame_time = 1.0f / static_cast< float >( fps );
			float       noticed{ };

			for( int frame = 0; frame < fps; ++frame ) {
				noticed += frame_time;
				if( spawn_hold_step( true, 0.25f, false, false, noticed, 0.0f ) == spawn_hold_step_t::hold )
					return noticed;
			}

			return -1.0f;
		}

		// orange has the same time to hide its image at every frame rate of the host's.
		bool test_hold_notice( ) {
			for( const int fps : { 60, 300, 999 } ) {
				const float seconds    = seconds_to_hold( fps );
				const float frame_time = 1.0f / static_cast< float >( fps );

				if( seconds < spawn_hold_notice_seconds || seconds > spawn_hold_notice_seconds + 1.5f * frame_time )
					return false;
			}

			return true;
		}

		// what the host's line says is done on the next frame, as the engine refuses it in the line; the player's own
		// value comes back.
		bool test_paused_image( ) {
			using game_t = fake_game_t;

			std::vector< void* > table( 256 );
			void**               object = table.data( );
			auto* const          engine = reinterpret_cast< sdk::IVEngineClient* >( &object );

			*( &engine->ExecuteClientCmd ).m_slot = reinterpret_cast< void* >( &game_t::execute );

			for( const char* own : { "1", "0" } ) {
				PausedImage image;
				image.use( engine, &game_t::m_variable );
				game_t::set( own );
				game_t::m_refused = 0;

				// the line that a hold comes, and the next frame.
				game_t::m_in_line = true;
				image.hide( true );
				game_t::m_in_line = false;

				if( image.hidden( ) )
					return false;

				image.frame( );
				if( !image.hidden( ) || game_t::m_value != "0" )
					return false;

				// the line that it is over.
				game_t::m_in_line = true;
				image.hide( false );
				game_t::m_in_line = false;

				image.frame( );
				if( image.hidden( ) || game_t::m_value != own || game_t::m_refused != 0 )
					return false;
			}

			return true;
		}

		constexpr test_t tests[]{
		    { "coop_spawn_hold_notice", test_hold_notice },
		    { "coop_spawn_paused_image", test_paused_image },
		};
	}

	const add_tests_t add{ tests };
}
