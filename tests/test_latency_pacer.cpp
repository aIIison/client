#include "tests.h"
#include "latency/latency_pacer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <random>
#include <vector>

namespace p2sr::tests {
	namespace {
		constexpr double ms{ 0.001 };
		constexpr double second_ticks{ 60.0 };

		// a game on a PC: how long each part takes with a frame, in ms.
		struct pc_t {
			double m_game{ 0.4 };    // from the frame's start until its commands are at the GPU
			double m_gpu{ 0.3 };     // the GPU's part
			double m_tick{ 0.7 };    // what a simulated tick adds to the game's part
			double m_cap{ };         // fps_max's interval
			double m_refresh{ };     // vsync: the display's interval
			bool   m_variable{ };    // which waits for the frame instead
			double m_later_gpu{ };   // the GPU's part from the 5000th frame on
			double m_jitter{ 0.1 };  // how much every part varies
		};

		// what a run came to: frames a second, the 1% low of it, and the usual time from a frame's input to its picture.
		struct played_t {
			double m_fps;
			double m_low;
			double m_latency;
		};

		// frames through the game's thread, the GPU and the display, each with one at a time, and at most three on
		// their way. the pacer sees them as the Vulkan layer does: a display's time comes late, by a different amount
		// each time.
		class Pipeline {
		public:
			Pipeline( const pc_t& pc, bool paced ) : m_pc{ pc }, m_paced{ paced } {
				if( pc.m_refresh > 0.0 )
					m_pacer.set_rate( static_cast< std::int32_t >( std::lround( 1000.0 / pc.m_refresh ) ) );
			}

			played_t play( ) {
				for( std::uint64_t frame = 1; frame <= frames; ++frame )
					run( frame );

				return result( );
			}

		private:
			static constexpr std::uint64_t frames{ 14000 };
			static constexpr std::size_t   settled{ 8000 };
			static constexpr std::size_t   most_waiting{ 3 };

			void run( std::uint64_t frame ) {
				const double ready = m_game_free;
				double       start = std::max( ready, m_last_start + m_pc.m_cap * ms );
				if( m_shown.size( ) >= most_waiting )
					start = std::max( start, m_shown[ m_shown.size( ) - most_waiting ] );

				tell( start );
				if( m_paced )
					start = wait( frame, start );

				const bool ticks = std::floor( start * second_ticks ) != std::floor( m_last_start * second_ticks );
				m_pacer.started( frame, ready, start, ticks );
				m_last_start = start;

				// the game's part, whose first four fifths keep its thread busy.
				const double game  = vary( m_pc.m_game );
				const double tick  = ticks ? m_pc.m_tick * ms : 0.0;
				const double later = m_pc.m_later_gpu > 0.0 && frame > 5000 ? m_pc.m_later_gpu : m_pc.m_gpu;
				const double draws = vary( later );
				m_game_free        = start + game * 0.8 + tick;

				paced_frame_t end{ };
				end.m_frame     = frame;
				end.m_submitted = start + game + tick;
				end.m_finished  = std::max( end.m_submitted, m_gpu_free ) + draws;
				m_gpu_free      = end.m_finished;

				const double shown = m_pc.m_refresh > 0.0 ? show( end.m_finished ) : end.m_finished;
				if( m_pc.m_refresh > 0.0 ) {
					hold( end, draws );
					end.m_shown = shown + ( 0.5 + 1.3 * m_chance( m_random ) ) * ms;
				}

				m_ends.push_back( end );
				m_shown.push_back( shown );
				m_latency.push_back( shown - start );
			}

			// when the display takes a frame that is done then.
			double show( double finished ) {
				const double refresh = m_pc.m_refresh * ms;
				const double free    = std::max( finished, m_display_free );
				const double shown   = m_pc.m_variable ? free : ( std::floor( free / refresh + 1e-6 ) + 1.0 ) * refresh;
				m_display_free       = m_pc.m_variable ? shown + refresh : shown;

				return shown;
			}

			// while two more frames wait for the display, the driver keeps this one's commands until the last one is shown.
			void hold( paced_frame_t& end, double draws ) {
				const std::size_t shown = m_shown.size( );
				if( shown >= 2 && end.m_submitted < m_shown[ shown - 2 ] ) {
					end.m_submitted = m_shown.back( );
					end.m_finished  = std::max( end.m_submitted, m_drawn ) + draws;
				}

				m_drawn = end.m_finished;
			}

			// the pacer hears of every frame that ended by now.
			void tell( double now ) {
				while( !m_ends.empty( ) && told_at( m_ends.front( ) ) <= now ) {
					m_pacer.finished( m_ends.front( ) );
					m_ends.pop_front( );
				}
			}

			static double told_at( const paced_frame_t& end ) {
				return std::max( end.m_finished, end.m_shown );
			}

			// as the frame limiter: it waits, and looks again when another frame has ended.
			double wait( std::uint64_t frame, double now ) {
				const double next_tick = ( std::floor( m_last_start * second_ticks ) + 1.0 ) / second_ticks;
				for( int look = 0; look < 6; ++look ) {
					const double start = m_pacer.start( frame, now, next_tick );
					if( !( start > now ) )
						break;

					now = m_ends.empty( ) ? start : std::min( start, told_at( m_ends.front( ) ) );
					tell( now );
				}

				return now;
			}

			double vary( double part ) {
				return part * ms * ( 1.0 + m_pc.m_jitter * ( 2.0 * m_chance( m_random ) - 1.0 ) );
			}

			played_t result( ) {
				std::vector< double > intervals;
				for( std::size_t index = settled; index < m_shown.size( ); ++index )
					intervals.push_back( m_shown[ index ] - m_shown[ index - 1 ] );

				std::vector< double > latency( m_latency.begin( ) + settled, m_latency.end( ) );
				std::sort( intervals.begin( ), intervals.end( ) );
				std::sort( latency.begin( ), latency.end( ) );

				const double took = m_shown.back( ) - m_shown[ settled - 1 ];
				return { static_cast< double >( intervals.size( ) ) / took,
				         1.0 / intervals[ intervals.size( ) * 99 / 100 ], latency[ latency.size( ) / 2 ] / ms };
			}

			pc_t         m_pc;
			bool         m_paced;
			LatencyPacer m_pacer;

			std::mt19937                             m_random{ 1 };
			std::uniform_real_distribution< double > m_chance{ 0.0, 1.0 };

			double                      m_game_free{ };
			double                      m_gpu_free{ };
			double                      m_display_free{ };
			double                      m_drawn{ };
			double                      m_last_start{ };
			std::deque< paced_frame_t > m_ends;
			std::vector< double >       m_shown;
			std::vector< double >       m_latency;
		};

		// whether Low latency leaves this share of the latency, and the frame rate and its lows as they were.
		bool pacing_leaves( const pc_t& pc, double share ) {
			const played_t off   = Pipeline{ pc, false }.play( );
			const played_t paced = Pipeline{ pc, true }.play( );

			return paced.m_latency <= off.m_latency * share && paced.m_fps >= off.m_fps * 0.95 &&
			       paced.m_low >= off.m_low * 0.95;
		}

		// where the GPU is slower than the game, no frame waits for it any more.
		bool test_pacing_gpu( ) {
			pc_t fast{ };
			fast.m_gpu = 0.7;

			pc_t slow{ };
			slow.m_game = 1.5;
			slow.m_gpu  = 5.0;

			// it becomes the slower one on the way.
			pc_t turns_slow{ };
			turns_slow.m_later_gpu = 1.0;

			return pacing_leaves( fast, 0.6 ) && pacing_leaves( slow, 0.5 ) && pacing_leaves( turns_slow, 0.6 );
		}

		// under vsync a frame is ready just before its refresh, on a display with a variable refresh rate too.
		bool test_pacing_vsync( ) {
			pc_t slow_display{ };
			slow_display.m_refresh = 1000.0 / 60.0;

			pc_t fast_display{ };
			fast_display.m_refresh = 1000.0 / 360.0;

			pc_t variable{ };
			variable.m_refresh  = 1000.0 / 240.0;
			variable.m_variable = true;

			return pacing_leaves( slow_display, 0.1 ) && pacing_leaves( fast_display, 0.3 ) &&
			       pacing_leaves( variable, 0.25 );
		}

		// a GPU that hardly keeps up with the display, or doesn't, loses no more frames than without the pacing.
		bool test_pacing_slow_vsync( ) {
			pc_t hardly{ };
			hardly.m_refresh = 1000.0 / 60.0;
			hardly.m_game    = 4.0;
			hardly.m_gpu     = 16.0;

			pc_t too_slow  = hardly;
			too_slow.m_gpu = 18.0;

			// it kept up before.
			pc_t gets_slow        = hardly;
			gets_slow.m_gpu       = 6.0;
			gets_slow.m_later_gpu = 18.0;

			pc_t variable       = too_slow;
			variable.m_variable = true;
			variable.m_refresh  = 1000.0 / 240.0;
			variable.m_gpu      = 6.6;

			return pacing_leaves( hardly, 1.0 ) && pacing_leaves( too_slow, 0.8 ) && pacing_leaves( gets_slow, 0.8 ) &&
			       pacing_leaves( variable, 0.7 );
		}

		// a game that nothing holds back runs as without the pacing: the game itself or fps_max is the slowest part.
		bool test_pacing_nothing_waits( ) {
			const pc_t game{ };

			pc_t capped{ };
			capped.m_cap = 1000.0 / 360.0;

			pc_t capped_vsync{ };
			capped_vsync.m_refresh = 1000.0 / 60.0;
			capped_vsync.m_cap     = 1000.0 / 50.0;

			return pacing_leaves( game, 1.01 ) && pacing_leaves( capped, 1.01 ) && pacing_leaves( capped_vsync, 1.01 );
		}

		// what isn't known holds nothing: the first frames, a frame that ended already, and the first one after a load.
		bool test_pacing_unknown( ) {
			LatencyPacer pacer;
			const bool   first = pacer.start( 1, 1.0, 0.0 ) == 0.0;

			// frames that queue, one each 5 ms.
			for( std::uint64_t frame = 1; frame <= 50; ++frame ) {
				const double turn = 1.0 + static_cast< double >( frame ) * 5.0 * ms;
				pacer.started( frame, turn - 15.0 * ms, turn - 15.0 * ms, false );
				pacer.finished( { frame, turn - 10.0 * ms, turn, 0.0 } );
			}

			const double now    = 1.25;
			const bool   holds  = pacer.start( 52, now, 0.0 ) > now;
			const bool   passed = pacer.start( 50, now, 0.0 ) == 0.0;
			const bool   loaded = pacer.start( 51, now + 2.0 * LatencyPacer::stale_after, 0.0 ) == 0.0;

			return first && holds && passed && loaded;
		}

		constexpr test_t tests[]{
		    { "fixes_pacing_gpu", test_pacing_gpu },
		    { "fixes_pacing_vsync", test_pacing_vsync },
		    { "fixes_pacing_slow_vsync", test_pacing_slow_vsync },
		    { "fixes_pacing_nothing_waits", test_pacing_nothing_waits },
		    { "fixes_pacing_unknown", test_pacing_unknown },
		};
	}

	const add_tests_t add{ tests };
}
