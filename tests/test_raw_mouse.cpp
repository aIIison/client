#include "tests.h"
#include "address.h"
#include "config.h"
#include "detour.h"
#include "feature_table.h"
#include "fixes.h"
#include "fixes_signatures.h"
#include "x86.h"
#include "platform_signatures.h"
#include "raw_mouse.h"
#include "settings/feature_settings.h"
#include "fixes_test_support.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace p2sr::tests {
	namespace {
		// a small deterministic random source for the raw mouse model.
		struct mouse_random_t {
			std::uint32_t m_state;

			std::uint32_t next( std::uint32_t below ) noexcept {
				m_state = m_state * 1664525u + 1013904223u;
				return ( m_state >> 8 ) % below;
			}
		};

		// one run of reports, polls and reads through the game's own path and through the raw mouse thread's.
		struct mouse_stream_t {
			mouse_random_t m_random;
			bool           m_late_batches{ };  // some batches end only after the poll
			bool           m_at_poll{ };       // Linux: the counts join the game's sums at the poll, not at the read

			// stock: the input system's sums, and the reports waiting for the pump.
			std::int32_t  m_stock_x{ 7 };
			std::int32_t  m_stock_y{ -3 };
			std::uint32_t m_queued_x{ };
			std::uint32_t m_queued_y{ };

			// thread: the same leftover sums, the thread's shared sums and the latch, and the batch it is reading.
			std::int32_t       m_game_x{ 7 };
			std::int32_t       m_game_y{ -3 };
			os::RawMouseDeltas m_pending{ };
			RawMouseLatch      m_latch{ };
			std::uint32_t      m_batch_x{ };
			std::uint32_t      m_batch_y{ };

			// what was reported, what came late and what the reads handed out.
			std::uint64_t m_total_x{ };
			std::uint64_t m_late_x{ };
			std::uint64_t m_read_x{ };

			void end_batch( ) {
				m_pending.add( static_cast< std::int32_t >( m_batch_x ), static_cast< std::int32_t >( m_batch_y ) );
				m_batch_x = m_batch_y = 0;
			}

			// a report: big ones too, so the sums wrap.
			void report( ) {
				const std::int32_t x = m_random.next( 8 ) == 0
				                           ? static_cast< std::int32_t >( m_random.next( 0x7fffffff ) )
				                           : static_cast< std::int32_t >( m_random.next( 200 ) ) - 100;
				const std::int32_t y = static_cast< std::int32_t >( m_random.next( 200 ) ) - 100;
				m_queued_x += static_cast< std::uint32_t >( x );
				m_queued_y += static_cast< std::uint32_t >( y );
				m_batch_x += static_cast< std::uint32_t >( x );
				m_batch_y += static_cast< std::uint32_t >( y );
				m_total_x += static_cast< std::uint32_t >( x );

				// the thread ends a batch whenever it likes.
				if( m_random.next( 3 ) == 0 )
					end_batch( );
			}

			// PollInputState: the stock pump handles what is queued; the thread has read everything before the poll,
			// unless this run tests batches that arrive late.
			void poll( ) {
				m_stock_x  = static_cast< std::int32_t >( static_cast< std::uint32_t >( m_stock_x ) + m_queued_x );
				m_stock_y  = static_cast< std::int32_t >( static_cast< std::uint32_t >( m_stock_y ) + m_queued_y );
				m_queued_x = m_queued_y = 0;

				if( !m_late_batches || m_random.next( 2 ) == 0 )
					end_batch( );
				else
					m_late_x += m_batch_x != 0;

				m_latch.latch( m_pending );

				if( m_at_poll )
					m_latch.read( m_game_x, m_game_y );
			}

			// the getter: both paths give the same, unless a batch may be late.
			bool read( ) {
				int x    = m_game_x;
				int y    = m_game_y;
				m_game_x = m_game_y = 0;
				m_latch.read( x, y );
				m_read_x += static_cast< std::uint32_t >( x );

				if( !m_late_batches && ( x != m_stock_x || y != m_stock_y ) )
					return false;

				m_stock_x = m_stock_y = 0;
				return true;
			}

			// what is left: the last poll and read hand out everything.
			bool drains( ) {
				end_batch( );
				m_latch.latch( m_pending );
				int x{ m_game_x };
				int y{ m_game_y };
				m_latch.read( x, y );
				m_read_x += static_cast< std::uint32_t >( x );

				return !( !m_latch.empty( ) ||
				          static_cast< std::uint32_t >( m_read_x ) != static_cast< std::uint32_t >( m_total_x + 7 ) ||
				          ( m_late_batches && m_late_x == 0 ) );
			}
		};

		// the raw mouse thread gives the same deltas at every read as the game's own path without it, over a random
		// stream of reports, polls and reads with wrapping deltas. a batch read only after a poll moves to the next one
		// whole: nothing is lost or counted twice.
		bool test_raw_mouse_equality( ) {
			for( std::uint32_t seed = 1; seed <= 64; ++seed ) {
				mouse_stream_t stream{ { seed }, seed % 2 == 0, seed % 4 < 2 };

				for( int step = 0; step < 4000; ++step ) {
					const std::uint32_t what = stream.m_random.next( 10 );
					if( what < 6 )
						stream.report( );

					else if( what < 8 )
						stream.poll( );

					else if( !stream.read( ) )
						return false;
				}

				if( !stream.drains( ) )
					return false;
			}

			return true;
		}

		// a read the game drops (it takes the mouse after a load, or clears it
		// while leaving a level) empties the sums and leaves the divider's
		// carry alone; the same read, not dropped, moves it.
		bool test_dropped_mouse_read( ) {
			for( const bool dropped : { true, false } ) {
				// a read with counts waiting, dropped or not.
				os::RawMouseDeltas pending;
				RawMouseLatch      latch;
				CountDivider       divider;
				divider.set( 100, 60 );
				pending.add( 30, -20 );
				latch.latch( pending );
				int x{ 10 };  // the game's own sums
				int y{ -5 };
				hand_out_mouse_read( latch, divider, x, y, dropped );

				if( !latch.empty( ) || divider.carry_x( ) != ( dropped ? 0 : 40 ) ||
				    divider.carry_y( ) != ( dropped ? 0 : -25 ) )
					return false;

				// the next read that turns the view: 45 counts is within half a
				// bin of the middle, and past it only after the 40 above.
				x = 45;
				y = 0;
				hand_out_mouse_read( latch, divider, x, y, false );

				if( x != ( dropped ? 0 : 1 ) || y != 0 )
					return false;
			}

			return true;
		}

		// the counts x, y come out of the divider as want_x, want_y.
		bool reads_as( CountDivider& divider, int x, int y, int want_x, int want_y ) {
			divider.apply( x, y );
			return x == want_x && y == want_y;
		}

		// the bin of n raw counts a net total is in, the hand starting mid-bin.
		std::int64_t bin_of( std::int64_t total, std::int64_t n ) {
			const std::int64_t shifted = total + n / 2;
			return shifted >= 0 ? shifted / n : -( ( -shifted + n - 1 ) / n );
		}

		// one read's sum: mostly small, now and then one that wraps.
		int random_counts( mouse_random_t& random ) {
			if( random.next( 16 ) == 0 )
				return static_cast< int >( random.next( 0x7fffffff ) ) * ( random.next( 2 ) ? 1 : -1 );

			return static_cast< int >( random.next( 2000 ) ) - 1000;
		}

		// a random stream: every raw count is handed out or carried on each axis, and the carry stays below n, across
		// sums that wrap.
		bool divider_keeps_every_count( std::uint32_t seed ) {
			mouse_random_t random{ seed };
			CountDivider   stream;
			std::int64_t   left_x{ };  // raw counts not handed out as n each
			std::int64_t   left_y{ };
			std::int64_t   total_x{ };  // net raw counts since set( )
			std::int64_t   total_y{ };
			std::int64_t   given_x{ };  // net game counts since set( )
			std::int64_t   given_y{ };

			// reads of random sums, with the divider changed now and then.
			for( int step = 0; step < 4000; ++step ) {
				if( random.next( 20 ) == 0 ) {
					left_x  = 0;
					left_y  = 0;
					total_x = 0;
					total_y = 0;
					given_x = 0;
					given_y = 0;
					stream.set( random.next( 3 ) == 0 ? 1 : random.next( 3000 ),
					            random.next( 3 ) == 0 ? 1 : random.next( 3000 ) );
				}
				else {
					const int x = random_counts( random );
					const int y = random_counts( random );
					int       read_x{ x };
					int       read_y{ y };
					stream.apply( read_x, read_y );
					const std::int64_t nx = stream.divider_x( );
					const std::int64_t ny = stream.divider_y( );
					left_x += x - static_cast< std::int64_t >( read_x ) * nx;
					left_y += y - static_cast< std::int64_t >( read_y ) * ny;
					total_x += x;
					total_y += y;
					given_x += read_x;
					given_y += read_y;

					if( ( nx != 1 && given_x != bin_of( total_x, nx ) ) ||
					    ( ny != 1 && given_y != bin_of( total_y, ny ) ) )
						return false;

					if( stream.carry_x( ) >= nx || stream.carry_x( ) <= -nx || stream.carry_y( ) >= ny ||
					    stream.carry_y( ) <= -ny )
						return false;
				}

				if( left_x != stream.carry_x( ) || left_y != stream.carry_y( ) )
					return false;
			}

			return true;
		}

		// one divider on both axes: bins, reversals and the way back.
		bool divider_bins_hold( CountDivider& divider ) {
			// 500: half a bin, 250 raw counts, either way to the first count;
			// each next one 500 further.
			divider.set( 500, 500 );

			if( !reads_as( divider, 249, -250, 0, 0 ) || !reads_as( divider, 1, -1, 1, -1 ) ||
			    divider.carry_x( ) != -250 || divider.carry_y( ) != 249 || !reads_as( divider, 499, 0, 0, 0 ) ||
			    !reads_as( divider, 1, 0, 1, 0 ) )
				return false;

			// a reversal inside one read counts as across two: 800 then -300 is 500.
			divider.set( 500, 500 );

			if( !reads_as( divider, 800, 0, 2, 0 ) || !reads_as( divider, -300, 0, -1, 0 ) )
				return false;

			divider.set( 500, 500 );

			if( !reads_as( divider, 500, 0, 1, 0 ) )
				return false;

			// back where it started: every count back.
			divider.set( 500, 500 );

			if( !reads_as( divider, 1000, 7, 2, 0 ) || !reads_as( divider, -1000, -7, -2, 0 ) || divider.carry_x( ) )
				return false;

			return true;
		}

		// the count divider (viewsnaps): at 1 1 the sums pass untouched; at n it is a coarser sensor, with the hand in
		// the middle of a bin at set( ): the game counts floor( ( total + n / 2 ) / n ) of the net raw counts, per
		// axis.
		bool test_count_divider( ) {
			CountDivider divider;

			// 1 1: untouched, wrapped sums too.
			for( const int counts : { 0, 1, -1, 12345, INT32_MAX, INT32_MIN } ) {
				int x = counts;
				int y = counts;
				divider.apply( x, y );

				if( x != counts || y != counts )
					return false;
			}

			if( !divider_bins_hold( divider ) )
				return false;

			// per axis: 2045 on x, 1328 on y; an axis at 1 passes its counts
			// (wrap and all) while the other divides.
			divider.set( 2045, 1328 );

			if( divider.divider_x( ) != 2045 || divider.divider_y( ) != 1328 ||
			    !reads_as( divider, 1022, -664, 0, 0 ) || !reads_as( divider, 1, -1, 1, -1 ) )
				return false;

			divider.set( 1, 7 );

			if( !reads_as( divider, INT32_MIN, 3, INT32_MIN, 0 ) || !reads_as( divider, INT32_MAX, 1, INT32_MAX, 1 ) ||
			    divider.carry_y( ) != -3 )
				return false;

			divider.set( 0, 0 );

			if( divider.divider_x( ) != 1 || !reads_as( divider, 5, -3, 5, -3 ) )
				return false;

			// a random stream of reads, over several seeds.
			for( std::uint32_t seed = 1; seed <= 32; ++seed ) {
				if( !divider_keeps_every_count( seed ) )
					return false;
			}

			return true;
		}

		// the four virtuals at their starts (docs/re/raw_mouse.md); Windows has no GetMouseDelta signature.
		bool raw_mouse_on_windows( const game::platform_signatures_t& ported ) {
			static constexpr std::uint8_t attached_window[]{ 0x8b, 0x81, 0x90, 0x09, 0x00, 0x00, 0xc3 };
			static constexpr std::uint8_t set_cursor_icon[]{ 0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x50, 0x89,
			                                                 0x81, 0x60, 0x3e, 0x00, 0x00, 0xff, 0x15 };
			static constexpr std::uint8_t set_mouse_capture[]{ 0x55, 0x8b, 0xec, 0x56, 0x8b, 0x75, 0x08, 0x57,
			                                                   0x8b, 0xf9, 0x39, 0xb7, 0xc4, 0x3d, 0x00, 0x00 };
			static constexpr std::uint8_t accumulators[]{ 0x55, 0x8b, 0xec, 0x8b, 0x81, 0xbc, 0x3d, 0x00, 0x00, 0x8b,
			                                              0x55, 0x08, 0x89, 0x02, 0x8b, 0x81, 0xc0, 0x3d, 0x00, 0x00 };
			return !ported.mouse_delta_code && !ported.mouse_sums_code &&
			       matches_recorded( ported.attached_window_code, attached_window, sizeof( attached_window ) ) &&
			       matches_recorded( ported.set_cursor_icon_code, set_cursor_icon, sizeof( set_cursor_icon ) ) &&
			       matches_recorded( ported.set_mouse_capture_code, set_mouse_capture, sizeof( set_mouse_capture ) ) &&
			       matches_recorded( ported.raw_mouse_accumulators_code, accumulators, sizeof( accumulators ) );
		}

		// Linux has GetMouseDelta whole, in the engine and in the launcher, and none of the input system's checks.
		bool raw_mouse_on_linux( const game::platform_signatures_t& ported ) {
			static constexpr std::uint8_t mouse_delta[]{ 0xa1, 0xf4, 0x6f, 0xc3, 0x00, 0x0f, 0xb6, 0x4c,
			                                             0x24, 0x10, 0x8b, 0x10, 0x89, 0x44, 0x24, 0x04,
			                                             0x89, 0x4c, 0x24, 0x10, 0xff, 0x62, 0x54 };
			static constexpr std::uint8_t mouse_sums[]{
			    0x8b, 0x44, 0x24, 0x04, 0x66, 0x0f, 0xef, 0xc0, 0x8b, 0x54, 0x24, 0x08, 0xf3, 0x0f, 0x2a,
			    0x40, 0x24, 0xf3, 0x0f, 0x59, 0x80, 0xd0, 0x00, 0x00, 0x00, 0xf3, 0x0f, 0x2c, 0xc8, 0x66,
			    0x0f, 0xef, 0xc0, 0x89, 0x0a, 0x8b, 0x54, 0x24, 0x0c, 0xf3, 0x0f, 0x2a, 0x40, 0x28, 0xf3,
			    0x0f, 0x59, 0x80, 0xd4, 0x00, 0x00, 0x00, 0xf3, 0x0f, 0x2c, 0xc8, 0x89, 0x0a, 0xc7, 0x40,
			    0x28, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x40, 0x24, 0x00, 0x00, 0x00, 0x00, 0xc3 };
			return matches_recorded( ported.mouse_delta_code, mouse_delta, sizeof( mouse_delta ) ) &&
			       matches_recorded( ported.mouse_sums_code, mouse_sums, sizeof( mouse_sums ) ) &&
			       !ported.attached_window_code && !ported.set_cursor_icon_code && !ported.set_mouse_capture_code &&
			       !ported.raw_mouse_accumulators_code;
		}

		// the thread takes Windows' legacy mouse messages only while the game holds the mouse for mouse look: captured,
		// no cursor, m_rawinput on. a menu, the console, focus loss or m_rawinput 0 bring them back.
		bool test_raw_mouse_capture( ) {
			// only captured, without a cursor and with m_rawinput on.
			if( !raw_mouse_game_capture( true, true, 1 ) || raw_mouse_game_capture( false, true, 1 ) ||
			    raw_mouse_game_capture( true, false, 1 ) || raw_mouse_game_capture( true, true, 0 ) ||
			    raw_mouse_game_capture( false, false, 0 ) )
				return false;

			// nothing to hook outside the game: install refuses and changes nothing.
			RawMouse mouse;
			mouse.set_enabled( true );

			if( mouse.install( portal2_modules_t{ }, nullptr ) ||
			    mouse.install_mouse_delta( portal2_modules_t{ }, nullptr ) || mouse.installed( ) ||
			    mouse.divider_installed( ) || mouse.running( ) || mouse.reads( ) != 0 )
				return false;

			mouse.set_enabled( false );

			const game::platform_signatures_t& ported = game::portal2_platform_signatures( );

			// exactly one OS's bytes match.
			const bool on_windows = raw_mouse_on_windows( ported );
			const bool on_linux   = raw_mouse_on_linux( ported );

			return on_windows != on_linux;
		}

		// what the raw mouse row told the client.
		struct raw_mouse_client_t {
			int value{ -1 };
		};

		// keeps the raw mouse thread row's value.
		void apply_raw_mouse( void* context, feature_t which, int value, bool ) {
			if( which == feature_t::raw_mouse_thread )
				static_cast< raw_mouse_client_t* >( context )->value = value;
		}

		// on at first, listed under Input, and each switch reaches the client.
		bool raw_mouse_switches( Config& config, settings::FeatureSettings& rows, const raw_mouse_client_t& client ) {
			// the row as it appears.
			const setting_id_t    setting = config.find( "feature_raw_mouse_thread" );
			const setting_info_t* info    = config.info( setting );
			if( !( info && std::strcmp( info->m_section, "Input" ) == 0 &&
			       std::strcmp( info->m_label, "Mouse on its own thread" ) == 0 && config.toggle( setting ) &&
			       client.value == 1 ) )
				return false;

			// allowed in runs: no note under the row.
			char note[ 128 ]{ };
			settings::FeatureSettings::row_state( &rows, setting, note, sizeof( note ) );

			return note[ 0 ] == '\0' && config.set_toggle( setting, false ) && client.value == 0 &&
			       config.set_toggle( setting, true ) && client.value == 1;
		}

		// the settings row, against a client of its own.
		bool raw_mouse_row_switches( ) {
			raw_mouse_client_t client;

			settings::FeatureSettings::sources_t sources = row_sources( &client, &apply_raw_mouse );

			Config                    config;
			settings::FeatureSettings rows;
			const bool held = rows.install( config, sources ) && raw_mouse_switches( config, rows, client );

			rows.remove( );
			return held;
		}

		// the row: on by default, allowed in runs, served by Fixes as a performance row and listed under Input.
		bool test_raw_mouse_row( ) {
			const auto& row = feature_info( feature_t::raw_mouse_thread );
			if( row.m_default != 1 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
			    row.m_group != feature_group_t::performance ||
			    !fixes_row( static_cast< std::size_t >( feature_t::raw_mouse_thread ) ) ||
			    !performance_row( static_cast< std::size_t >( feature_t::raw_mouse_thread ) ) ||
			    !settings::FeatureSettings::listed( feature_t::raw_mouse_thread ) )
				return false;

			return raw_mouse_row_switches( );
		}

		// the mouse still: yaw kept; pitch kept upright past 15, or tilted under 45; a moved axis or the minimum keeps
		// the game's angle.
		bool unmoved_angles_held( ) {
			// each case is a new angle against the last one.
			float still[ 3 ]{ 89.0f - 0.0002f, 10.0001f, 0.0f };
			hold_unmoved_angles( { 89.0f, 10.0f, 0.0f }, still, 0.0f, 0.0f, true, 15.0f );
			float moved[ 3 ]{ 88.5f, 12.0f, 0.0f };
			hold_unmoved_angles( { 89.0f, 10.0f, 0.0f }, moved, 1.0f, 1.0f, true, 15.0f );
			float tilted[ 3 ]{ 60.5f, 10.0f, 0.0f };
			hold_unmoved_angles( { 60.0f, 10.0f, 0.0f }, tilted, 0.0f, 0.0f, false, 15.0f );
			float low[ 3 ]{ 10.5f, 10.0f, 0.0f };
			hold_unmoved_angles( { 10.0f, 10.0f, 0.0f }, low, 0.0f, 0.0f, true, 15.0f );
			float low_linux[ 3 ]{ 10.5f, 10.0f, 0.0f };
			hold_unmoved_angles( { 10.0f, 10.0f, 0.0f }, low_linux, 0.0f, 0.0f, true, 0.0f );

			if( still[ 0 ] != 89.0f || still[ 1 ] != 10.0f || moved[ 0 ] != 88.5f || moved[ 1 ] != 12.0f ||
			    tilted[ 0 ] != 60.5f || low[ 0 ] != 10.5f || low_linux[ 0 ] != 10.0f )
				return false;

			return true;
		}

		// both rows are on by default, allowed in runs as SAR's patches are, and listed.
		bool angle_decay_rows_hold( ) {
			for( const feature_t which : { feature_t::no_minor_angle_decay, feature_t::no_small_angle_decay } ) {
				const auto& row = feature_info( which );

				// on by default, allowed in runs as SAR's patches are.
				if( row.m_default != 1 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    !fixes_row( static_cast< std::size_t >( which ) ) || !settings::FeatureSettings::listed( which ) )
					return false;
			}

			return true;
		}

		// ApplyMouse and its arc cosine call in client.dll.
		bool apply_mouse_on_windows( const game::fixes_signatures_t& game ) {
			// C_Paint_Input::ApplyMouse, 0x10389100, through its up vector read,
			// and its arc cosine call's surroundings from 0x103894d9.
			static constexpr std::uint8_t apply[]{ 0x55, 0x8b, 0xec, 0x81, 0xec, 0x98, 0x00, 0x00, 0x00, 0x56, 0x6a,
			                                       0xff, 0x89, 0x4d, 0xfc, 0xe8, 0xec, 0x4b, 0xd0, 0xff, 0x8b, 0xf0,
			                                       0x83, 0xc4, 0x04, 0x85, 0xf6, 0x0f, 0x84, 0xa7, 0x05, 0x00, 0x00,
			                                       0x53, 0x8b, 0xce, 0xe8, 0x47, 0xf3, 0xf1, 0xff, 0xf3, 0x0f, 0x7e,
			                                       0x80, 0xc4, 0x00, 0x00, 0x00, 0x66, 0x0f, 0xd6, 0x45, 0xe4 };
			static constexpr std::uint8_t acos_site[]{
			    0xf3, 0x0f, 0x11, 0x45, 0x0c, 0xd9, 0x45, 0x0c, 0xe8, 0x9a, 0xd1, 0x32, 0x00, 0xd8, 0x0d,
			    0xf0, 0xfd, 0x73, 0x10, 0x8b, 0x0d, 0x24, 0xe8, 0x92, 0x10, 0x8b, 0x11, 0xd8, 0x2d, 0x00,
			    0xfe, 0x73, 0x10, 0x8b, 0x42, 0x4c, 0xd9, 0x5d, 0x0c, 0xff, 0xd0, 0xd8, 0x4d, 0x18 };

			// CHLClient's forwarders to IInput slots 26 to 28, 0x100d12f0,
			// reading the IInput* at 0x1093e7ec.
			static constexpr std::uint8_t forwarders[]{
			    0x8b, 0x0d, 0xec, 0xe7, 0x93, 0x10, 0x8b, 0x01, 0x8b, 0x50, 0x68, 0xff, 0xe2, 0xcc, 0xcc,
			    0xcc, 0x8b, 0x0d, 0xec, 0xe7, 0x93, 0x10, 0x8b, 0x01, 0x8b, 0x50, 0x6c, 0xff, 0xe2, 0xcc,
			    0xcc, 0xcc, 0x8b, 0x0d, 0xec, 0xe7, 0x93, 0x10, 0x8b, 0x01, 0x8b, 0x50, 0x70, 0xff, 0xe2 };

			// the call at 0x103894e1 goes to _CIacos at 0x106b6680.
			return matches_recorded( game.apply_mouse, apply, sizeof( apply ) ) &&
			       matches_recorded( game.apply_mouse_acos, acos_site, sizeof( acos_site ) ) &&
			       x86::movable_prologue( apply, Detour::min_prologue, Detour::max_prologue ) ==
			           game.apply_mouse_prologue &&
			       apply[ game.apply_mouse_local_player_call ] == 0xe8 &&
			       apply[ game.apply_mouse_portal_local_call ] == 0xe8 &&
			       Address( apply ).at< std::int32_t >( game.apply_mouse_portal_local_call + 9 ) ==
			           game.portal_local_up &&
			       Address( acos_site ).add( game.xref_apply_mouse_acos ).call_target( ) ==
			           Address( acos_site ).add( 0x106b6680 - 0x103894d9 ) &&
			       matches_recorded( game.client_input, forwarders, sizeof( forwarders ) ) &&
			       Address( forwarders ).at< std::uint32_t >( game.xref_client_input ) == 0x1093e7ecu &&
			       game.apply_mouse_slot == 56;
		}

		// ApplyMouse in client.so.
		bool apply_mouse_on_linux( const game::fixes_signatures_t& game ) {
			// Linux: ApplyMouse, client.so 0xbe6740, through its up vector
			// read, and CHLClient's forwarders, 0x9372a0, reading the
			// IInput* at 0x18af028. no arc cosine to replace.
			static constexpr std::uint8_t linux_apply[]{
			    0x55, 0x57, 0x56, 0x53, 0x81, 0xec, 0xb8, 0x00, 0x00, 0x00, 0x8b, 0xb4, 0x24, 0xd4, 0x00,
			    0x00, 0x00, 0x8b, 0xac, 0x24, 0xd8, 0x00, 0x00, 0x00, 0x6a, 0xff, 0xe8, 0x41, 0xda, 0xdd,
			    0xff, 0x83, 0xc4, 0x10, 0x85, 0xc0, 0x0f, 0x84, 0x92, 0x03, 0x00, 0x00, 0x83, 0xec, 0x0c,
			    0x89, 0xc3, 0x50, 0xe8, 0x8b, 0xcf, 0xc9, 0xff, 0x8b, 0x90, 0xc4, 0x00, 0x00, 0x00 };
			static constexpr std::uint8_t linux_forwarders[]{
			    0xa1, 0x28, 0xf0, 0x8a, 0x01, 0x8b, 0x10, 0x89, 0x44, 0x24, 0x04, 0xff, 0x62, 0x68, 0x66, 0x90,
			    0xa1, 0x28, 0xf0, 0x8a, 0x01, 0x8b, 0x10, 0x89, 0x44, 0x24, 0x04, 0xff, 0x62, 0x6c, 0x66, 0x90,
			    0xa1, 0x28, 0xf0, 0x8a, 0x01, 0x8b, 0x10, 0x89, 0x44, 0x24, 0x04, 0xff, 0x62, 0x70 };

			return matches_recorded( game.apply_mouse, linux_apply, sizeof( linux_apply ) ) &&
			       x86::movable_prologue( linux_apply, Detour::min_prologue, Detour::max_prologue ) ==
			           game.apply_mouse_prologue &&
			       linux_apply[ game.apply_mouse_local_player_call ] == 0xe8 &&
			       linux_apply[ game.apply_mouse_portal_local_call ] == 0xe8 &&
			       Address( linux_apply ).at< std::int32_t >( game.apply_mouse_portal_local_call + 7 ) ==
			           game.portal_local_up &&
			       matches_recorded( game.client_input, linux_forwarders, sizeof( linux_forwarders ) ) &&
			       Address( linux_forwarders ).at< std::uint32_t >( game.xref_client_input ) == 0x018af028u &&
			       game.small_angle_decay_min_pitch == 0.0f && game.apply_mouse_slot == 56;
		}

		// the small fix's rule, the rows, and each OS's signatures against its client's bytes (docs/re/angle_decay.md).
		bool test_angle_decay( ) {
			// the rule itself, the two rows, then the running OS's signatures.
			if( !unmoved_angles_held( ) || !angle_decay_rows_hold( ) )
				return false;

			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// Linux has no arc cosine to replace.
			return game.apply_mouse_acos ? apply_mouse_on_windows( game ) : apply_mouse_on_linux( game );
		}

		constexpr test_t tests[]{
		    { "fixes_angle_decay", test_angle_decay },
		    { "fixes_raw_mouse_equality", test_raw_mouse_equality },
		    { "fixes_raw_mouse_capture", test_raw_mouse_capture },
		    { "fixes_dropped_mouse_read", test_dropped_mouse_read },
		    { "fixes_count_divider", test_count_divider },
		    { "fixes_raw_mouse_row", test_raw_mouse_row },
		};
	}

	test_table_t raw_mouse_tests( ) noexcept {
		return make_table( tests );
	}
}
