#include "coop_test_support.h"
#include "demo_support.h"
#include "demos/demo_stamps.h"
#include "demos/run_messages.h"
#include "files.h"
#include "fullgame/run_history.h"
#include "fullgame_test_support.h"
#include "game_maps.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

// a fullgame run told by its demos: every visit in order, what adds up to its time, its rules, and whose run it is.
namespace p2sr::tests {
	namespace {
		namespace stamp = demos::stamp;
		using fullgame::visit_end_t;
		using fullgame::visit_t;
		using stamp::run_state_t;

		// -- a run that is recorded --

		// one player's demos: a file per level, with what the client says of its run.
		struct recording_t {
			explicit recording_t( Events& events, const fullgame::Timer& timer, const game_state_t& state )
			    : m_timer( timer ), m_state( state ) {
				demos::stamps_sources_t sources = stamp_sources( events, m_sink );
				sources.m_context               = this;
				sources.m_run                   = &run_now;

				m_stamps.install( sources );
				m_stamps.flush_hashes( );
				m_sink.m_takes = false;
			}

			// what the client tells the demos of the run.
			static void run_now( void* context, demos::stamp_run_t& run ) {
				const auto& recording = *static_cast< const recording_t* >( context );
				const bool  sent      = recording.m_link && recording.m_link->sent_run( recording.m_timer.run_id( ) );

				run = demos::stamp_of( recording.m_timer, recording.m_state, sent );
			}

			void open( ) {
				m_sink.m_takes = true;
				m_sink.open( );
			}

			std::string path( std::size_t file ) const {
				return m_folder.file( std::to_string( file ).c_str( ) ) + ".dem";
			}

			// the file is over, and read back.
			stamp::report_t& close( bool continues = true ) {
				const std::string file = path( m_reports.size( ) );
				m_sink.close( file, continues );
				m_sink.m_takes = false;
				m_stamps.flush_hashes( );

				stamp::read_file( file, m_reports.emplace_back( ) );

				return m_reports.back( );
			}

			const fullgame::Timer& m_timer;
			const game_state_t&    m_state;
			const coop::Link*      m_link{ };  // a coop player's

			TempFolder                    m_folder{ "run_visits" };
			FakeSink                      m_sink;
			demos::DemoStamps             m_stamps;
			std::deque< stamp::report_t > m_reports;  // a further one leaves the ones before where they are
		};

		// a single player run, recorded from its first level on. the demos hear of each event before the timer, as in the
		// client.
		struct recorded_run_t {
			bool install( const char* category ) {
				return m_game.install( nullptr ) && m_game.m_timer.set_category( category, true );
			}

			// from the load to the level's first frame: the file opens in between.
			void load( const char* map, std::int32_t tick = 0 ) {
				copy_text( m_game.m_state.m_map, map );
				m_game.m_events.dispatch( map_loaded_event_t{ map } );
				m_demos.open( );
				m_game.m_events.dispatch( level_start_event_t{ map, tick } );
				m_game.frame( tick );
			}

			stamp::report_t& level_end( std::int32_t tick ) {
				m_game.level_end( tick );

				return m_demos.close( );
			}

			// a level that is played for so many ticks.
			stamp::report_t& play( const char* map, std::int32_t ticks ) {
				load( map );

				return level_end( ticks );
			}

			// the run's first map: 100 ticks from the start rule on.
			stamp::report_t& play_ride( ) {
				load( "sp_a1_intro1" );
				m_game.input( "camera_intro", "TeleportToView", "", 10 );

				return level_end( 110 );
			}

			fullgame_rig_t m_game;
			recording_t    m_demos{ m_game.m_events, m_game.m_timer, m_game.m_state };
		};

		// -- what a demo says --

		const stamp::told_run_t& last_run( const stamp::report_t& report ) {
			static const stamp::told_run_t none{ };

			return report.m_runs.empty( ) ? none : report.m_runs.back( );
		}

		bool ends_as( const stamp::report_t& report, run_state_t state, std::int32_t ticks, std::uint32_t visits ) {
			const stamp::told_run_t& run = last_run( report );

			if( run.m_state == state && run.m_ticks == ticks && run.m_count == visits )
				return true;

			std::printf( "  state %d at %d after %u visits\n", static_cast< int >( run.m_state ), run.m_ticks, run.m_count );

			return false;
		}

		// the last entry of this type has the text in it.
		bool says( const stamp::report_t& report, stamp::message_t type, const char* text ) {
			const stamp::entry_t* entry = stamp::find( report, type );
			const bool            found = entry && entry->m_value.find( text ) != std::string::npos;

			if( !found )
				std::printf( "  no \"%s\" in \"%s\"\n", text, entry ? entry->m_value.c_str( ) : "" );

			return found;
		}

		bool sums_up( const stamp::report_t& report, const char* text ) {
			const std::vector< std::string > lines = stamp::run_lines( report );
			const bool                       found = !lines.empty( ) && lines.back( ).find( text ) != std::string::npos;

			if( !found )
				std::printf( "  no \"%s\" in \"%s\"\n", text, lines.empty( ) ? "" : lines.back( ).c_str( ) );

			return found;
		}

		// -- long runs --

		// where a long run is on each visit, from 0: in the first chapters again and again, then at the moon.
		const char* long_run_map( std::size_t visit, std::size_t count ) {
			if( visit == 0 )
				return "sp_a1_intro1";

			return visit + 1 == count ? "sp_a4_finale4" : game_maps( )[ 1 + visit % 40 ].m_file;
		}

		// a run of so many visits, each a tick longer than the one before.
		void play_long( recorded_run_t& run, std::size_t count ) {
			run.play_ride( );

			for( std::size_t index = 1; index + 1 < count; ++index )
				run.play( long_run_map( index, count ), 100 + static_cast< std::int32_t >( index ) );

			run.load( "sp_a4_finale4" );
			run.m_game.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 99 + static_cast< std::int32_t >( count ) );
			run.m_demos.close( false );
		}

		// every visit's place, map and ticks.
		bool visits_as_played( const stamp::told_run_t& run, std::size_t count ) {
			std::int32_t total{ };

			for( const auto& [ number, visit ] : run.m_visits ) {
				total += 99 + static_cast< std::int32_t >( number );

				if( std::strcmp( visit.m_map, long_run_map( number - 1, count ) ) != 0 || visit.m_total != total )
					return false;
			}

			return run.m_visits.size( ) == count;
		}

		// the visits of each split are as long together as the split the demo lists for older readers.
		bool splits_as_listed( const stamp::told_run_t& run, const std::string& file ) {
			std::vector< std::int32_t > listed, splits;
			const std::string           bytes = read_text( file );
			stamp::run_segments( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), listed );

			for( const auto& [ number, visit ] : run.m_visits ) {
				splits.resize( visit.m_split + 1 );
				splits.back( ) += visit.m_ticks;
			}

			return splits == listed;
		}

		// 59, 60, 62 and 100 visits come back from the last demo, whatever the splits are grouped by.
		bool long_run_told( std::size_t count, bool chapters ) {
			recorded_run_t run;

			if( !run.install( "sp" ) )
				return false;

			run.m_game.split_by_chapter( chapters );
			play_long( run, count );

			const stamp::report_t&   last   = run.m_demos.m_reports.back( );
			const stamp::told_run_t& told   = last_run( last );
			const std::int32_t       ticks  = run.m_game.m_timer.ticks( );
			const auto               visits = static_cast< std::uint32_t >( count );
			const std::string        file   = run.m_demos.path( count - 1 );

			const bool played = visits_as_played( told, count );
			const bool splits = splits_as_listed( told, file );
			const bool ended  = ends_as( last, run_state_t::finished, ticks, visits );
			const bool rules  = says( last, stamp::message_run_rules, chapters ? "splits per chapter" : "splits per map" );

			if( !( played && splits && ended && rules && stamp::valid( last ) ) ) {
				std::printf( "  %zu, chapters %d: played=%d splits=%d\n", count, chapters, played, splits );
				return false;
			}

			return sums_up( last, "after them 0: " );
		}

		bool test_long_runs( ) {
			for( const std::size_t count : { 59, 60, 62, 100 } ) {
				if( !long_run_told( count, false ) || !long_run_told( count, true ) )
					return false;
			}

			return true;
		}

		// a run of 5000 visits, more than the timer has splits for. a part of them that is gone shows.
		bool test_missing_part( ) {
			fullgame::run_history_t history;

			for( std::int32_t visit = 1; visit <= 5000; ++visit ) {
				visit_t played{ };
				copy_text( played.m_map, visit % 2 ? "sp_a1_intro2" : "sp_a1_intro3" );
				played.m_ticks = 10;
				played.m_total = 10 * visit;
				fullgame::add_visit( history, played, 0 );
			}

			const run_id_t                            id{ 1 };
			const std::vector< stamp::MessageWriter > parts = stamp::run_visits( id, history, 0 );
			stamp::report_t                           whole, middle, end;

			// the bytes past a message's head and type, as the reader gets them.
			const std::size_t head = stamp::message( stamp::message_run_visits ).size( );

			for( std::size_t part = 0; part < parts.size( ); ++part ) {
				const stamp::message_reader_t reader{ parts[ part ].data( ), parts[ part ].size( ), head };
				stamp::tell_run( stamp::message_run_visits, reader, whole.m_runs );

				if( part != 1 )
					stamp::tell_run( stamp::message_run_visits, reader, middle.m_runs );

				if( part + 1 != parts.size( ) )
					stamp::tell_run( stamp::message_run_visits, reader, end.m_runs );
			}

			const bool all = last_run( whole ).m_visits.size( ) == 5000 && sums_up( whole, "all 5000 visits 50000" );

			return all && sums_up( middle, "INCOMPLETE, visits 53 to 104 of 5000 are missing" ) && sums_up( end, " to 5000 of 5000 are missing" );
		}

		// -- the rules --

		// a start, and what its demo says of it.
		struct start_case_t {
			const char*  m_category;
			const char*  m_start;
			const char*  m_target;
			const char*  m_input;
			const char*  m_parameter;
			std::int32_t m_offset;
			const char*  m_told;
		};

		constexpr start_case_t start_cases[]{
		    { "sp", "new_game", "camera_intro", "TeleportToView", "", 0,
		      "start new_game at camera_intro TeleportToView on sp_a1_intro1, with 0 ticks" },
		    { "sp", "container_ride", "camera_1", "TeleportPlayerToProxy", "", 16868,
		      "start container_ride at camera_1 TeleportPlayerToProxy on sp_a1_intro1, with 16868 ticks" },
		    { "sp", "vault", "@glados", "RunScriptCode", "GladosRelaxationVaultPowerUp()", 18980,
		      "start vault at @glados RunScriptCode GladosRelaxationVaultPowerUp() on sp_a1_intro1, with 18980 ticks" },
		    { "sp_ch6", "vault", nullptr, nullptr, nullptr, 4666, "start at the start of sp_a3_01, with 4666 ticks" },
		};

		// each demo says which rule began its run, with how many ticks, and what ends it.
		bool test_starts_told( ) {
			for( const start_case_t& start : start_cases ) {
				recorded_run_t run;

				if( !run.install( start.m_category ) || !run.m_game.m_timer.set_start_choice( start.m_start ) )
					return false;

				run.load( run.m_game.m_timer.category( ).m_first_map );

				if( start.m_target )
					run.m_game.input( start.m_target, start.m_input, start.m_parameter, 10 );

				const stamp::report_t& demo    = run.level_end( 110 );
				const std::int32_t     played  = start.m_target ? 100 : 110;
				const bool             chapter = std::strcmp( start.m_category, "sp_ch6" ) == 0;
				const char*            end     = chapter ? "end at the end of sp_a3_transition01"
				                                         : "end at @glados RunScriptCode BBPortalPlaced() on sp_a4_finale4";

				if( !says( demo, stamp::message_run_rules, start.m_told ) || !says( demo, stamp::message_run_rules, end ) )
					return false;

				if( last_run( demo ).m_offset != start.m_offset ||
				    !ends_as( demo, run_state_t::goes_on, start.m_offset + played, 1 ) )
					return false;
			}

			return true;
		}

		// no two categories read the same, and none changes without a new revision.
		bool test_rules_revision( ) {
			constexpr std::uint32_t    known{ 0xe266e3fa };
			std::vector< std::string > texts;
			std::uint32_t              sum{ };

			for( const fullgame::category_t& category : fullgame::categories ) {
				for( const fullgame::start_choice_t& start : fullgame::start_choices ) {
					fullgame::run_rules_t rules{ };
					rules.m_category = &category;
					rules.m_start    = &start;

					const std::string text = fullgame::rules_text( rules );
					sum                    = crc32( text.data( ), text.size( ), sum );

					if( category.m_start_choice || &start == fullgame::start_choices )
						texts.push_back( text );
				}
			}

			std::sort( texts.begin( ), texts.end( ) );
			const bool different = std::adjacent_find( texts.begin( ), texts.end( ) ) == texts.end( );

			if( sum != known )
				std::printf( "  a category's rules changed: raise category_revision, then the sum here is 0x%08x\n", sum );

			return different && sum == known;
		}

		// -- what happens on the way --

		// a map that isn't the run's waits, a reload is a visit of its own, and a reset keeps what was played.
		bool test_way_told( ) {
			recorded_run_t run;

			if( !run.install( "sp" ) )
				return false;

			// a workshop map in between adds nothing.
			run.play_ride( );
			const bool waits = ends_as( run.play( "workshop/1/other", 70 ), run_state_t::waits, 100, 1 );

			// a death in the second map.
			run.play( "sp_a1_intro2", 20 );
			const stamp::report_t&   again   = run.play( "sp_a1_intro2", 30 );
			const stamp::told_run_t& reload  = last_run( again );
			const bool               reloads = ends_as( again, run_state_t::goes_on, 150, 3 ) &&
			                     reload.m_visits.at( 3 ).m_time_here == 2 && reload.m_visits.at( 3 ).m_split == 1;

			// the player gives up as the third one comes in.
			run.load( "sp_a1_intro3" );
			run.m_game.m_timer.reset_run( );
			const stamp::report_t& given_up = run.level_end( 40 );
			const bool             reset    = ends_as( given_up, run_state_t::reset, 150, 4 ) &&
			                   says( given_up, stamp::message_run_state, "by a reset in the client" ) &&
			                   last_run( given_up ).m_visits.at( 4 ).m_end == visit_end_t::run_over;

			// the next run is another one, which a new game ends between two demos.
			const run_id_t first = last_run( given_up ).m_id;
			run.play_ride( );
			run.play( "sp_a1_intro2", 20 );
			const stamp::report_t& new_game = run.play_ride( );
			const bool             next     = new_game.m_runs.size( ) == 2 && new_game.m_runs[ 0 ].m_id != first &&
			                  new_game.m_runs[ 0 ].m_state == run_state_t::reset && new_game.m_runs[ 0 ].m_visits.size( ) == 2 &&
			                  new_game.m_runs[ 1 ].m_id != new_game.m_runs[ 0 ].m_id;

			if( !( waits && reloads && reset && next ) )
				std::printf( "  waits=%d reloads=%d reset=%d next=%d\n", waits, reloads, reset, next );

			return waits && reloads && reset && next;
		}

		// a challenge mode attempt between two levels has a time of its own: the run waits, and goes on with its history.
		bool test_attempt_between( ) {
			recorded_run_t run;
			Events&        events = run.m_game.m_events;

			if( !run.install( "sp" ) )
				return false;

			const run_id_t id = last_run( run.play_ride( ) ).m_id;

			// the attempt.
			run.m_game.m_state.m_challenge_mode = true;
			run.load( "sp_a1_intro3" );
			events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::challenge_mode, 60, default_interval_per_tick, 1.0 } );
			const stamp::report_t& attempt = run.level_end( 80 );
			const bool             waits   = ends_as( attempt, run_state_t::waits, 100, 1 ) && last_run( attempt ).m_id == id &&
			                   says( attempt, stamp::message_timer, "cm 60" );

			// the run again.
			run.m_game.m_state.m_challenge_mode = false;
			run.load( "sp_a4_finale4" );
			run.m_game.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );
			const stamp::report_t& last = run.m_demos.close( false );

			return waits && ends_as( last, run_state_t::finished, 190, 2 ) && last_run( last ).m_id == id &&
			       says( last, stamp::message_run_state, "by its end rule" ) && sums_up( last, "all 2 visits 190" );
		}

		// time that counts without a level is said apart: loads, when the player lets them count.
		bool test_adjusted_told( ) {
			recorded_run_t run;

			if( !run.install( "sp" ) )
				return false;

			run.play_ride( );
			run.m_game.m_timer.set_load_removal( false );
			run.m_game.m_state.m_loading = true;
			run.m_game.frame( 0, 0.5f );
			run.m_game.m_state.m_loading = false;

			const stamp::report_t& demo  = run.play( "sp_a1_intro2", 20 );
			const visit_t&         visit = last_run( demo ).m_visits.at( 2 );

			return visit.m_ticks == 20 && visit.m_adjusted >= 30 && visit.m_total == 120 + visit.m_adjusted &&
			       says( demo, stamp::message_run_rules, "; loads count" ) && sums_up( demo, "after them 0: " );
		}

		// -- two players --

		struct recorded_pair_t {
			bool install( ) {
				m_host.m_link  = &m_pair.m_host.m_link;
				m_guest.m_link = &m_pair.m_guest.m_link;

				if( !m_pair.install( ) || !m_pair.m_host.m_fullgame.set_category( "coop_any", false ) )
					return false;

				m_pair.m_host.m_state.m_challenge_mode  = false;
				m_pair.m_guest.m_state.m_challenge_mode = false;

				return true;
			}

			static void load( player_t& player, recording_t& demos, const char* map ) {
				player.m_state.m_tick = 0;
				copy_text( player.m_state.m_map, map );
				player.m_events.dispatch( map_loaded_event_t{ map } );
				demos.open( );
				player.m_events.dispatch( level_start_event_t{ map, 0 } );
			}

			void load( const char* map ) {
				load( m_pair.m_host, m_host, map );
				load( m_pair.m_guest, m_guest, map );
			}

			// both are in the level until tick, then their files are over.
			void level_end( std::int32_t tick ) {
				for( player_t* player : { &m_pair.m_host, &m_pair.m_guest } ) {
					player->frame( tick );
					player->level_end( );
				}

				m_host.close( );
				m_guest.close( );
			}

			// the start rule, which only the host sees.
			void start( std::int32_t tick ) {
				m_pair.m_host.frame( tick );
				m_pair.m_host.m_fullgame.start( tick );
			}

			pair_t      m_pair;
			recording_t m_host{ m_pair.m_host.m_events, m_pair.m_host.m_fullgame, m_pair.m_host.m_state };
			recording_t m_guest{ m_pair.m_guest.m_events, m_pair.m_guest.m_fullgame, m_pair.m_guest.m_state };
		};

		// a run over two level changes: both players' demos have the same run, visit for visit, and say that they do.
		bool test_pair_told( ) {
			recorded_pair_t two;

			if( !two.install( ) )
				return false;

			// the first level, from the start rule on.
			two.load( "mp_coop_start" );
			two.start( 100 );
			two.m_pair.deliver_all( );
			two.level_end( 400 );

			for( const char* map : { "mp_coop_lobby_3", "mp_coop_doors" } ) {
				two.load( map );
				two.m_pair.deliver_all( );
				two.level_end( 200 );
			}

			// the host resets it, and the next run is another one.
			two.load( "mp_coop_race_2" );
			two.m_pair.deliver_all( );
			two.m_pair.m_host.frame( 50 );
			two.m_pair.m_guest.frame( 50 );
			two.m_pair.m_host.m_fullgame.reset_run( );
			two.start( 60 );
			two.m_pair.deliver_all( );
			two.level_end( 100 );

			// each pair of files.
			const run_id_t id = last_run( two.m_host.m_reports.front( ) ).m_id;

			for( std::uint32_t file = 0; file < 3; ++file ) {
				const stamp::report_t& host  = two.m_host.m_reports[ file ];
				const stamp::report_t& guest = two.m_guest.m_reports[ file ];
				const std::int32_t     ticks = 300 + 200 * static_cast< std::int32_t >( file );

				if( last_run( host ).m_id != id || last_run( guest ).m_id != id )
					return false;

				if( !ends_as( host, run_state_t::goes_on, ticks, file + 1 ) ||
				    !ends_as( guest, run_state_t::goes_on, ticks, file + 1 ) )
					return false;

				if( !says( host, stamp::message_run_side, "host: sent this run id" ) ||
				    !says( guest, stamp::message_run_side, "guest: got this run id from the host" ) )
					return false;
			}

			// the last one has the end of the first run and the start of the next.
			const std::vector< stamp::told_run_t >& host  = two.m_host.m_reports.back( ).m_runs;
			const std::vector< stamp::told_run_t >& guest = two.m_guest.m_reports.back( ).m_runs;

			if( host.size( ) != 2 || guest.size( ) != 2 )
				return false;

			const bool first = host[ 0 ].m_id == id && guest[ 0 ].m_id == id && host[ 0 ].m_state == run_state_t::reset &&
			                   guest[ 0 ].m_state == run_state_t::reset && guest[ 0 ].m_ticks == 750;
			const bool next = host[ 1 ].m_id != id && guest[ 1 ].m_id == host[ 1 ].m_id;

			return first && next;
		}

		// the host's id comes after its start: the guest's demo says which one it had until then.
		bool test_late_id_told( ) {
			recorded_pair_t two;

			if( !two.install( ) )
				return false;

			two.load( "mp_coop_start" );
			two.start( 100 );
			two.m_pair.deliver( 1 );
			two.m_pair.m_guest.frame( 110 );
			const run_id_t own = two.m_pair.m_guest.m_fullgame.run_id( );
			two.m_pair.deliver( 0 );
			two.m_pair.m_guest.frame( 120 );
			two.level_end( 400 );

			const stamp::report_t& guest = two.m_guest.m_reports.back( );
			const std::string      late  = "until the host's id came " + hex_text( own.data( ), own.size( ) );

			return last_run( guest ).m_id == last_run( two.m_host.m_reports.back( ) ).m_id &&
			       last_run( guest ).m_id != own && says( guest, stamp::message_run_side, late.c_str( ) ) &&
			       ends_as( guest, run_state_t::goes_on, 300, 1 );
		}

		// what the host didn't send is said as missing, in every file.
		bool test_unresolved_told( ) {
			recorded_pair_t two;

			if( !two.install( ) )
				return false;

			// nothing comes, then the start without an id.
			two.load( "mp_coop_start" );
			two.level_end( 50 );
			const bool nothing = says( two.m_guest.m_reports.back( ), stamp::message_run_side, "UNRESOLVED, no run came from the host" );

			two.load( "mp_coop_start" );
			two.start( 100 );
			two.m_pair.deliver( 1 );
			two.level_end( 400 );
			two.load( "mp_coop_lobby_3" );
			two.level_end( 100 );

			// both files have the guest's own id.
			const std::deque< stamp::report_t >& files = two.m_guest.m_reports;
			const bool                           own   = last_run( files[ 1 ] ).m_id == last_run( files[ 2 ] ).m_id &&
			                 last_run( files[ 1 ] ).m_id != last_run( two.m_host.m_reports.back( ) ).m_id;
			const bool said = says( files[ 1 ], stamp::message_run_side, "UNRESOLVED, no run id came from the host" ) &&
			                  says( files[ 2 ], stamp::message_run_side, "UNRESOLVED, no run id came from the host" );

			// the host sent the id, and says no more than that.
			const bool host = says( two.m_host.m_reports.back( ), stamp::message_run_side, "host: sent this run id" );

			// a partner without the client is never sent a run.
			recorded_pair_t stock;

			if( !stock.install( ) )
				return false;

			stock.m_pair.m_host.m_partner = coop_partner_t::stock;
			stock.load( "mp_coop_start" );
			stock.start( 100 );
			stock.level_end( 200 );

			return nothing && own && said && host &&
			       says( stock.m_host.m_reports.back( ), stamp::message_run_side, "host: UNRESOLVED, no partner's client" );
		}

		// a guest that loses the host and comes back is in the same run, with what it saw of it before.
		bool test_reconnect_told( ) {
			recorded_pair_t two;

			if( !two.install( ) )
				return false;

			two.load( "mp_coop_start" );
			two.start( 100 );
			two.m_pair.deliver_all( );
			two.m_pair.m_guest.frame( 250 );
			two.m_pair.m_guest.m_role = coop_role_t::none;
			two.level_end( 400 );
			const stamp::report_t& lost = two.m_guest.m_reports.back( );
			const bool             gone = ends_as( lost, run_state_t::reset, 300, 1 ) &&
			                  says( lost, stamp::message_run_state, "by losing the coop host" );

			// back in the next level: the host sends the run anew.
			two.m_pair.m_guest.m_role = coop_role_t::guest;
			two.load( "mp_coop_lobby_3" );
			two.m_pair.m_delivered = 0;
			two.m_pair.deliver_all( );
			two.level_end( 100 );

			const stamp::report_t& back = two.m_guest.m_reports.back( );

			return gone && last_run( back ).m_id == last_run( lost ).m_id && ends_as( back, run_state_t::goes_on, 400, 2 ) &&
			       sums_up( back, "all 2 visits 400" );
		}

		// -- a guest, told what the host's client sends --

		constexpr run_id_t host_run{ 1 };
		constexpr run_id_t other_run{ 2 };

		struct guest_run_t {
			guest_run_t( ) {
				for( const cm_map_t& map : cm_maps ) {
					if( map.m_mode == cm_mode_t::coop && map.m_chapter <= 5 )
						m_chambers.push_back( map.m_file );
				}
			}

			// the host's run starts while the guest is on its first map.
			bool install( const char* category ) {
				m_category                 = category;
				m_game.m_state.m_coop_role = coop_role_t::guest;

				if( !m_game.install( m_folder.path( ) ) )
					return false;

				m_game.load( any_category( category )->m_first_map, 0 );

				return follow( host_run );
			}

			bool follow( const run_id_t& id ) {
				return m_timer.follow_start( m_category, 0, id );
			}

			// the chambers from first on, up to the one before last.
			void play( std::size_t first, std::size_t last ) {
				for( std::size_t chamber = first; chamber < last; ++chamber ) {
					m_game.level_end( 100 );
					m_game.load( m_chambers[ chamber ], 0 );
				}
			}

			void lose_host( ) {
				m_timer.follow_stop( m_timer.ticks( ), false, "losing the coop host" );
				m_game.level_end( 100 );
			}

			// into the chamber the host is in now. the run comes before the level starts or after it.
			bool come_back( std::size_t chamber, const run_id_t& id, bool loading = false ) {
				if( loading && !follow( id ) )
					return false;

				m_game.load( m_chambers[ chamber ], 0 );

				return loading || follow( id );
			}

			// the host's finish. is the run in the guest's store?
			bool finish_stored( ) {
				m_timer.follow_stop( 9000, true, "the coop host's finish" );

				chamber_stats_t stats{ };
				const bool      found = m_game.flush( m_folder.path( ) ) &&
				                   m_game.m_store.chamber( "mp_coop_start", "fullgame:coop_amc", stats );

				return found && stats.m_finished == 1 && stats.m_pb_ticks == 9000;
			}

			const char*                m_category{ };
			std::vector< const char* > m_chambers;  // the main courses'
			TempFolder                 m_folder{ "guest_run" };
			fullgame_rig_t             m_game;
			fullgame::Timer&           m_timer{ m_game.m_timer };
		};

		// a guest whose own category is another one sees its finish until the next map or the menu.
		bool test_finish_stays( ) {
			for( const bool menu : { false, true } ) {
				guest_run_t guest;
				Config&     config = guest.m_game.m_config;

				if( !guest.install( "coop_any" ) )
					return false;

				fullgame::Timer& timer = guest.m_timer;
				timer.follow_split( "Calibration", 300 );
				guest.play( 0, 1 );
				timer.follow_split( "Doors", 500 );
				timer.follow_stop( 500, true, "the coop host's finish" );

				// another setting of the timer's changes nothing either.
				const bool chosen = config.set_toggle( config.find( fullgame::chapter_splits_setting ), true );
				guest.m_game.frame( 300 );
				const bool stays = text_is( timer.category( ).m_id, "coop_any" ) && timer.ticks( ) == 500 && timer.run_here( ) &&
				                   split_is( timer, 0, "Calibration", 300 ) && split_is( timer, 1, "Doors", 500 );

				// on to the next map, or out of the game.
				guest.m_game.level_end( 400 );

				if( menu ) {
					guest.m_game.m_state.m_map[ 0 ] = '\0';
					guest.m_game.frame( 0 );
				}
				else
					guest.m_game.load( "mp_coop_lobby_3", 0 );

				const bool back = text_is( timer.category( ).m_id, fullgame::default_category );

				if( !( chosen && stays && back ) ) {
					std::printf( "  menu=%d chosen=%d stays=%d back=%d\n", menu, chosen, stays, back );
					return false;
				}
			}

			return true;
		}

		// the host's next run has its own category, and its reset gives the guest's back at once.
		bool test_finish_then_run( ) {
			guest_run_t guest;

			if( !guest.install( "coop_any" ) )
				return false;

			guest.m_timer.follow_stop( 500, true, "the coop host's finish" );
			guest.m_category = "coop_amc";

			if( !guest.follow( other_run ) || !text_is( guest.m_timer.category( ).m_id, "coop_amc" ) )
				return false;

			guest.lose_host( );

			return text_is( guest.m_timer.category( ).m_id, fullgame::default_category );
		}

		// back in the same run, the chambers from before the drop count.
		bool test_comes_back_stored( ) {
			for( const bool loading : { false, true } ) {
				guest_run_t guest;

				if( !guest.install( "coop_amc" ) )
					return false;

				guest.play( 0, 5 );
				guest.lose_host( );

				if( !guest.come_back( 5, host_run, loading ) )
					return false;

				guest.play( 6, guest.m_chambers.size( ) );

				if( !guest.finish_stored( ) || guest.m_timer.skipped_map( ) )
					return false;
			}

			return true;
		}

		// what the host played meanwhile is missing: a chamber at the finish, a course's level at once.
		bool test_comes_back_later( ) {
			guest_run_t guest;

			if( !guest.install( "coop_amc" ) )
				return false;

			guest.play( 0, 5 );
			guest.lose_host( );

			if( !guest.come_back( 6, host_run ) )
				return false;

			guest.play( 7, guest.m_chambers.size( ) );
			const bool missing = !guest.finish_stored( ) && guest.m_timer.skipped_map( );

			// course 1, which starts in the first chamber.
			for( const std::size_t chamber : { 2, 3 } ) {
				guest_run_t course;

				if( !course.install( "coop_c1" ) )
					return false;

				course.play( 1, 2 );
				course.lose_host( );

				if( !course.come_back( chamber, host_run ) || course.m_timer.skipped_map( ) != ( chamber == 3 ) )
					return false;
			}

			return missing;
		}

		// a mark against the run is still there after the drop, and isn't in the host's next run.
		bool test_comes_back_marked( ) {
			for( const bool same : { true, false } ) {
				guest_run_t guest;

				if( !guest.install( "coop_amc" ) )
					return false;

				// a setting that isn't legal and practice mode, each for a moment. then a map is left out.
				guest.m_game.set_cheats( true );
				guest.m_game.frame( 10 );
				guest.m_game.set_cheats( false );
				guest.m_game.m_client.apply_mode( run_mode_t::practice );
				guest.m_game.m_client.apply_mode( run_mode_t::run );
				guest.play( 0, 1 );
				guest.play( 2, 3 );
				guest.lose_host( );

				if( !guest.come_back( 3, same ? host_run : other_run ) )
					return false;

				const fullgame::Timer& timer = guest.m_timer;

				const bool cheats = ( timer.not_legal( ) & cheats_bit ) != 0;

				if( cheats != same || timer.practice( ) != same || timer.skipped_map( ) != same )
					return false;
			}

			return true;
		}

		constexpr test_t tests[]{
		    { "run visits long runs", test_long_runs },
		    { "run visits missing part", test_missing_part },
		    { "run visits starts", test_starts_told },
		    { "run visits rules revision", test_rules_revision },
		    { "run visits on the way", test_way_told },
		    { "run visits attempt between", test_attempt_between },
		    { "run visits adjusted", test_adjusted_told },
		    { "run visits coop pair", test_pair_told },
		    { "run visits late id", test_late_id_told },
		    { "run visits unresolved", test_unresolved_told },
		    { "run visits reconnect", test_reconnect_told },
		    { "run visits finish stays", test_finish_stays },
		    { "run visits finish then run", test_finish_then_run },
		    { "run visits comes back stored", test_comes_back_stored },
		    { "run visits comes back later", test_comes_back_later },
		    { "run visits comes back marked", test_comes_back_marked },
		};
	}

	const add_tests_t add{ tests };
}
