// the finished courses of a running Solo Co-op hub: what the game's own readers make of the list, and when it is
// written at all. a mistake here would reach a player's saved progress, achievements or taunts.

#include "bridge/finished_courses.h"
#include "fake_object.h"
#include "match_lobby.h"
#include "matchmaking/match_framework.h"
#include "tests.h"

#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		constexpr std::size_t course_maps[]{ 6, 8, 8, 9, 8, 9 };

		// IMatchFramework::GetMatchSession's slot.
		constexpr std::size_t session_slot{ 12 };

		// -- the game's readers, as docs/re/coop_campaign.md has them --

		bool map_done( const finished_maps_t& list, std::size_t player, std::size_t course, std::size_t map ) {
			return list[ player * 96 + course * 16 + map ] != 0;
		}

		// a player has every map of the course: the hub asks for its achievement.
		bool player_has( const finished_maps_t& list, std::size_t player, std::size_t course ) {
			for( std::size_t map = 0; map < course_maps[ course ]; ++map ) {
				if( !map_done( list, player, course, map ) )
					return false;
			}

			return true;
		}

		// how many of its maps one or the other player has.
		std::size_t maps_either_has( const finished_maps_t& list, std::size_t course ) {
			std::size_t count{ };

			for( std::size_t map = 0; map < course_maps[ course ]; ++map ) {
				if( map_done( list, 0, course, map ) || map_done( list, 1, course, map ) )
					++count;
			}

			return count;
		}

		// GetHighestActiveBranch: the course the hub reveals.
		std::int32_t highest_course( const finished_maps_t& list ) {
			std::int32_t highest{ 1 };
			std::size_t  whole{ };

			for( std::size_t course = 0; course < 5; ++course ) {
				const std::size_t maps = maps_either_has( list, course );

				if( maps == course_maps[ course ] ) {
					highest = static_cast< std::int32_t >( course ) + 2;
					++whole;
				}
				else if( maps != 0 )
					highest = static_cast< std::int32_t >( course ) + 1;
			}

			return whole == 5 ? highest + 1 : highest;
		}

		// -- the lists --

		bool test_marked_maps( ) {
			const finished_maps_t list = marked_maps( );

			for( std::size_t place = 0; place < list.size( ); ++place ) {
				const std::size_t course = place / 16 % 6;
				if( list[ place ] != ( place % 16 < course_maps[ course ] ? 1 : 0 ) )
					return false;
			}

			// with every course finished the hub reveals nothing.
			return highest_course( list ) == 7;
		}

		// the courses after the finished ones, and what isn't a map, stay empty.
		bool only_these_courses( const finished_maps_t& list, std::size_t courses ) {
			for( std::size_t place = 0; place < list.size( ); ++place ) {
				const std::size_t course = place / 16 % 6;
				const bool        real   = course < courses && place % 16 < course_maps[ course ];

				if( list[ place ] > 1 || ( !real && list[ place ] != 0 ) )
					return false;
			}

			return true;
		}

		bool test_finished_maps( ) {
			for( std::int32_t count = 0; count <= FinishedCourses::most; ++count ) {
				const finished_maps_t list    = finished_maps( count );
				const std::size_t     courses = static_cast< std::size_t >( count );

				// the reveal is the next course's.
				if( highest_course( list ) != count + 1 || !only_these_courses( list, courses ) )
					return false;

				for( std::size_t course = 0; course < courses; ++course ) {
					// finished between them, and by neither alone: no achievement.
					if( maps_either_has( list, course ) != course_maps[ course ] )
						return false;

					if( player_has( list, 0, course ) || player_has( list, 1, course ) )
						return false;

					// each has the course's last map: no taunt.
					const std::size_t last = course_maps[ course ] - 1;
					if( !map_done( list, 0, course, last ) || !map_done( list, 1, course, last ) )
						return false;
				}
			}

			// no such count: nothing finished.
			return finished_maps( -1 ) == finished_maps_t{ } && finished_maps( 5 ) == finished_maps_t{ };
		}

		// -- the write --

		// the list goes in for the game's own marking alone, and nothing beside it changes.
		bool test_replace_marked( ) {
			constexpr std::size_t       guard{ 8 };
			std::vector< std::uint8_t > memory( finished_maps_t{ }.size( ) + 2 * guard, 0xaa );
			std::uint8_t* const         list   = memory.data( ) + guard;
			const finished_maps_t       marked = marked_maps( );
			std::memcpy( list, marked.data( ), marked.size( ) );

			// a count that there isn't.
			if( replace_marked( list, -1 ) || replace_marked( list, 5 ) || replace_marked( nullptr, 4 ) )
				return false;

			// it is written, and isn't the marking any more.
			const finished_maps_t finished = finished_maps( 4 );
			if( !replace_marked( list, 4 ) || std::memcmp( list, finished.data( ), finished.size( ) ) != 0 )
				return false;

			if( replace_marked( list, 4 ) )
				return false;

			for( std::size_t beside = 0; beside < guard; ++beside ) {
				if( memory[ beside ] != 0xaa || memory[ memory.size( ) - 1 - beside ] != 0xaa )
					return false;
			}

			return true;
		}

		// the way back: only from the list of this very count.
		bool test_restore_marked( ) {
			for( std::int32_t count = 0; count <= FinishedCourses::most; ++count ) {
				finished_maps_t list = finished_maps( count );

				if( restore_marked( list.data( ), count == 0 ? 4 : count - 1 ) || list != finished_maps( count ) )
					return false;

				if( !restore_marked( list.data( ), count ) || list != marked_maps( ) )
					return false;

				// one byte of it changed by the game: it isn't ours any more.
				list = finished_maps( count );
				list[ 95 ] ^= 1;
				const finished_maps_t before = list;

				if( restore_marked( list.data( ), count ) || list != before )
					return false;
			}

			finished_maps_t none{ };
			return !restore_marked( nullptr, 4 ) && !restore_marked( none.data( ), -1 ) && !restore_marked( none.data( ), 5 );
		}

		// any other list stays as it is.
		bool test_other_lists( ) {
			// each byte changed in turn.
			for( std::size_t place = 0; place < finished_maps_t{ }.size( ); ++place ) {
				finished_maps_t list = marked_maps( );
				list[ place ] ^= 1;
				const finished_maps_t before = list;

				if( replace_marked( list.data( ), 4 ) || list != before )
					return false;
			}

			// nothing marked, and everything one byte further on.
			finished_maps_t       none{ };
			finished_maps_t       shifted{ };
			const finished_maps_t marked = marked_maps( );
			std::memcpy( shifted.data( ) + 1, marked.data( ), marked.size( ) - 1 );
			const finished_maps_t before = shifted;

			return !replace_marked( none.data( ), 4 ) && none == finished_maps_t{ } &&
			       !replace_marked( shifted.data( ), 4 ) && shifted == before;
		}

		// -- when --

		// a hub's rules with the list 5 bytes in, and the match framework.
		struct hub_rig_t {
			static constexpr std::int32_t offset{ 5 };

			hub_rig_t( ) {
				m_framework.m_table[ session_slot ] = reinterpret_cast< void* >( &note0< session_slot > );
				m_courses.use( &m_current, offset, reinterpret_cast< sdk::IMatchFramework* >( &m_framework ) );
				mark( );
			}

			void mark( ) {
				const finished_maps_t marked = marked_maps( );
				std::memcpy( m_rules + offset, marked.data( ), marked.size( ) );
			}

			bool holds( const finished_maps_t& list ) const {
				return std::memcmp( m_rules + offset, list.data( ), list.size( ) ) == 0;
			}

			// a reason was given and the marking is still there.
			bool refuses( const FinishedCourses::level_t& level ) {
				return m_courses.write( m_rules, level ) && holds( marked_maps( ) );
			}

			fake_object_t   m_framework;
			FinishedCourses m_courses;
			std::uint8_t    m_rules[ 256 ]{ };
			void*           m_current{ m_rules };  // the server's pointer to its rules
		};

		constexpr FinishedCourses::level_t hub{ "mp_coop_lobby_3", true, true };

		bool test_counts( ) {
			hub_rig_t        rig;
			FinishedCourses& courses = rig.m_courses;

			for( std::int32_t count = 0; count <= FinishedCourses::most; ++count ) {
				if( !courses.want( count ) || !courses.on( ) || courses.wanted( ) != count )
					return false;
			}

			// a count there isn't turns it off.
			for( const std::int32_t bad : { -2, 5, 6, 100 } ) {
				if( !courses.want( 4 ) || courses.want( bad ) || courses.on( ) )
					return false;
			}

			// off is a value of its own.
			if( !courses.want( 0 ) || !courses.want( FinishedCourses::off ) || courses.on( ) )
				return false;

			// without the list or the match framework it can't go on.
			FinishedCourses unknown;
			const bool      never     = unknown.want( 4 );
			auto* const     framework = reinterpret_cast< sdk::IMatchFramework* >( &rig.m_framework );
			unknown.use( &rig.m_current, hub_rig_t::offset, nullptr );
			const bool no_framework = unknown.want( 4 );
			unknown.use( nullptr, hub_rig_t::offset, framework );
			const bool no_rules = unknown.want( 4 );
			unknown.use( &rig.m_current, 0, framework );

			return !never && !no_framework && !no_rules && !unknown.want( 4 ) && !unknown.on( ) &&
			       unknown.want( FinishedCourses::off );
		}

		// written at each start of the hub, once the game marked every map again.
		bool test_hub_starts( ) {
			for( std::int32_t count = 0; count <= FinishedCourses::most; ++count ) {
				hub_rig_t rig;
				rig.m_courses.want( count );

				if( rig.m_courses.write( rig.m_rules, hub ) || !rig.holds( finished_maps( count ) ) )
					return false;

				rig.mark( );
				if( rig.m_courses.write( rig.m_rules, hub ) || !rig.holds( finished_maps( count ) ) )
					return false;
			}

			return true;
		}

		bool test_refusals( ) {
			hub_rig_t rig;

			// off, it doesn't even ask for the session.
			if( !rig.refuses( hub ) || rig.m_framework.m_slot != -1 )
				return false;

			rig.m_courses.want( 4 );

			// a course's level, a guest, an online game, and no rules.
			if( !rig.refuses( { "mp_coop_doors", true, true } ) || !rig.refuses( { nullptr, true, true } ) )
				return false;

			if( !rig.refuses( { hub.m_map, false, true } ) || !rig.refuses( { hub.m_map, true, false } ) )
				return false;

			if( !rig.m_courses.write( nullptr, hub ) )
				return false;

			// rules that aren't the server's own: the way back wouldn't find them.
			rig.m_current         = &rig;
			const bool other_ones = rig.refuses( hub );
			rig.m_current         = rig.m_rules;
			if( !other_ones || rig.m_courses.written( ) )
				return false;

			// a match session of any kind: its statistics could be saved.
			rig.m_framework.m_results[ session_slot ] = &rig;
			if( !rig.refuses( hub ) || !rig.m_framework.called( session_slot ) )
				return false;

			// and without one it is written.
			rig.m_framework.m_results[ session_slot ] = nullptr;
			return !rig.m_courses.write( rig.m_rules, hub ) && rig.holds( finished_maps( 4 ) );
		}

		// a session that opens after the write: the game's own marking comes back.
		bool test_put_back( ) {
			for( std::int32_t count = 0; count <= FinishedCourses::most; ++count ) {
				hub_rig_t        rig;
				FinishedCourses& courses = rig.m_courses;
				courses.want( count );

				// nothing of ours is there yet.
				if( courses.written( ) || courses.put_back( hub ) || courses.write( rig.m_rules, hub ) )
					return false;

				if( !courses.written( ) || courses.session( ) )
					return false;

				// a session, also once the setter is off.
				courses.want( FinishedCourses::off );
				rig.m_framework.m_results[ session_slot ] = &rig;
				if( !courses.session( ) || !courses.put_back( hub ) || !rig.holds( marked_maps( ) ) )
					return false;

				// once is enough.
				if( courses.put_back( hub ) )
					return false;
			}

			return true;
		}

		// where the list stays: not our level, no rules, or a count that was never written.
		bool test_put_back_elsewhere( ) {
			hub_rig_t        rig;
			FinishedCourses& courses = rig.m_courses;
			courses.want( 1 );
			if( courses.write( rig.m_rules, hub ) )
				return false;

			const bool elsewhere = courses.put_back( { "mp_coop_doors", true, true } ) ||
			                       courses.put_back( { hub.m_map, false, true } ) ||
			                       courses.put_back( { hub.m_map, true, false } );
			if( elsewhere || !rig.holds( finished_maps( 1 ) ) )
				return false;

			// between two levels.
			rig.m_current = nullptr;
			if( courses.put_back( hub ) )
				return false;

			rig.m_current = rig.m_rules;

			// an empty list is what new rules have too, and 0 courses were never written here.
			std::memset( rig.m_rules, 0, sizeof( rig.m_rules ) );
			if( courses.put_back( hub ) )
				return false;

			// a savestate brings an earlier count's list back.
			rig.mark( );
			courses.want( 2 );
			if( courses.write( rig.m_rules, hub ) )
				return false;

			const finished_maps_t earlier = finished_maps( 1 );
			std::memcpy( rig.m_rules + hub_rig_t::offset, earlier.data( ), earlier.size( ) );

			return courses.put_back( hub ) && rig.holds( marked_maps( ) );
		}

		// -- the saved values --

		void append_line( void* context, const char* line ) {
			*static_cast< std::string* >( context ) += std::string( line ) + ";";
		}

		// p2sr_coop_lobby saved: the coop maps and taunts, read and never written.
		bool test_print_saved( ) {
			fake_object_t player;
			player.m_table[ 5 ] = reinterpret_cast< void* >( &note1< 5 > );
			std::uint8_t       block[ 4 ]{ 0x00, 0x03, 0x00, 0xff };
			const std::uint8_t before[ 4 ]{ 0x00, 0x03, 0x00, 0xff };
			player.m_results[ 5 ] = block;
			auto* local           = reinterpret_cast< sdk::IPlayerLocal* >( &player );

			using field_t = sdk::TitleDataFieldsDescription_t;
			const field_t fields[]{ { "CFG.sys.volume", field_t::DB_TD1, field_t::DT_U8, 0 },
			                        { "MP.complete.mp_coop_start", field_t::DB_TD1, field_t::single_bit, 8 },
			                        { "MP.complete.mp_coop_doors", field_t::DB_TD1, field_t::single_bit, 17 },
			                        { "MP.taunt.own", field_t::DB_TD1, field_t::DT_U32, 0 },
			                        { "MP.taunt.own.Laugh", field_t::DB_TD1, field_t::single_bit, 9 },
			                        { "GI.lesson.zoom", field_t::DB_TD1, field_t::single_bit, 24 },
			                        {} };

			std::string text;
			const bool  read = MatchLobby::print_saved( fields, local, &append_line, &text );

			if( !read || std::memcmp( block, before, sizeof( block ) ) != 0 )
				return false;

			if( text != "saved MP.complete.mp_coop_start 1;saved MP.complete.mp_coop_doors 0;saved MP.taunt.own.Laugh 1;" )
				return false;

			// no description, player or values.
			if( MatchLobby::print_saved( nullptr, local, &append_line, &text ) ||
			    MatchLobby::print_saved( fields, nullptr, &append_line, &text ) )
				return false;

			player.m_results[ 5 ] = nullptr;
			return !MatchLobby::print_saved( fields, local, &append_line, &text );
		}

		constexpr test_t tests[]{
		    { "every coop map marked", &test_marked_maps },
		    { "finished courses for the hub", &test_finished_maps },
		    { "finished courses replace the marking", &test_replace_marked },
		    { "finished courses leave other lists", &test_other_lists },
		    { "finished courses give the marking back", &test_restore_marked },
		    { "finished courses counts", &test_counts },
		    { "finished courses at the hub's starts", &test_hub_starts },
		    { "finished courses refused", &test_refusals },
		    { "finished courses once a session opens", &test_put_back },
		    { "finished courses put back nowhere else", &test_put_back_elsewhere },
		    { "coop saved values", &test_print_saved },
		};
	}

	test_table_t finished_courses_tests( ) noexcept {
		return make_table( tests );
	}
}
