#include "tests.h"

#include "events.h"
#include "game_state.h"
#include "elements/graph_element.h"
#include "hud/hud.h"
#include "hud/hud_layout.h"
#include "hud_test_support.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

namespace p2sr::tests {
	namespace {
		// what falls in the five seconds and in the half second the average covers.
		bool frame_windows_ok( ) {
			hud::frame_ring_t frames;

			// 150 frames: the 1% low is the slowest frame alone. a frame 6 s
			// ago falls out of the 5 s window, and one 0.4 s ago is in the
			// half second's average while one 0.6 s ago isn't.
			frames.clear( );
			frames.push( 0.5f );

			for( int frame = 0; frame < 149; ++frame )
				frames.push( 0.04f );

			const hud::frame_stats_t window  = hud::frame_stats( frames );
			const bool               windows = near( window.m_low_fps, 25.0f, 0.01f ) && near( window.m_min_fps, 25.0f, 0.01f ) &&
			                     near( window.m_fps, 25.0f, 0.01f );
			frames.clear( );
			frames.push( 0.1f );

			for( int frame = 0; frame < 10; ++frame )
				frames.push( 0.04f );

			const hud::frame_stats_t average = hud::frame_stats( frames );
			const bool               half    = near( average.m_fps, 11.0f / 0.5f, 0.01f ) &&
			                  near( average.m_frame_ms, 500.0f / 11.0f, 0.01f ) &&
			                  near( average.m_min_fps, 10.0f, 0.01f );
			frames.clear( );

			for( int frame = 0; frame < 15; ++frame )
				frames.push( 0.04f );

			const bool crossing = near( hud::frame_stats( frames ).m_fps, 25.0f, 0.01f );

			if( !( windows && half && crossing ) )
				std::printf( "  windows=%d half=%d crossing=%d\n", windows, half, crossing );

			return windows && half && crossing;
		}

		// the overlay's numbers: rate and frame time over half a second, the 1% low and the slowest and
		// fastest frames over five seconds; nothing without a frame.
		bool test_perf_stats( ) {
			hud::frame_ring_t frames;
			const bool        empty = !hud::frame_stats( frames ).m_known;

			// 4 ms frames: 250 FPS, 4.00 ms, every number the same.
			for( int frame = 0; frame < 500; ++frame )
				frames.push( 0.004f );

			const hud::frame_stats_t steady = hud::frame_stats( frames );
			const bool               even   = steady.m_known && near( steady.m_fps, 250.0f, 0.1f ) &&
			                  near( steady.m_frame_ms, 4.0f, 0.001f ) && near( steady.m_low_fps, 250.0f, 0.1f ) &&
			                  near( steady.m_min_fps, 250.0f, 0.1f ) && near( steady.m_max_fps, 250.0f, 0.1f );

			// 990 frames of 4 ms and 10 of 20 ms (4.16 s, all in the window):
			// the 1% low is the ten slow ones' rate, 50; min 50, max 250.
			frames.clear( );

			for( int frame = 0; frame < 1000; ++frame )
				frames.push( frame % 100 == 50 ? 0.02f : 0.004f );

			const hud::frame_stats_t hitches = hud::frame_stats( frames );
			const bool               low     = near( hitches.m_low_fps, 50.0f, 0.01f ) && near( hitches.m_min_fps, 50.0f, 0.01f ) &&
			                 near( hitches.m_max_fps, 250.0f, 0.1f );

			const bool windows = frame_windows_ok( );

			// the ring: the newest max_frames, the oldest dropped.
			frames.clear( );

			for( std::size_t frame = 0; frame < hud::max_frames + 10; ++frame )
				frames.push( static_cast< float >( frame ) );

			const bool ring = frames.count( ) == hud::max_frames &&
			                  frames.newest( 0 ) == static_cast< float >( hud::max_frames + 9 ) &&
			                  frames.newest( hud::max_frames - 1 ) == 10.0f;

			if( !( empty && even && low && windows && ring ) )
				std::printf( "  empty=%d even=%d low=%d (%g %g %g) windows=%d ring=%d\n", empty, even, low,
				             static_cast< double >( hitches.m_low_fps ), static_cast< double >( hitches.m_min_fps ),
				             static_cast< double >( hitches.m_max_fps ), windows, ring );

			return empty && even && low && windows && ring;
		}

		// the graphs: frames into columns of 1/30 s, a long frame
		// filling each column it covers; a column's points as a fraction of
		// the graph's top, the columns not there yet empty.
		bool test_perf_graph( ) {
			const bool points = graph_point( 0.0f ) == graph_lowest && graph_point( -1.0f ) == graph_lowest &&
			                    graph_point( std::nanf( "" ) ) == graph_lowest &&
			                    graph_point( 2.0f ) == static_cast< char >( graph_lowest + graph_levels - 1 ) &&
			                    near( graph_fraction( graph_point( 0.5f ) ), 0.5f ) &&
			                    near( graph_fraction( graph_point( 1.0f ) ), 1.0f, 0.0001f ) &&
			                    graph_fraction( graph_no_point ) < 0.0f;

			// a second at 60 FPS: 30 columns of two frames each.
			hud::GraphColumns columns;
			bool              completed = false;

			for( int frame = 0; frame < 60; ++frame )
				completed = columns.add( 1.0f / 60.0f ) || completed;

			const bool second = completed && columns.columns( ).count( ) == 30 &&
			                    near( columns.columns( ).newest( 0 ).m_slowest, 1.0f / 60.0f, 0.0001f );

			// a 100 ms frame: three more columns, each with that frame.
			columns.add( 0.1f );
			const bool hitch = columns.columns( ).count( ) == 33 &&
			                   near( columns.columns( ).newest( 0 ).m_slowest, 0.1f ) &&
			                   near( columns.columns( ).newest( 2 ).m_slowest, 0.1f ) &&
			                   near( columns.columns( ).newest( 3 ).m_slowest, 1.0f / 60.0f, 0.0001f );

			// a 5 s graph (150 columns): 117 empty, then the 30 at 16.7 ms of
			// a 20 ms top and the three at the top; the FPS graph at 120.
			char frame_time[ hud::max_graph_columns + 1 ];
			char fps[ hud::max_graph_columns + 1 ];
			hud::graph_points( columns.columns( ), 150, hud::graph_kind_t::frame_time, 20.0f, frame_time,
			                   sizeof( frame_time ) );
			hud::graph_points( columns.columns( ), 150, hud::graph_kind_t::fps, 120.0f, fps, sizeof( fps ) );
			const bool drawn = std::strlen( frame_time ) == 150 && frame_time[ 116 ] == graph_no_point &&
			                   near( graph_fraction( frame_time[ 117 ] ), 1000.0f / 60.0f / 20.0f ) &&
			                   frame_time[ 149 ] == graph_point( 1.0f ) && near( graph_fraction( fps[ 117 ] ), 0.5f ) &&
			                   near( graph_fraction( fps[ 149 ] ), 10.0f / 120.0f );

			// a buffer too small for the length holds what fits.
			char small[ 8 ];
			hud::graph_points( columns.columns( ), 150, hud::graph_kind_t::frame_time, 20.0f, small, sizeof( small ) );
			const bool capped = std::strlen( small ) == 7;

			if( !( points && second && hitch && drawn && capped ) )
				std::printf( "points=%d second=%d (%u) hitch=%d drawn=%d capped=%d\n", points, second,
				             static_cast< unsigned >( columns.columns( ).count( ) ), hitch, drawn, capped );

			return points && second && hitch && drawn && capped;
		}

		// an option's value by its id; -1 when the table has none.
		std::int32_t option_value( const hud::option_table_t& table, const hud::option_values_t& values,
		                           const char* id ) {
			const std::size_t option = table.find( id );

			return option < table.count( ) ? values[ option ] : -1;
		}

		// the overlay is off in every layout by default, the frame rate its
		// only part on, its graphs 5 s long with tops of 20 ms and 300 FPS.
		bool test_perf_options( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const std::size_t index    = rig.find( "performance" );
			if( index >= registry.count( ) )
				return false;

			bool hidden = true;

			for( std::size_t layout = 0; layout < hud::layout_count; ++layout )
				hidden = hidden && !registry.placement( index, static_cast< hud::layout_id_t >( layout ) ).m_visible;

			const hud::option_table_t  table  = registry.options( index );
			const hud::option_values_t values = registry.values( index );
			const bool                 defaults =
			    table.count( ) == hud::common_option_count + hud::max_element_options &&
			    option_value( table, values, "fps" ) == 1 && option_value( table, values, "frame_time" ) == 0 &&
			    option_value( table, values, "low" ) == 0 && option_value( table, values, "min_max" ) == 0 &&
			    option_value( table, values, "frame_graph" ) == 0 && option_value( table, values, "fps_graph" ) == 0 &&
			    option_value( table, values, "graph_length" ) == 5 && option_value( table, values, "graph_ms" ) == 20 &&
			    option_value( table, values, "graph_fps" ) == 300 && option_value( table, values, "title" ) == 0 &&
			    option_value( table, values, "labels" ) == 1 && option_value( table, values, "layout" ) == 0;

			// the length takes 2 to 10 s; a change is saved with the layout.
			const std::size_t length = table.find( "graph_length" );
			const bool        saved  = registry.set_value( index, length, 10 ) && !registry.set_value( index, length, 11 ) &&
			                   !registry.set_value( index, length, 1 ) &&
			                   std::strstr( stored_text( rig.m_hud.registry( ), "cm", "performance" ).c_str( ),
			                                "graph_length=10" ) != nullptr;

			if( !( hidden && defaults && saved ) )
				std::printf( "hidden=%d defaults=%d saved=%d\n", hidden, defaults, saved );

			return hidden && defaults && saved;
		}

		// the overlay costs nothing off. on, numbers are formatted at most four times a second and only when
		// they read differently, a graph only while shown and at most once per column.
		bool test_perf_cost( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry&       registry    = rig.m_hud.registry( );
			const hud::Performance& performance = rig.m_hud.performance( );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.settle( );
			// off: a second of frames formats and pushes nothing.
			std::uint64_t       pushes  = rig.m_hud.pushes( );
			const std::uint64_t formats = performance.formats( );
			run_frames( rig, 100, 0.01f );
			const bool off = rig.m_hud.pushes( ) == pushes && performance.formats( ) == formats;

			// on: a second at 100 FPS formats the frame rate once on, then at
			// each refresh it reads differently (once here: "100" from then);
			// its width follows when its length changes.
			const std::size_t index = rig.find( "performance" );
			const bool        shown = registry.set_visible( index, true );
			pushes                  = rig.m_hud.pushes( );
			run_frames( rig, 100, 0.01f );
			const std::uint64_t first = performance.formats( ) - formats;
			const bool          on    = shown && std::strcmp( performance.text( hud::perf_value_t::fps ), "100" ) == 0 &&
			                first >= 1 && first <= 3 && rig.m_hud.pushes( ) - pushes >= first &&
			                rig.m_hud.pushes( ) - pushes <= 2 * first;
			const std::uint64_t steady = performance.formats( );
			run_frames( rig, 100, 0.01f );
			const bool still = performance.formats( ) == steady &&
			                   performance.text( hud::perf_value_t::frame_time )[ 0 ] == '\0';

			// the frame time turned on: formatted at once, "10.00".
			const hud::option_table_t table = registry.options( index );
			const bool                part  = registry.set_value( index, table.find( "frame_time" ), 1 ) &&
			                  std::strcmp( performance.text( hud::perf_value_t::frame_time ), "10.00" ) == 0;

			// the frame time graph: points at most once per column, 30 a second.
			pushes           = rig.m_hud.pushes( );
			const bool graph = registry.set_value( index, table.find( "frame_graph" ), 1 ) &&
			                   std::strlen( performance.text( hud::perf_value_t::frame_graph ) ) == 150;
			run_frames( rig, 50, 0.02f );
			const std::uint64_t graphed = rig.m_hud.pushes( ) - pushes;
			const bool          drawn   = graph && graphed >= 25 && graphed <= 1 + 30 + 4 * 3 &&
			                   performance.text( hud::perf_value_t::frame_graph )[ 149 ] == graph_point( 1.0f );

			// off again: nothing.
			const bool          hide   = registry.set_visible( index, false );
			const std::uint64_t before = performance.formats( );
			pushes                     = rig.m_hud.pushes( );
			run_frames( rig, 100, 0.005f );
			const bool quiet = hide && rig.m_hud.pushes( ) == pushes && performance.formats( ) == before;

			if( !( off && on && still && part && drawn && quiet ) )
				std::printf( "off=%d on=%d (%s, %u formats) still=%d part=%d drawn=%d (%u pushes) quiet=%d\n", off, on,
				             performance.text( hud::perf_value_t::fps ), static_cast< unsigned >( first ), still, part,
				             drawn, static_cast< unsigned >( graphed ), quiet );

			return off && on && still && part && drawn && quiet;
		}

		// the editor's preview works the overlay out, hidden or not, with
		// every part, so each shows as soon as the player turns it on.
		bool test_perf_preview( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			const bool opened = rig.open( );

			for( int frame = 0; frame < 40; ++frame )
				rig.m_events.dispatch( frame_event_t{ 0, 0.01f, &rig.m_state } );

			const hud::Performance& performance = rig.m_hud.performance( );
			const bool              parts       = std::strcmp( performance.text( hud::perf_value_t::fps ), "100" ) == 0 &&
			                   std::strcmp( performance.text( hud::perf_value_t::frame_time ), "10.00" ) == 0 &&
			                   std::strcmp( performance.text( hud::perf_value_t::low ), "100" ) == 0 &&
			                   std::strcmp( performance.text( hud::perf_value_t::max ), "100" ) == 0 &&
			                   std::strlen( performance.text( hud::perf_value_t::fps_graph ) ) == 150;

			if( !( opened && parts ) )
				std::printf( "opened=%d parts=%d (%s %s)\n", opened, parts, performance.text( hud::perf_value_t::fps ),
				             performance.text( hud::perf_value_t::frame_time ) );

			return opened && parts;
		}

		// a value's width follows its text: wider at once, narrower
		// only once a shorter text held for fit_hold_seconds (the longest of
		// them), at once when an option changed what shows.
		bool test_fit_hold( ) {
			hud::fit_t fit{ };
			const bool grew = hud::fit_length( fit, 2, 0.0 ) && fit.m_width == 2 && hud::fit_length( fit, 3, 1.0 ) &&
			                  fit.m_width == 3;
			const bool held = !hud::fit_length( fit, 2, 1.5 ) && !hud::fit_length( fit, 1, 2.0 ) && fit.m_width == 3 &&
			                  !hud::settle_fit( fit, 3.4 ) && fit.m_width == 3;
			const bool settled = hud::settle_fit( fit, 3.5 ) && fit.m_width == 2 &&
			                     hud::next_narrowing( 0.0, fit ) == 5.5 && hud::settle_fit( fit, 5.5 ) &&
			                     fit.m_width == 1 && hud::next_narrowing( 0.0, fit ) == 0.0;
			const bool flicker = hud::fit_length( fit, 3, 6.0 ) && !hud::fit_length( fit, 2, 6.1 ) &&
			                     !hud::fit_length( fit, 3, 6.2 ) && hud::next_narrowing( 0.0, fit ) == 0.0 &&
			                     fit.m_width == 3;

			const bool at_once = hud::fit_length( fit, 1, 7.0, true ) && fit.m_width == 1 &&
			                     hud::text_length( "\xE2\x80\x94" ) == 1 && hud::text_length( "-12.48" ) == 6;
			if( !( grew && held && settled && flicker && at_once ) )
				std::printf( "grew=%d held=%d settled=%d flicker=%d at_once=%d\n", grew, held, settled, flicker,
				             at_once );

			return grew && held && settled && flicker && at_once;
		}

		// 10 ms frames with these latencies, 0 for none; every 40th present of 20 ms spikes to 100.
		void latency_frames( hud::Performance& performance, const hud::perf_view_t& view, int count, float present_ms,
		                     float screen_ms ) {
			for( int frame = 0; frame < count; ++frame ) {
				if( present_ms > 0.0f ) {
					const bool spike = frame % 40 == 0 && present_ms == 20.0f;
					performance.add_latency( { spike ? 100.0f : present_ms, latency_kind_t::to_present } );
				}

				if( screen_ms > 0.0f )
					performance.add_latency( { screen_ms, latency_kind_t::to_screen } );

				performance.frame( 0.01f, view, false );
			}
		}

		// latencies: the input delay's half-second average and five-second 1% high, to the display or, after
		// two seconds without one, to present; render time only with readings; the graph takes the longest.
		bool test_perf_latency( ) {
			hud::Performance performance;
			hud::perf_view_t view{ };
			view.m_fps         = false;
			view.m_delay       = 2;
			view.m_render      = true;
			view.m_delay_graph = true;
			const auto text    = [ & ]( hud::perf_value_t value ) { return std::string{ performance.text( value ) }; };

			// four seconds with a 100 ms spike every 40 frames, then one plain:
			// the average 20, the 1% high the spikes'.
			latency_frames( performance, view, 400, 20.0f, 0.0f );
			latency_frames( performance, view, 100, 25.0f, 0.0f );
			const bool present = text( hud::perf_value_t::delay ) == "25.0" &&
			                     text( hud::perf_value_t::delay_high ) == "100.0" && !performance.row( ).m_to_screen &&
			                     !performance.row( ).m_render_known;

			// a display time: the input delay runs to the screen from then on.
			latency_frames( performance, view, 60, 20.0f, 30.0f );
			const std::string graph  = text( hud::perf_value_t::delay_graph );
			const bool        screen = performance.row( ).m_to_screen && text( hud::perf_value_t::delay ) == "30.0" &&
			                    text( hud::perf_value_t::delay_high ) == "30.0" && graph.size( ) == 150 &&
			                    graph.back( ) == graph_point( 30.0f / 40.0f );

			// render times, 16 at once: shown while they come, gone two seconds on.
			for( int reading = 0; reading < 16; ++reading )
				performance.add_latency( { 6.0f, latency_kind_t::render } );

			latency_frames( performance, view, 30, 0.0f, 30.0f );
			const bool render = performance.row( ).m_render_known && text( hud::perf_value_t::render ) == "6.0";
			latency_frames( performance, view, 250, 22.0f, 0.0f );
			const bool fell = !performance.row( ).m_render_known && !performance.row( ).m_to_screen &&
			                  text( hud::perf_value_t::delay ) == "22.0";

			if( !( present && screen && render && fell ) )
				std::printf( "present=%d screen=%d render=%d fell=%d (%s / %s / %s)\n", present, screen, render, fell,
				             text( hud::perf_value_t::delay ).c_str( ), text( hud::perf_value_t::delay_high ).c_str( ),
				             text( hud::perf_value_t::render ).c_str( ) );

			return present && screen && render && fell;
		}

		// nothing is timed unless a latency shows: the source isn't
		// asked while every latency option is off or the overlay hidden, is
		// told once when they stop, and is asked for only what shows.
		bool test_perf_latency_source( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry&         registry = rig.m_hud.registry( );
			const std::size_t         index    = rig.find( "performance" );
			const hud::option_table_t table    = registry.options( index );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.settle( );
			// shown, with the frame rate alone: never asked.
			const bool shown = registry.set_visible( index, true );
			run_frames( rig, 50, 0.01f );
			const bool idle = shown && rig.m_latency_calls == 0;

			// the input delay: asked each frame for it alone.
			const bool delay_on = registry.set_value( index, table.find( "input_delay" ), 1 );
			run_frames( rig, 50, 0.01f );
			const hud::Performance& performance = rig.m_hud.performance( );
			const bool              delay       = delay_on && rig.m_latency_calls == 50 && rig.m_latency_delay && !rig.m_latency_render &&
			                   std::strcmp( performance.text( hud::perf_value_t::delay ), "16.0" ) == 0 &&
			                   performance.row( ).m_to_screen;

			// the render time too, then both off: told once, then left alone.
			const bool render = registry.set_value( index, table.find( "render_time" ), 1 ) &&
			                    ( run_frames( rig, 1, 0.01f ), rig.m_latency_render );
			registry.set_value( index, table.find( "input_delay" ), 0 );
			registry.set_value( index, table.find( "render_time" ), 0 );
			const std::uint32_t before = rig.m_latency_calls;
			run_frames( rig, 50, 0.01f );
			const bool stopped = rig.m_latency_calls == before + 1 && !rig.m_latency_delay && !rig.m_latency_render;

			// the graph alone times the input delay; hiding the overlay stops it.
			registry.set_value( index, table.find( "delay_graph" ), 1 );
			run_frames( rig, 5, 0.01f );
			const bool          graph  = rig.m_latency_delay;
			const bool          hidden = registry.set_visible( index, false );
			const std::uint32_t asked  = rig.m_latency_calls;
			run_frames( rig, 50, 0.01f );
			const bool quiet = hidden && rig.m_latency_calls == asked + 1 && !rig.m_latency_delay;

			if( !( idle && delay && render && stopped && graph && quiet ) )
				std::printf( "idle=%d delay=%d render=%d stopped=%d graph=%d quiet=%d (%u calls)\n", idle, delay,
				             render, stopped, graph, quiet, static_cast< unsigned >( rig.m_latency_calls ) );

			return idle && delay && render && stopped && graph && quiet;
		}

		// a rate past 999 reads as it is.
		bool test_perf_high_rate( ) {
			hud::Performance performance;
			hud::perf_view_t view{ };
			view.m_low     = true;
			view.m_min_max = true;

			for( int frame = 0; frame < 4000; ++frame )
				performance.frame( 0.0004f, view, false );

			bool whole = true;

			for( const hud::perf_value_t value :
			     { hud::perf_value_t::fps, hud::perf_value_t::low, hud::perf_value_t::min, hud::perf_value_t::max } )
				whole = whole && std::strcmp( performance.text( value ), "2500" ) == 0;

			if( !whole )
				std::printf( "fps=%s low=%s\n", performance.text( hud::perf_value_t::fps ),
				             performance.text( hud::perf_value_t::low ) );

			return whole;
		}

		constexpr test_t tests[]{
		    { "perf_stats", test_perf_stats },
		    { "perf_graph", test_perf_graph },
		    { "perf_options", test_perf_options },
		    { "perf_cost", test_perf_cost },
		    { "perf_preview", test_perf_preview },
		    { "perf_high_rate", test_perf_high_rate },
		    { "perf_latency", test_perf_latency },
		    { "perf_latency_source", test_perf_latency_source },
		    { "fit hold", test_fit_hold },
		};
	}

	test_table_t hud_perf_tests( ) noexcept {
		return make_table( tests );
	}
}
