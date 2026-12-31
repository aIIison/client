#include "bridge/coop_logic.h"
#include "bridge/gameplay_watch.h"
#include "demo_support.h"
#include "demos/demo_stamps.h"
#include "demos/stamp_summary.h"
#include "events.h"
#include "fake_object.h"
#include "linux_build.h"
#include "server/edict.h"
#include "server/entity_list.h"
#include "stability/entity_serials.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

// what a demo says of what happened in the level: a server of the test's own, watched as the game's is, and the demo
// read back.
namespace p2sr::tests {
	namespace {
		namespace stamp = demos::stamp;
		using texts_t   = std::vector< std::string >;

		// -- a server's entities --

		// where the fields of every entity here are.
		constexpr std::int32_t class_at{ 0x10 }, name_at{ 0x14 }, origin_at{ 0x18 }, velocity_at{ 0x24 };
		constexpr std::int32_t angles_at{ 0x30 }, pair_at{ 0x3c }, orange_at{ 0x3d }, active_at{ 0x3e }, shooter_at{ 0x40 };

		// an entity in its edict.
		class Thing {
		public:
			Thing( const char* class_name, const char* name ) {
				put( m_bytes, class_at, class_name );
				put( m_bytes, name_at, name );
				put( m_bytes, shooter_at, sdk::INVALID_EHANDLE_INDEX );

				constexpr std::size_t slot  = os::linux_build ? 6 : 5;
				m_unknown.m_table[ slot ]   = reinterpret_cast< void* >( &note0< slot > );
				m_unknown.m_results[ slot ] = m_bytes;
			}

			sdk::CBaseEntity* entity( ) {
				return reinterpret_cast< sdk::CBaseEntity* >( m_bytes );
			}

			sdk::IServerUnknown* unknown( ) {
				return reinterpret_cast< sdk::IServerUnknown* >( &m_unknown );
			}

			// a portal's: the player in this slot shot it.
			void portal( std::int32_t slot, bool orange ) {
				put( m_bytes, pair_at, static_cast< std::uint8_t >( slot ) );
				put( m_bytes, orange_at, static_cast< std::uint8_t >( orange ) );
				put( m_bytes, shooter_at, static_cast< std::uint32_t >( slot + 1 ) | 0x00050000u );
			}

			void open( bool active ) {
				put( m_bytes, active_at, static_cast< std::uint8_t >( active ) );
			}

			void move( const vector_t& place ) {
				put( m_bytes, origin_at, place );
			}

		private:
			alignas( 4 ) std::uint8_t m_bytes[ 0x50 ]{ };
			fake_object_t m_unknown;
		};

		// -- a level that is recorded --

		class RecordedLevel {
		public:
			explicit RecordedLevel( const char* map = "sp_a4_finale4", std::int32_t players = 1 ) : m_map{ map } {
				find_fields( );

				m_globals.maxClients  = players;
				m_globals.maxEntities = static_cast< std::int32_t >( m_edicts.size( ) );
				m_globals.pEdicts     = m_edicts.data( );
				m_globals.mapname     = m_map;

				// nothing is in an edict yet but the players.
				for( sdk::edict_t& edict : m_edicts )
					edict.m_fStateFlags = sdk::FL_EDICT_FREE;

				add( 1, m_first );

				if( players > 1 )
					add( 2, m_second );

				install( );
			}

			~RecordedLevel( ) {
				m_stamps.remove( );
				sdk::CBaseEntity::find_fields( nullptr );
				sdk::CProp_Portal::find_fields( nullptr );
			}

			RecordedLevel( const RecordedLevel& )            = delete;
			RecordedLevel& operator=( const RecordedLevel& ) = delete;

			void add( std::size_t index, Thing& thing ) {
				m_edicts[ index ].m_fStateFlags = 0;
				m_edicts[ index ].m_pUnk        = thing.unknown( );
			}

			void take_out( std::size_t index ) {
				m_edicts[ index ].m_fStateFlags = sdk::FL_EDICT_FREE;
			}

			void open( ) {
				m_sink.m_takes = true;
				m_sink.open( );
			}

			// the file is there, and its first tick isn't yet. the engine would take a write all the same.
			void open_early( ) {
				m_sink.m_takes = false;
				m_sink.m_tick  = -1;
				m_sink.open( );
			}

			// the server's ticks, each with a frame after it.
			void play( std::int32_t ticks = 1 ) {
				for( std::int32_t tick = 0; tick < ticks; ++tick ) {
					++m_globals.tickcount;
					m_watch.look_at_portals( m_globals );

					for( std::int32_t number = 0; number < m_globals.maxClients; ++number ) {
						const auto beam = m_beams_known ? &m_beams[ static_cast< std::size_t >( number ) ] : nullptr;
						m_started += m_watch.sample_crouch_fly( number, beam, m_globals.tickcount ) ? 1 : 0;
					}

					m_game.m_tick = m_globals.tickcount;
					m_sink.m_tick = m_globals.tickcount;
					m_events.dispatch( frame_event_t{ ++m_frames, 1.0f / 60.0f, &m_game } );
				}
			}

			// an entity of this class and name gets the input.
			void input( const char* class_name, const char* name, const char* input, const char* parameter,
			            Thing* activator ) {
				sdk::variant_t value;
				value.fieldType = parameter ? sdk::FIELD_STRING : sdk::FIELD_VOID;
				value.iszVal    = parameter;
				send( class_name, name, input, value, activator );
			}

			void send( const char* class_name, const char* name, const char* input, const sdk::variant_t& value,
			           Thing* activator ) {
				Thing target{ class_name, name };

				if( m_watch.listened( ) )
					m_watch.input( m_globals, *target.entity( ), input, value, activator ? activator->entity( ) : nullptr );
			}

			void shoot( Thing& portal, const vector_t& place ) {
				portal.move( place );
				portal.open( true );
				m_watch.portal_shot( portal.entity( ) );
			}

			// a challenge mode run's end, as the bridge tells it.
			void finish( const cm_finish_t& finish, std::int32_t ticks ) {
				m_watch.finished( finish, m_globals.tickcount );
				m_events.dispatch( cm_timer_stop_event_t{ m_globals.tickcount, ticks, true } );
			}

			void start_run( timer_kind_t timer ) {
				m_events.dispatch( timer_start_event_t{ timer, m_map, "any", m_globals.tickcount } );
			}

			stamp::report_t close( bool continues = false ) {
				const std::string path = m_folder.file( "demo.dem" );
				stamp::report_t   report;

				m_sink.close( path, continues );
				m_sink.m_takes = false;
				m_stamps.flush_hashes( );

				if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
					std::printf( "  the demo isn't valid\n" );

				return report;
			}

			Thing                                m_first{ "player", "" };
			Thing                                m_second{ "player", "" };
			game_state_t                         m_game{ };
			gameplay_sight_t                     m_sight{ };
			std::array< sdk::tractor_beam_t, 2 > m_beams{ { { sdk::INVALID_EHANDLE_INDEX, 0 }, { sdk::INVALID_EHANDLE_INDEX, 0 } } };
			bool                                 m_beams_known{ true };
			int                                  m_started{ };  // crouch flies, by the event's own count
			GameplayWatch                        m_watch;
			Events                               m_events;
			FakeSink                             m_sink;
			demos::DemoStamps                    m_stamps;

		private:
			static void find_fields( ) {
				const sdk::typedescription_t base_fields[]{
				    data_field( "m_iClassname", sdk::FIELD_STRING, class_at ),
				    data_field( "m_iName", sdk::FIELD_STRING, name_at ),
				    data_field( "m_vecAbsOrigin", sdk::FIELD_POSITION_VECTOR, origin_at ),
				    data_field( "m_vecAbsVelocity", sdk::FIELD_VECTOR, velocity_at ),
				    data_field( "m_angAbsRotation", sdk::FIELD_VECTOR, angles_at ),
				};
				const sdk::typedescription_t portal_fields[]{
				    data_field( "m_iLinkageGroupID", sdk::FIELD_CHARACTER, pair_at ),
				    data_field( "m_bIsPortal2", sdk::FIELD_BOOLEAN, orange_at ),
				    data_field( "m_bActivated", sdk::FIELD_BOOLEAN, active_at ),
				    data_field( "m_hFiredByPlayer", sdk::FIELD_EHANDLE, shooter_at ),
				};

				const sdk::datamap_t base{ base_fields, 5, "CBaseEntity", nullptr };
				const sdk::datamap_t portal{ portal_fields, 4, "CProp_Portal", nullptr };
				sdk::CBaseEntity::find_fields( &base );
				sdk::CProp_Portal::find_fields( &portal );
			}

			// as the client connects the bridge and the stamps.
			void install( ) {
				demos::stamps_sources_t sources = stamp_sources( m_events, m_sink );
				sources.m_context               = this;
				sources.m_sight                 = &sight_now;
				sources.m_look_again            = member_callback< &RecordedLevel::m_watch, &GameplayWatch::look_again >;

				m_stamps.install( sources );
				m_stamps.flush_hashes( );

				GameplayWatch::listener_t listener{ };
				listener.m_listens    = member_callback< &demos::DemoStamps::watching >;
				listener.m_input      = member_callback< &demos::DemoStamps::entity_input >;
				listener.m_portal     = member_callback< &demos::DemoStamps::portal_seen >;
				listener.m_crouch_fly = member_callback< &demos::DemoStamps::crouch_fly_seen >;
				listener.m_finish     = member_callback< &demos::DemoStamps::challenge_finished >;
				listener.m_context    = &m_stamps;
				m_watch.listen( listener );

				copy_text( m_game.m_map, m_map );
				m_game.m_interval_per_tick = 1.0f / 60.0f;
				m_events.dispatch( map_loaded_event_t{ m_map } );
			}

			static void sight_now( void* context, gameplay_sight_t& sight ) {
				sight = static_cast< RecordedLevel* >( context )->m_sight;
			}

			const char*                    m_map;
			std::array< sdk::edict_t, 32 > m_edicts{ };
			sdk::CGlobalVars               m_globals{ };
			std::uint64_t                  m_frames{ };
			TempFolder                     m_folder{ "recorded_level" };
		};

		// every message of the type, a list's items each.
		texts_t values( const stamp::report_t& report, stamp::message_t type ) {
			texts_t found;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type != type )
					continue;

				for( std::size_t start = 0; start <= entry.m_value.size( ); ) {
					const std::size_t end = std::min( entry.m_value.find( '\n', start ), entry.m_value.size( ) );
					found.push_back( entry.m_value.substr( start, end - start ) );
					start = end + 1;
				}
			}

			return found;
		}

		bool same( const char* what, const texts_t& found, const texts_t& expected ) {
			if( found == expected )
				return true;

			std::printf( "  %s:\n", what );

			for( const std::string& text : found )
				std::printf( "    %s\n", text.c_str( ) );

			return false;
		}

		// where the first message of the type is among all, or past them.
		std::size_t place_of( const stamp::report_t& report, stamp::message_t type, const char* text ) {
			const auto found = std::find_if( report.m_entries.begin( ), report.m_entries.end( ),
			                                 [ type, text ]( const stamp::entry_t& entry ) {
				                                 return entry.m_type == type && entry.m_value.find( text ) != std::string::npos;
			                                 } );

			return static_cast< std::size_t >( found - report.m_entries.begin( ) );
		}

		// -- entity inputs --

		// the moon shot ends Finale 4: its input is there with who set it off, before the timer's finish that it makes,
		// and just the same when no timer runs.
		bool test_moon_shot( ) {
			for( const bool timed : { true, false } ) {
				RecordedLevel level;
				level.open( );

				if( timed )
					level.start_run( timer_kind_t::fullgame );

				level.play( 100 );
				level.input( "logic_script", "@glados", "RunScriptCode", "BBPortalPlaced()", &level.m_first );

				if( timed )
					level.m_events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 100, 1.0f / 60.0f, 100.0 / 60.0 } );

				level.play( );
				const stamp::report_t report = level.close( );

				if( !same( timed ? "timed" : "not timed", values( report, stamp::message_entity_inputs ),
				           { "at tick 100 of sp_a4_finale4, @glados (logic_script) got RunScriptCode with "
				             "\"BBPortalPlaced()\", set off by slot 0" } ) )
					return false;

				const std::size_t input  = place_of( report, stamp::message_entity_inputs, "BBPortalPlaced" );
				const std::size_t finish = place_of( report, stamp::message_timer, "finish" );
				const bool        ended  = finish != report.m_entries.size( );

				if( ended != timed || input >= finish )
					return false;
			}

			return true;
		}

		// the same input with another parameter, and the same one from the level, each player and a cube.
		bool test_input_sources( ) {
			RecordedLevel level{ "mp_coop_doors", 2 };
			Thing         cube{ "prop_weighted_cube", "cube" };
			level.add( 5, cube );
			level.open( );
			level.play( );

			level.input( "logic_script", "door", "RunScriptCode", "Open()", &level.m_first );
			level.input( "logic_script", "door", "RunScriptCode", "Close()", &level.m_first );
			level.input( "logic_relay", "relay", "Trigger", nullptr, nullptr );
			level.input( "logic_relay", "relay", "Trigger", nullptr, &level.m_first );
			level.input( "logic_relay", "relay", "Trigger", nullptr, &level.m_second );
			level.input( "logic_relay", "relay", "Trigger", nullptr, &cube );

			return same( "sources", values( level.close( ), stamp::message_entity_inputs ),
			             { "at tick 1 of mp_coop_doors, door (logic_script) got RunScriptCode with \"Open()\", set off by "
			               "slot 0",
			               "at tick 1 of mp_coop_doors, door (logic_script) got RunScriptCode with \"Close()\", set off by "
			               "slot 0",
			               "at tick 1 of mp_coop_doors, relay (logic_relay) got Trigger without a parameter, set off by the "
			               "level, no player",
			               "at tick 1 of mp_coop_doors, relay (logic_relay) got Trigger without a parameter, set off by slot "
			               "0",
			               "at tick 1 of mp_coop_doors, relay (logic_relay) got Trigger without a parameter, set off by slot "
			               "1",
			               "at tick 1 of mp_coop_doors, relay (logic_relay) got Trigger without a parameter, set off by "
			               "another entity, no player" } );
		}

		// a long parameter says that it is cut, a console command that it is left out.
		bool test_input_parameters( ) {
			RecordedLevel     level;
			const std::string whole( 254, 'a' ), cut( 300, 'b' );
			level.open( );
			level.play( );

			level.input( "logic_script", "", "RunScriptCode", whole.c_str( ), nullptr );
			level.input( "logic_script", "", "RunScriptCode", cut.c_str( ), nullptr );
			level.input( "logic_script", "", "RunScriptCode", "one\n\ttwo", nullptr );
			level.input( "point_clientcommand", "command", "Command", "say secret", &level.m_first );
			level.input( "point_servercommand", "command", "Command", "password secret", &level.m_first );

			sdk::variant_t number;
			number.fieldType = sdk::FIELD_FLOAT;
			number.flVal     = 0.5f;
			level.send( "env_sprite", "eye", "SetScale", number, nullptr );

			sdk::variant_t handle;
			handle.fieldType = sdk::FIELD_EHANDLE;
			level.send( "npc_turret", "turret", "SetEnemy", handle, nullptr );

			const std::string at = "at tick 1 of sp_a4_finale4, ";
			const std::string by = ", set off by the level, no player";

			return same( "parameters", values( level.close( ), stamp::message_entity_inputs ),
			             { at + "unnamed (logic_script) got RunScriptCode with \"" + whole + "\"" + by,
			               at + "unnamed (logic_script) got RunScriptCode with \"" + cut.substr( 0, 255 ) + "[cut here]\"" + by,
			               at + "unnamed (logic_script) got RunScriptCode with \"one\\n\\ttwo\"" + by,
			               at + "command (point_clientcommand) got Command with a command that is left out, set off by slot 0",
			               at + "command (point_servercommand) got Command with a command that is left out, set off by slot 0",
			               at + "eye (env_sprite) got SetScale with \"0.5\"" + by,
			               at + "turret (npc_turret) got SetEnemy with a value that is no text" + by } );
		}

		// a level with thousands of them, each with a name of its own: every one is there, in order, in few messages.
		bool test_many_inputs( ) {
			RecordedLevel level;
			level.open( );
			texts_t names;

			for( int index = 0; index < 5000; ++index ) {
				names.push_back( "tube_core_tracktrain&" + std::to_string( index ) );
				level.input( "func_tracktrain", names.back( ).c_str( ), "StartForward", nullptr, nullptr );

				if( index % 4 == 0 )
					level.play( );
			}

			const stamp::report_t report = level.close( );
			const texts_t         found  = values( report, stamp::message_entity_inputs );
			const auto            groups = std::count_if( report.m_entries.begin( ), report.m_entries.end( ),
			                                              []( const stamp::entry_t& entry ) {
                                                   return entry.m_type == stamp::message_entity_inputs;
                                               } );

			bool in_order = found.size( ) == names.size( );

			for( std::size_t index = 0; in_order && index < names.size( ); ++index )
				in_order = found[ index ].find( ", " + names[ index ] + " (" ) != std::string::npos;

			if( in_order && groups < 120 )
				return true;

			std::printf( "  %zu inputs in %d messages\n", found.size( ), static_cast< int >( groups ) );

			return false;
		}

		// the same input over and over in one tick: its texts are there once, but a full message still ends.
		bool test_repeated_inputs( ) {
			RecordedLevel level;
			level.open( );
			const std::string name( 250, 'a' );

			for( int index = 0; index < 255; ++index )
				level.input( "prop_dynamic", name.c_str( ), "Enable", nullptr, nullptr );

			const stamp::report_t report = level.close( );
			const texts_t         found  = values( report, stamp::message_entity_inputs );
			const std::string     input  = name + " (prop_dynamic) got Enable";

			for( const std::string& text : found ) {
				if( text.find( input ) == std::string::npos )
					return false;
			}

			return found.size( ) == 255 && values( report, stamp::message_dropped ).empty( );
		}

		// inputs from a level change, when no file takes data: they are in the next file, under the old level's name.
		bool test_inputs_over_a_load( ) {
			RecordedLevel level;
			level.open( );
			level.play( 3 );
			level.close( true );

			level.input( "logic_relay", "last", "Trigger", nullptr, nullptr );
			level.open( );
			level.play( );

			return same( "after the load", values( level.close( ), stamp::message_entity_inputs ),
			             { "at tick 3 of sp_a4_finale4, last (logic_relay) got Trigger without a parameter, set off by the "
			               "level, no player" } );
		}

		// a recording's first file is open, and its first tick comes later: what happens until then is in it, once.
		bool test_first_file_waits( ) {
			RecordedLevel level;
			Thing         portal{ "prop_portal", "" };
			portal.portal( 0, false );
			level.add( 10, portal );

			// a recording that stops before the first tick keeps nothing for the next one.
			level.open_early( );
			level.input( "logic_relay", "stale", "Trigger", nullptr, nullptr );
			level.m_sink.close( "", false );

			level.open_early( );
			level.input( "logic_relay", "early", "Trigger", nullptr, nullptr );
			level.shoot( portal, { 1.0f, 2.0f, 3.0f } );
			level.play( 3 );
			const bool nothing = level.m_sink.m_writes == 0;

			level.m_sink.m_takes = true;
			level.play( 2 );
			const stamp::report_t report = level.close( );

			// the file's start also says which portals are there by then.
			return nothing &&
			       same( "inputs", values( report, stamp::message_entity_inputs ),
			             { "at tick 0 of sp_a4_finale4, early (logic_relay) got Trigger without a parameter, set off by the "
			               "level, no player" } ) &&
			       same( "portals", values( report, stamp::message_portal ),
			             { "at tick 1: blue portal of slot 0, placed by a shot at 1 2 3; pair 0, entity 10",
			               "at tick 5: blue portal of slot 0, there already at 1 2 3; pair 0, entity 10" } );
		}

		// the same with a timer that starts before the first tick: only an earlier run's messages are gone, and it comes
		// after what happened before it.
		bool test_first_file_timer( timer_kind_t timer, const char* start ) {
			RecordedLevel level;
			level.start_run( timer );
			level.open_early( );
			level.input( "logic_relay", "early", "Trigger", nullptr, nullptr );

			// there is no room for the last one, nor for what the client sees then.
			for( std::int32_t slot = 0; slot <= static_cast< std::int32_t >( demos::HeldStamps::max_held ); ++slot )
				level.m_stamps.serial_applied( slot, 1 );

			level.play( 3 );
			level.start_run( timer );
			const bool nothing = level.m_sink.m_writes == 0;

			level.m_sink.m_takes = true;
			level.play( 2 );
			const stamp::report_t report = level.close( );

			const texts_t     timers = values( report, stamp::message_timer );
			const std::size_t relay  = place_of( report, stamp::message_entity_inputs, "early" );
			const std::size_t serial = place_of( report, stamp::message_entity_serial, "" );
			const std::size_t run    = place_of( report, stamp::message_timer, start );
			const std::size_t lost   = place_of( report, stamp::message_dropped, "2 gameplay messages" );
			const std::size_t end    = report.m_entries.size( );

			const bool in_order = relay < serial && serial < run && run < end;
			const bool once     = timers.size( ) == 1 && values( report, stamp::message_entity_inputs ).size( ) == 1 &&
			                  values( report, stamp::message_entity_serial ).size( ) == demos::HeldStamps::max_held;

			if( nothing && in_order && once && lost < end )
				return true;

			std::printf( "  %s: nothing=%d in_order=%d once=%d lost=%d\n", start, nothing, in_order, once, lost < end );

			return false;
		}

		bool test_first_file_timers( ) {
			return test_first_file_timer( timer_kind_t::challenge_mode, "cm 3 any" ) &&
			       test_first_file_timer( timer_kind_t::fullgame, "fullgame 3 any" );
		}

		// -- portals --

		bool test_portal_shots( ) {
			RecordedLevel level{ "mp_coop_doors", 2 };
			Thing         blue{ "prop_portal", "" }, orange{ "prop_portal", "" }, partners{ "prop_portal", "" };
			blue.portal( 0, false );
			orange.portal( 0, true );
			partners.portal( 1, true );
			level.open( );
			level.play( );

			// the player's first two, then the partner's.
			level.add( 10, blue );
			level.add( 11, orange );
			level.add( 12, partners );
			level.shoot( blue, { 1.5f, -2.0f, 0.1f } );
			level.play( );
			level.shoot( orange, { 10.0f, 20.0f, 30.0f } );
			level.shoot( partners, { 7.0f, 8.0f, 9.0f } );
			level.play( );

			// a missed shot changes nothing. then a new place, a fizzle, and a portal once more.
			level.play( 30 );
			level.shoot( blue, { 4.0f, 5.0f, 6.0f } );
			level.play( );
			blue.open( false );
			level.play( 2 );
			level.shoot( blue, { 4.0f, 5.0f, 6.0f } );
			level.play( );

			// the entity itself is taken out.
			level.take_out( 10 );
			level.play( );

			return same( "shots", values( level.close( ), stamp::message_portal ),
			             { "at tick 2: blue portal of slot 0, placed by a shot at 1.5 -2 0.100000001; pair 0, entity 10",
			               "at tick 3: orange portal of slot 0, placed by a shot at 10 20 30; pair 0, entity 11",
			               "at tick 3: orange portal of slot 1, placed by a shot at 7 8 9; pair 1, entity 12",
			               "at tick 34: blue portal of slot 0, placed by a shot at 4 5 6; pair 0, entity 10",
			               "at tick 35: blue portal of slot 0, gone at 4 5 6; pair 0, entity 10",
			               "at tick 37: blue portal of slot 0, placed by a shot at 4 5 6; pair 0, entity 10",
			               "at tick 38: blue portal of slot 0, gone at 4 5 6; pair 0, entity 10" } );
		}

		// a portal of the map's own, which opens without a shot, and one that rides on a panel for 40 ticks.
		bool test_portal_moves( ) {
			RecordedLevel level;
			Thing         own{ "prop_portal", "map_portal" }, rides{ "prop_portal", "" };
			rides.portal( 0, false );
			rides.open( true );
			level.add( 10, own );
			level.add( 11, rides );
			level.open( );
			level.play( 20 );

			for( int step = 1; step <= 40; ++step ) {
				rides.move( { 0.0f, 0.0f, static_cast< float >( step ) } );
				level.play( );
			}

			level.play( 20 );
			own.open( true );
			level.input( "prop_portal", "map_portal", "SetActivatedState", "1", nullptr );
			level.play( );

			// each step once, and nothing while it stands still.
			texts_t expected{ "at tick 1: blue portal of slot 0, there already at 0 0 0; pair 0, entity 11" };

			for( int step = 1; step <= 40; ++step )
				expected.push_back( "at tick " + std::to_string( 20 + step ) +
				                    ": blue portal of slot 0, moved without a shot at 0 0 " + std::to_string( step ) +
				                    "; pair 0, entity 11" );

			expected.push_back( "at tick 81: blue portal of the level, no player, opened without a shot at 0 0 0; pair 0, "
			                    "entity 10" );

			return same( "moves", values( level.close( ), stamp::message_portal ), expected );
		}

		// one portal goes away for two ticks and comes back, the partner's stays where it is and then closes on its way.
		bool test_portal_excursions( ) {
			RecordedLevel level{ "mp_coop_doors", 2 };
			Thing         blue{ "prop_portal", "" }, partners{ "prop_portal", "" };
			blue.portal( 0, false );
			partners.portal( 1, true );
			level.add( 10, blue );
			level.add( 11, partners );
			blue.move( { 1.0f, 0.0f, 0.0f } );
			partners.move( { 2.0f, 0.0f, 0.0f } );
			blue.open( true );
			partners.open( true );
			level.open( );
			level.play( );

			for( const float place : { 5.0f, 9.0f, 1.0f } ) {
				blue.move( { place, 0.0f, 0.0f } );
				level.play( );
			}

			partners.move( { 3.0f, 0.0f, 0.0f } );
			level.play( );
			partners.move( { 4.0f, 0.0f, 0.0f } );
			partners.open( false );
			level.play( );

			return same( "excursions", values( level.close( ), stamp::message_portal ),
			             { "at tick 1: blue portal of slot 0, there already at 1 0 0; pair 0, entity 10",
			               "at tick 1: orange portal of slot 1, there already at 2 0 0; pair 1, entity 11",
			               "at tick 2: blue portal of slot 0, moved without a shot at 5 0 0; pair 0, entity 10",
			               "at tick 3: blue portal of slot 0, moved without a shot at 9 0 0; pair 0, entity 10",
			               "at tick 4: blue portal of slot 0, moved without a shot at 1 0 0; pair 0, entity 10",
			               "at tick 5: orange portal of slot 1, moved without a shot at 3 0 0; pair 1, entity 11",
			               "at tick 6: orange portal of slot 1, gone at 3 0 0; pair 1, entity 11" } );
		}

		// -- a challenge mode run's finish --

		texts_t finish_of( RecordedLevel& level, const cm_finish_t& finish ) {
			level.open( );
			level.start_run( timer_kind_t::challenge_mode );
			level.play( 50 );
			level.finish( finish, 50 );
			level.play( );
			const stamp::report_t report = level.close( );

			// who finished comes before the run's end.
			const std::size_t who = place_of( report, stamp::message_challenge_finish, "" );
			const std::size_t end = place_of( report, stamp::message_timer, "finish" );

			return who < end ? values( report, stamp::message_challenge_finish ) : texts_t{ "not before the end" };
		}

		bool test_finisher( ) {
			// the second player was on the flags first: the last one is the first player.
			RecordedLevel flags{ "mp_coop_doors", 2 };
			RecordedLevel exit{ "sp_a2_core" };
			RecordedLevel message{ "mp_coop_doors", 2 };

			return same( "flags", finish_of( flags, { finish_source_t::flag, player_actor( 0 ) } ),
			             { "at tick 50: by slot 0; the client saw the end flags" } ) &&
			       same( "exit", finish_of( exit, { finish_source_t::exit, actor_t::first } ),
			             { "at tick 50: by slot 0; worked out from the level's exit" } ) &&
			       same( "message", finish_of( message, { finish_source_t::result } ),
			             { "at tick 50: by an unknown player; the game's result message" } );
		}

		// what a guest's demo says when the end node goes from one skin to the one with both flags in.
		texts_t guest_finish( std::int32_t skin_before, bool guest_in_first_team ) {
			cm_end_flags_t flags{ };
			cm_end_flags_from_skin( skin_before, flags );

			RecordedLevel level{ "mp_coop_doors", 2 };
			return finish_of( level, { finish_source_t::flag, guest_finisher( flags_by_player( flags, guest_in_first_team ) ) } );
		}

		// a guest is the server's second player, slot 1, and may be on either team.
		bool test_guest_finisher( ) {
			constexpr std::int32_t none{ 3 };
			constexpr std::int32_t first_team{ 1 };
			constexpr std::int32_t second_team{ 2 };

			const texts_t slot_0{ "at tick 50: by slot 0; the client saw the end flags" };
			const texts_t slot_1{ "at tick 50: by slot 1; the client saw the end flags" };
			const texts_t unknown{ "at tick 50: by an unknown player; the client saw the end flags" };

			return same( "the host, then the guest", guest_finish( first_team, false ), slot_1 ) &&
			       same( "the guest, then the host", guest_finish( second_team, false ), slot_0 ) &&
			       same( "the host, then the guest, other teams", guest_finish( second_team, true ), slot_1 ) &&
			       same( "the guest, then the host, other teams", guest_finish( first_team, true ), slot_0 ) &&
			       same( "both in one look", guest_finish( none, false ), unknown );
		}

		// a guest's run is ended by the partner's client first, then the guest sees the flags itself.
		bool test_partner_said_so( ) {
			RecordedLevel level{ "mp_coop_doors", 2 };
			const char*   reason = "a guest doesn't see the server";
			level.m_sight        = { coop_role_t::guest, reason, reason, reason };
			level.open( );
			level.start_run( timer_kind_t::challenge_mode );
			level.play( 50 );
			level.m_events.dispatch( timer_finish_event_t{ timer_kind_t::challenge_mode, 50, 1.0f / 60.0f, 50.0 / 60.0 } );
			level.play( );
			level.finish( { finish_source_t::flag, actor_t::second }, 50 );

			const stamp::report_t report = level.close( );

			return same( "finishes", values( report, stamp::message_challenge_finish ),
			             { "at tick 50: by an unknown player; the partner's client said so",
			               "at tick 51: by slot 1; the client saw the end flags" } ) &&
			       same( "sight", values( report, stamp::message_gameplay_sight ),
			             { "a guest, entity inputs not seen (a guest doesn't see the server), portals not seen (a guest "
			               "doesn't see the server), crouch fly not seen (a guest doesn't see the server)" } );
		}

		// -- crouch fly --

		bool test_crouch_fly( ) {
			RecordedLevel        level{ "mp_coop_doors", 2 };
			sdk::tractor_beam_t& own     = level.m_beams[ 0 ];
			sdk::tractor_beam_t& partner = level.m_beams[ 1 ];

			// the player flies before the recording.
			own.m_count = 1;
			level.play( 5 );
			level.open( );
			level.play( 5 );

			// lost, and got again. the partner's real funnel is none.
			own.m_count = 0;
			partner     = { 0x00030002, 1 };
			level.play( 5 );
			own.m_count = 1;
			level.play( 5 );
			partner = { sdk::INVALID_EHANDLE_INDEX, 1 };
			level.play( 5 );

			// the players aren't there for a while.
			level.m_beams_known = false;
			level.play( 5 );

			return level.m_started == 3 &&
			       same( "crouch fly", values( level.close( ), stamp::message_crouch_fly ),
			             { "at tick 6: slot 0, active already", "at tick 6: slot 1, not active", "at tick 11: slot 0, lost",
			               "at tick 16: slot 0, acquired", "at tick 21: slot 1, acquired", "at tick 26: slot 0, unknown",
			               "at tick 26: slot 1, unknown" } );
		}

		// -- entity serials --

		// only a serial that was asked for and took effect is told: not one that waits, was called off or that the
		// protection changed.
		bool test_serials( ) {
			RecordedLevel level;
			EntitySerials serials;
			serials.set_applied_listener( member_callback< &demos::DemoStamps::serial_applied >, &level.m_stamps );

			const auto list                           = std::make_unique< sdk::CBaseEntityList >( );
			list->m_EntPtrArray[ 7 ].m_SerialNumber   = 20;
			list->m_EntPtrArray[ 100 ].m_SerialNumber = ehm_serial - 1;
			level.open( );
			level.play( );

			// called off.
			serials.set_custom( true );
			serials.request( 7, 50 );
			serials.set_custom( false );
			serials.removing( *list, 7 );

			// the protection's own.
			serials.set_prevent( true );
			serials.removing( *list, 100 );

			// one waits, the other takes effect.
			serials.set_custom( true );
			serials.request( 7, ehm_serial );
			serials.request( 8, 60 );
			serials.removing( *list, 7 );

			// the game adds one.
			return list->m_EntPtrArray[ 7 ].m_SerialNumber + 1 == ehm_serial && serials.prevented_count( ) == 1 &&
			       same( "serials", values( level.close( ), stamp::message_entity_serial ),
			             { "after tick 1: slot 7 has serial 16384, as asked for" } );
		}

		// -- what the demo says of it all --

		void add_line( void* lines, const char* line ) {
			static_cast< texts_t* >( lines )->push_back( line );
		}

		bool says( const stamp::report_t& report, const char* line ) {
			texts_t lines;
			demos::print_report( report, &add_line, &lines );

			return std::find( lines.begin( ), lines.end( ), line ) != lines.end( );
		}

		// the report counts them, and a demo from before says that it has none of this.
		bool test_gameplay_report( ) {
			RecordedLevel level;
			level.m_sight.m_portals = "the portals' fields weren't found";
			level.open( );
			level.play( );
			level.input( "logic_relay", "relay", "Trigger", nullptr, nullptr );
			level.input( "logic_relay", "relay", "Trigger", nullptr, nullptr );

			return says( level.close( ),
			             "gameplay: single player, entity inputs seen, portals not seen (the portals' fields weren't "
			             "found), crouch fly seen; 2 entity inputs" ) &&
			       says( { }, "gameplay: not recorded" );
		}

		constexpr test_t tests[]{
		    { "gameplay moon shot", test_moon_shot },
		    { "gameplay input sources", test_input_sources },
		    { "gameplay input parameters", test_input_parameters },
		    { "gameplay many inputs", test_many_inputs },
		    { "gameplay repeated inputs", test_repeated_inputs },
		    { "gameplay inputs over a load", test_inputs_over_a_load },
		    { "gameplay first file waits", test_first_file_waits },
		    { "gameplay first file timers", test_first_file_timers },
		    { "gameplay portal shots", test_portal_shots },
		    { "gameplay portal moves", test_portal_moves },
		    { "gameplay portal excursions", test_portal_excursions },
		    { "gameplay finisher", test_finisher },
		    { "gameplay guest finisher", test_guest_finisher },
		    { "gameplay partner said so", test_partner_said_so },
		    { "gameplay crouch fly", test_crouch_fly },
		    { "gameplay entity serials", test_serials },
		    { "gameplay report", test_gameplay_report },
		};
	}

	const add_tests_t add{ tests };
}
