#include "client.h"
#include "components.h"
#include "demo_support.h"
#include "demos/demo_stamps.h"
#include "events.h"
#include "fake_object.h"
#include "interface.h"
#include "latency/latency_pacer.h"
#include "loading/vertex_memory.h"
#include "render/d3d9_api.h"
#include "report.h"
#include "test_support.h"
#include "text.h"
#include "tests.h"
#include "vulkan_layer.h"

#include <cstdio>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <vector>

// what the client says it is doing: how a change is found, what a demo gets of it, and that the documentation lists the
// same states.
namespace p2sr::tests {
	namespace {
		namespace stamp = demos::stamp;
		using texts_t   = std::vector< std::string >;

		void keep_text( void* context, const char* name, const char* text ) {
			static_cast< texts_t* >( context )->push_back( std::string{ name } + ": " + text );
		}

		bool same( const char* what, const texts_t& found, const texts_t& expected ) {
			if( found == expected )
				return true;

			std::printf( "  %s:\n", what );

			for( const std::string& text : found )
				std::printf( "    %s\n", text.c_str( ) );

			return false;
		}

		// -- a pass --

		// a feature as a component would tell of it, and one that never changes.
		struct limiter_t {
			const char* m_word{ "precise" };
			int         m_cap{ 300 };
			double      m_carry{ 0.5 };
			bool        m_fixed{ };
			std::string m_source{ "own setting" };

			void report( Report& report ) const {
				report.state( "limiter", m_word );
				report.value( "cap", m_cap );
				report.value( "carry", m_carry );
				report.value( "fixed", m_fixed );
				report.value( "source", m_source.c_str( ) );

				report.state( "other", "off" );
			}
		};

		texts_t pass( Report& report, const limiter_t& limiter ) {
			texts_t texts;
			report.start( &keep_text, &texts );
			limiter.report( report );
			report.finish( );

			return texts;
		}

		// the first pass tells of every state, the next ones only of what changed since.
		bool test_report_changes( ) {
			Report        report;
			limiter_t     limiter;
			const texts_t all{ "limiter: precise cap=300 carry=0.5 fixed=off source=own_setting", "other: off" };

			const bool first = same( "first", pass( report, limiter ), all );
			const bool still = same( "still", pass( report, limiter ), { } );

			limiter.m_cap      = 0;
			limiter.m_source   = "";
			const bool changed = same( "changed", pass( report, limiter ),
			                           { "limiter: precise cap=0 carry=0.5 fixed=off source=none" } );

			limiter.m_word = "off";
			const bool off = same( "off", pass( report, limiter ), { "limiter: off cap=0 carry=0.5 fixed=off source=none" } );

			report.forget( );
			const bool again = pass( report, limiter ).size( ) == 2;

			return first && still && changed && off && again && report.cut_states( ) == 0;
		}

		// a state with too many values or too long a text keeps what there is room for and says so. the next one is whole.
		bool test_report_limits( ) {
			Report  report;
			texts_t texts;
			report.start( &keep_text, &texts );
			report.state( "many", "on" );

			for( std::size_t index = 0; index <= Report::max_values; ++index )
				report.value( "v", 1 );

			report.state( "long", "on" );
			report.value( "text", std::string( Report::max_text, 'x' ).c_str( ) );
			report.state( "next", "on" );
			report.value( "whole", true );
			report.finish( );

			const std::string cut{ " [cut here]" };
			const bool        many = texts.size( ) == 3 && ends_with( texts[ 0 ], "v=1" + cut );

			return many && report.cut_states( ) == 2 && texts[ 1 ] == "long: on" + cut && texts[ 2 ] == "next: on whole=on";
		}

		// -- in a demo --

		// a recorded level whose client has one limiter, and maybe one real part.
		class ReportedRun {
		public:
			explicit ReportedRun( const Component* part = nullptr ) : m_part{ part } {
				demos::stamps_sources_t sources = stamp_sources( m_events, m_sink );
				sources.m_context               = this;
				sources.m_report                = &report_now;

				m_game.m_interval_per_tick = default_interval_per_tick;
				copy_text( m_game.m_map, "sp_a1_intro3" );
				m_stamps.install( sources );
				m_stamps.flush_hashes( );
				m_sink.open( );
			}

			~ReportedRun( ) {
				m_stamps.remove( );
			}

			ReportedRun( const ReportedRun& )            = delete;
			ReportedRun& operator=( const ReportedRun& ) = delete;

			// a frame of the game at a tick.
			void frame( std::int32_t tick ) {
				m_sink.m_tick = tick;
				m_game.m_tick = tick;
				m_events.dispatch( frame_event_t{ m_frames++, 0.016f, &m_game } );
			}

			// the demo's states of the limiter or the part, in its order.
			texts_t close( const char* name = "limiter" ) {
				const std::string path = m_folder.file( "demo.dem" );
				stamp::report_t   report;
				texts_t           found;

				m_sink.close( path, false );
				m_stamps.flush_hashes( );

				if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
					return { "the demo couldn't be read" };

				m_history = stamp::history( report );

				for( const stamp::entry_t& entry : report.m_entries ) {
					if( entry.m_type == stamp::message_state && entry.m_name == name )
						found.push_back( std::to_string( entry.m_tick ) + " " + entry.m_value );
				}

				return found;
			}

			limiter_t        m_limiter;
			std::size_t      m_passes{ };
			FakeSink         m_sink;
			stamp::history_t m_history{ };  // of the demo closed last

		private:
			static void report_now( void* context, Report& report ) {
				auto& run = *static_cast< ReportedRun* >( context );

				++run.m_passes;
				run.m_limiter.report( report );

				if( run.m_part )
					run.m_part->report( report );
			}

			const Component*  m_part;
			Events            m_events;
			demos::DemoStamps m_stamps;
			game_state_t      m_game{ };
			TempFolder        m_folder{ "reports" };
			std::uint64_t     m_frames{ };
		};

		// a demo has the state at its start, and each change once, off and back on included, at the tick it came with.
		bool test_report_stamps( ) {
			ReportedRun run;
			run.m_limiter.m_source = "x";
			run.frame( 5 );
			run.frame( 6 );

			run.m_limiter.m_word = "off";
			run.frame( 7 );
			run.frame( 8 );

			run.m_limiter.m_word = "precise";
			run.frame( 9 );

			const texts_t expected{
			    "0 precise cap=300 carry=0.5 fixed=off source=own_setting", "5 precise cap=300 carry=0.5 fixed=off source=x",
			    "7 off cap=300 carry=0.5 fixed=off source=x", "9 precise cap=300 carry=0.5 fixed=off source=x" };

			return same( "stamps", run.close( ), expected );
		}

		// however many frames a tick has, the states are looked at once in it.
		bool test_report_once_a_tick( ) {
			ReportedRun run;
			run.frame( 5 );
			const std::size_t before = run.m_passes;

			run.frame( 6 );
			run.frame( 6 );
			run.frame( 6 );

			return run.m_passes == before + 1;
		}

		// the change a file closes with is still in it.
		bool test_report_last_change( ) {
			ReportedRun run;
			run.frame( 5 );
			run.m_limiter.m_cap = 60;

			const texts_t found = run.close( );
			return !found.empty( ) && found.back( ) == "5 precise cap=60 carry=0.5 fixed=off source=own_setting";
		}

		// a state without room for all its values is told as cut until it has room again, and that demo is incomplete. the
		// next one isn't.
		bool test_report_cut( ) {
			ReportedRun run;
			run.frame( 5 );
			run.m_limiter.m_source = std::string( Report::max_text, 'x' );
			run.frame( 6 );
			run.frame( 7 );
			run.m_limiter.m_source = "x";
			run.frame( 8 );

			const std::string start{ " precise cap=300 carry=0.5 fixed=off" };
			const bool        told       = same( "cut", run.close( ),
			                                     { "0" + start + " source=own_setting", "6" + start + " [cut here]", "8" + start + " source=x" } );
			const bool        incomplete = run.m_history == stamp::history_t::incomplete;

			run.m_sink.open( );
			const bool next = run.close( ).size( ) == 1 && run.m_history == stamp::history_t::complete;

			return told && incomplete && next;
		}

		// a savestate load that takes the file back may have taken a state with it: all of them come again.
		bool test_report_rewound( ) {
			ReportedRun run;
			run.frame( 5 );
			run.m_sink.m_files.m_rewound( run.m_sink.m_files.m_context );

			const texts_t found = run.close( );
			return found.size( ) == 2 && found.front( ).substr( 2 ) == found.back( ).substr( 2 );
		}

		// -- frame pacing --

		// frames that queue behind the GPU, one each 5 ms.
		class PacedFrames {
		public:
			PacedFrames( ) {
				m_pacer.set_on( true );
			}

			// some more of them end.
			void end( std::uint64_t count ) {
				for( const std::uint64_t last = m_frame + count; m_frame < last; ) {
					m_now += 0.005;
					m_pacer.started( ++m_frame, m_now - 0.015, m_now - 0.015, false );
					m_pacer.finished( { m_frame, m_now - 0.01, m_now, 0.0 } );
				}
			}

			const char* state( ) const {
				return pacer_state_name( m_pacer.state( m_now ) );
			}

			LatencyPacer m_pacer;
			double       m_now{ 1.0 };

		private:
			std::uint64_t m_frame{ };
		};

		// a frame of the game at a tick, whose limiter stands for the pacing.
		void frame_of( ReportedRun& run, const PacedFrames& frames, std::int32_t tick ) {
			run.m_limiter.m_word = frames.state( );
			run.frame( tick );
		}

		// many frames of one length, then one at a tick, whose limiter is fixed while the driver waits.
		void frames_of( ReportedRun& run, LongFrames& long_frames, double length, std::int32_t tick ) {
			for( int frame = 0; frame < 200; ++frame )
				long_frames.follow( length );

			run.m_limiter.m_fixed = long_frames.on( );
			run.frame( tick );
		}

		// a demo tells when the client's pacing has frames to go by, loses them and gets them back, also when it begins
		// in the middle of it. what is chosen stays the same all the while.
		bool test_report_pacer( ) {
			PacedFrames frames;
			ReportedRun run;
			frame_of( run, frames, 5 );

			frames.end( 10 );
			frame_of( run, frames, 6 );

			frames.m_now += 2.0 * LatencyPacer::stale_after;
			frame_of( run, frames, 7 );
			frame_of( run, frames, 8 );

			const std::string rest{ " cap=300 carry=0.5 fixed=off source=own_setting" };
			const texts_t     lost{ "0 precise" + rest, "5 waiting" + rest, "6 usable" + rest, "7 lost" + rest };
			const bool        loses = same( "lost", run.close( ), lost );

			// the next demo begins without usable frames.
			run.m_sink.open( );
			frames.end( 10 );
			frame_of( run, frames, 12 );

			frames.m_pacer.set_on( false );
			frame_of( run, frames, 13 );

			const texts_t back{ "8 lost" + rest, "12 usable" + rest, "13 off" + rest };
			return same( "back", run.close( ), back ) && loses;
		}

		// it waits for its first frames again after it was off, not for lost ones.
		bool test_report_pacer_restart( ) {
			PacedFrames frames;
			frames.end( 10 );
			frames.m_pacer.set_on( false );
			frames.m_now += 2.0 * LatencyPacer::stale_after;
			frames.m_pacer.set_on( true );

			return std::string{ frames.state( ) } == "waiting";
		}

		// Reflex's wait goes off and on with the length of the frames, and a demo has both changes. the pacing goes on.
		bool test_report_driver_wait( ) {
			LongFrames  long_frames;
			PacedFrames frames;
			ReportedRun run;
			frames.end( 10 );
			run.m_limiter.m_word = frames.state( );

			// between the two lengths it stays what it was.
			const double between = ( LongFrames::too_short + LongFrames::long_enough ) / 2.0;
			frames_of( run, long_frames, 0.004, 5 );
			frames_of( run, long_frames, between, 6 );
			frames_of( run, long_frames, 0.001, 7 );
			frames_of( run, long_frames, between, 8 );
			frames_of( run, long_frames, 0.004, 9 );

			const std::string on{ " cap=300 carry=0.5 fixed=on source=own_setting" };
			const std::string off{ " cap=300 carry=0.5 fixed=off source=own_setting" };
			const texts_t     expected{ "0 precise" + off, "5 usable" + on, "7 usable" + off, "9 usable" + on };

			return same( "driver wait", run.close( ), expected );
		}

		// -- the memory for the game's vertices --

		// a device with room for some buffers at a time.
		struct fake_device_t {
			void**        m_vtable{ hidden_table( m_table ) };
			void*         m_table[ 27 ]{ };
			int           m_room{ };
			fake_object_t m_buffer;

			explicit fake_device_t( int room ) : m_room{ room } {
				m_table[ 26 ]         = reinterpret_cast< void* >( &CreateVertexBuffer );
				m_buffer.m_table[ 2 ] = reinterpret_cast< void* >( &Release );
			}

			fake_device_t( const fake_device_t& )            = delete;
			fake_device_t& operator=( const fake_device_t& ) = delete;

			IDirect3DDevice9* device( ) noexcept {
				return reinterpret_cast< IDirect3DDevice9* >( this );
			}

			static HRESULT STDMETHODCALLTYPE CreateVertexBuffer( fake_device_t*           self, UINT, DWORD, DWORD, D3DPOOL,
			                                                     IDirect3DVertexBuffer9** buffer, HANDLE* ) {
				if( self->m_room == 0 )
					return D3DERR_OUTOFVIDEOMEMORY;

				--self->m_room;
				*buffer = reinterpret_cast< IDirect3DVertexBuffer9* >( &self->m_buffer );

				return D3D_OK;
			}

			static ULONG STDMETHODCALLTYPE Release( void* ) {
				return 0;
			}
		};

		// what the game's queue calls of a functor.
		class QueuedCall final : public sdk::Interface {
		public:
			union {
				Virtual< int( ), 1 >     Release;
				Virtual< void( ), 3, 4 > Run;
			};
		};

		// the material system, its render context and its queue in one, as their slots differ. what is queued waits until
		// the test runs it.
		struct fake_queue_t {
			void**                     m_vtable{ hidden_table( m_table ) };
			void*                      m_table[ 143 ]{ };
			std::vector< QueuedCall* > m_calls;

			fake_queue_t( ) {
				m_table[ 0 ]   = reinterpret_cast< void* >( &QueueFunctor );
				m_table[ 1 ]   = reinterpret_cast< void* >( &Release );
				m_table[ 113 ] = reinterpret_cast< void* >( &itself );
				m_table[ 142 ] = reinterpret_cast< void* >( &itself );
			}

			fake_queue_t( const fake_queue_t& )            = delete;
			fake_queue_t& operator=( const fake_queue_t& ) = delete;

			sdk::IMaterialSystem* materials( ) noexcept {
				return reinterpret_cast< sdk::IMaterialSystem* >( this );
			}

			// the render thread gets to them.
			void run( ) {
				for( QueuedCall* call : std::exchange( m_calls, { } ) ) {
					call->Run( );
					call->Release( );
				}
			}

			static void __fastcall QueueFunctor( fake_queue_t* self, __edx, QueuedCall* call ) {
				self->m_calls.push_back( call );
			}

			static int __fastcall Release( fake_queue_t*, __edx ) {
				return 0;
			}

			static void* __fastcall itself( fake_queue_t* self, __edx ) {
				return self;
			}
		};

		constexpr map_loaded_event_t loaded{ "sp_a1_intro3" };

		// a game without a device for it, and one whose buffers were all made before the recording.
		bool test_report_vertex_memory( ) {
			VertexMemory memory;
			ReportedRun  without{ &memory };
			const bool   none = same( "unavailable", without.close( "vertex_memory" ), { "0 unavailable buffers=0" } );

			fake_device_t device{ 8 };
			fake_queue_t  queue;
			memory.install( device.device( ), queue.materials( ) );
			memory.on_map_loaded( loaded );
			queue.run( );

			// the next load has room for three, and is unknown until the render thread got to it.
			ReportedRun run{ &memory };
			memory.on_level_end( { } );
			run.frame( 5 );
			memory.on_map_loaded( loaded );
			run.frame( 6 );
			device.m_room = 3;
			queue.run( );
			run.frame( 7 );

			const texts_t expected{ "0 made buffers=8", "5 pending buffers=0", "7 failed buffers=3" };
			return same( "vertex memory", run.close( "vertex_memory" ), expected ) && none;
		}

		// buffers that are only made after the next load began don't count for it.
		bool test_report_vertex_memory_late( ) {
			fake_device_t device{ 8 };
			fake_queue_t  before;
			fake_queue_t  after;
			VertexMemory  memory;

			memory.install( device.device( ), before.materials( ) );
			memory.on_map_loaded( loaded );
			memory.on_level_end( { } );
			memory.install( device.device( ), after.materials( ) );
			memory.on_map_loaded( loaded );

			ReportedRun run{ &memory };
			before.run( );
			run.frame( 5 );
			after.run( );
			run.frame( 6 );

			const texts_t expected{ "0 pending buffers=0", "6 failed buffers=0" };
			return same( "late", run.close( "vertex_memory" ), expected );
		}

		// -- the documentation --

		void keep_name( void* context, const char* name, const char* ) {
			static_cast< std::set< std::string >* >( context )->insert( name );
		}

		// what every part of a client that hasn't started calls its states.
		std::set< std::string > reported_names( ) {
			std::set< std::string > names;
			Client                  client;
			Report                  report;

			report.start( &keep_name, &names );
			client.report( report );
			report.finish( );

			return names;
		}

		// the states that docs/verification.md's table names as `0x37 name`.
		std::set< std::string > documented_names( ) {
			const std::string       text = read_text( fixture_path( "../docs/verification.md" ) );
			const std::regex        state{ "`0x37 (\\w+)`" };
			std::set< std::string > names;

			for( auto match = std::sregex_iterator{ text.begin( ), text.end( ), state }; match != std::sregex_iterator{ };
			     ++match )
				names.insert( ( *match )[ 1 ] );

			return names;
		}

		bool all_in( const std::set< std::string >& names, const std::set< std::string >& others, const char* missing ) {
			bool all = true;

			for( const std::string& name : names ) {
				if( others.count( name ) )
					continue;

				std::printf( "  %s: %s\n", missing, name.c_str( ) );
				all = false;
			}

			return all;
		}

		bool test_report_documented( ) {
			const std::set< std::string > reported   = reported_names( );
			const std::set< std::string > documented = documented_names( );

			const bool written = all_in( reported, documented, "not in docs/verification.md" );
			const bool real    = all_in( documented, reported, "no class reports it" );

			return !reported.empty( ) && written && real;
		}

		constexpr test_t tests[]{
		    { "report finds changes", test_report_changes },
		    { "report has limits", test_report_limits },
		    { "report in a demo", test_report_stamps },
		    { "report once a tick", test_report_once_a_tick },
		    { "report of a last change", test_report_last_change },
		    { "report without room", test_report_cut },
		    { "report after a rewind", test_report_rewound },
		    { "report of the pacer", test_report_pacer },
		    { "report of a pacer switched on again", test_report_pacer_restart },
		    { "report of the driver's wait", test_report_driver_wait },
		    { "report of the vertex memory", test_report_vertex_memory },
		    { "report of vertex memory made late", test_report_vertex_memory_late },
		    { "report states are documented", test_report_documented },
		};
	}

	const add_tests_t add{ tests };
}
