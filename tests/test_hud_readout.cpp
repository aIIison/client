#include "tests.h"

#include "events.h"
#include "game_state.h"
#include "hud/hud_angles.h"
#include "hud/hud_layout.h"
#include "hud/hud_position.h"
#include "hud/hud_velocity.h"
#include "hud_test_support.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <string>

namespace p2sr::tests {
	namespace {
		// does the value read as expected? prints the two when not.
		bool reads_as( float value, std::size_t decimals, const char* expected ) {
			char text[ 24 ];
			hud::format_readout( hud::readout_steps( value, decimals ), decimals, text, sizeof( text ) );

			if( std::strcmp( text, expected ) == 0 )
				return true;

			std::printf( "  %g at %u: \"%s\", wanted \"%s\"\n", static_cast< double >( value ),
			             static_cast< unsigned >( decimals ), text, expected );

			return false;
		}

		// the readouts' numbers: rounded to the decimal places, a dot
		// whatever the locale, never "-0", an em dash for nothing to show.
		bool test_readout_format( ) {
			const bool numbers = reads_as( 1024.5f, 2, "1024.50" ) && reads_as( -1243.518f, 2, "-1243.52" ) &&
			                     reads_as( 12.5f, 0, "13" ) && reads_as( -97.31f, 1, "-97.3" ) &&
			                     reads_as( 0.1234f, 3, "0.123" ) && reads_as( 3.0f, 12, "3.000000000" );

			// 9 decimals are the float's own: the map's edge, the smallest step
			// from 0.1, and the longest text there is.
			const bool full = reads_as( -1243.518f, 9, "-1243.517944336" ) &&
			                  reads_as( 16383.9990234375f, 9, "16383.999023438" ) &&
			                  reads_as( -16383.9990234375f, 9, "-16383.999023438" ) &&
			                  reads_as( 0.1f, 9, "0.100000001" ) &&
			                  reads_as( std::nextafter( 0.1f, 1.0f ), 9, "0.100000009" ) &&
			                  reads_as( -0.0f, 9, "0.000000000" ) && reads_as( -1e30f, 9, "-1000000.000000000" );
			const bool zero = reads_as( -0.004f, 2, "0.00" ) && reads_as( -0.4f, 0, "0" ) &&
			                  reads_as( -0.006f, 2, "-0.01" ) && reads_as( 0.0f, 0, "0" );
			const bool missing = reads_as( std::nanf( "" ), 2, "\xE2\x80\x94" ) &&
			                     hud::readout_steps( std::numeric_limits< float >::infinity( ), 1 ) == hud::no_reading;

			// an axis formats only when it reads differently at its decimals.
			hud::readout_axis_t axis{ };
			const bool          first = hud::read_axis( axis, 1.234f, true, 2, false ) &&
			                   std::strcmp( axis.m_text, "1.23" ) == 0;
			const bool same = !hud::read_axis( axis, 1.2349f, true, 2, false ) &&
			                  hud::read_axis( axis, 1.2349f, true, 2, true );
			const bool moved = hud::read_axis( axis, 1.236f, true, 2, false ) &&
			                   std::strcmp( axis.m_text, "1.24" ) == 0;
			const bool gone = hud::read_axis( axis, 1.236f, false, 2, false ) &&
			                  std::strcmp( axis.m_text, "\xE2\x80\x94" ) == 0;

			if( !( numbers && full && zero && missing && first && same && moved && gone ) )
				std::printf( "numbers=%d full=%d zero=%d missing=%d first=%d same=%d moved=%d gone=%d\n", numbers, full,
				             zero, missing, first, same, moved, gone );

			return numbers && full && zero && missing && first && same && moved && gone;
		}

		// position, angles and velocity are off in every layout by default,
		// each with its axes, decimal places (2), title, labels and layout;
		// the angles' roll starts off.
		bool test_readout_options( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			bool              passed   = true;
			const char*       ids[]{ "position", "angles", "velocity" };
			const char*       axes[][ 3 ]{ { "x", "y", "z" }, { "pitch", "yaw", "roll" }, { "x", "y", "z" } };

			for( std::size_t readout = 0; readout < 3; ++readout ) {
				const std::size_t index = rig.find( ids[ readout ] );
				if( index >= registry.count( ) )
					return false;

				for( std::size_t layout = 0; layout < hud::layout_count; ++layout )
					passed = passed && !registry.placement( index, static_cast< hud::layout_id_t >( layout ) ).m_visible;

				const hud::option_table_t  table  = registry.options( index );
				const hud::option_values_t values = registry.values( index );

				for( std::size_t axis = 0; axis < 3; ++axis ) {
					const std::size_t option = table.find( axes[ readout ][ axis ] );
					passed                   = passed && option == hud::common_option_count + axis &&
					         values[ option ] == ( readout == 1 && axis == 2 ? 0 : 1 );
				}

				// the position alone has a point, its origin by default.
				const std::size_t point = table.find( "point" );

				passed = passed && values[ table.find( "decimals" ) ] == 2 && values[ table.find( "title" ) ] == 1 &&
				         values[ table.find( "labels" ) ] == 1 && values[ table.find( "layout" ) ] == 0 &&
				         ( readout == 0
				               ? point < table.count( ) && table.at( point )->m_type == hud::option_type_t::choice &&
				                     values[ point ] == 0 && table.count( ) == hud::common_option_count + 8
				               : point >= table.count( ) && table.count( ) == hud::common_option_count + 7 );
			}

			// a decimals choice is saved by its id.
			const std::size_t position = rig.find( "position" );
			const std::size_t decimals = registry.options( position ).find( "decimals" );
			const bool        saved =
			    registry.set_value( position, decimals, 0 ) && !registry.set_value( position, decimals, 10 ) &&
			    std::strstr( stored_text( rig.m_hud.registry( ), "cm", "position" ).c_str( ), "decimals=0" ) != nullptr;

			// what the layouts' file holds reads back: a new 9, and the 3 that was
			// the most before.
			bool filed = true;

			for( const std::int32_t places : { 9, 3 } ) {
				const hud::option_table_t table  = registry.options( position );
				hud::option_values_t      stored = hud::default_values( table );
				hud::option_values_t      read   = stored;
				hud::placement_t          place  = registry.placement( position, hud::layout_id_t::practice );
				stored[ decimals ]               = places;
				hud::read_fields( hud::element_fields( place, place, table, stored ), table, place, read );
				filed = filed && read == stored;
			}

			if( !( passed && saved && filed ) )
				std::printf( "ok=%d saved=%d filed=%d\n", passed, saved, filed );

			return passed && saved && filed;
		}

		// a readout formats nothing while its element or the axis is hidden,
		// and only an axis whose value reads differently at its decimal
		// places while it shows; new decimal places format it again.
		bool test_readout_cost( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const auto&       place    = rig.get< hud::PositionElement >( );
			const auto&       angles   = rig.get< hud::AnglesElement >( );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_player.m_known    = true;
			rig.m_state.m_player.m_position = { 100.0f, -200.5f, 64.03125f };
			rig.settle( );

			// hidden: the position moves, nothing is formatted or pushed.
			std::uint64_t before                = rig.pushes( );
			rig.m_state.m_player.m_position.m_x = 150.0f;
			rig.m_state.m_player.m_angles       = { 10.0f, 20.0f, 0.0f };
			rig.frame( );
			const bool hidden = rig.pushes( ) == before && place.text( 0 )[ 0 ] == '\0' &&
			                    angles.text( 1 )[ 0 ] == '\0';

			// shown: each axis formatted once.
			const std::size_t position = rig.find( "position" );
			const bool        shown    = registry.set_visible( position, true );
			rig.frame( );
			const bool formatted = shown && std::strcmp( place.text( 0 ), "150.00" ) == 0 &&
			                       std::strcmp( place.text( 1 ), "-200.50" ) == 0 &&
			                       std::strcmp( place.text( 2 ), "64.03" ) == 0 &&
			                       angles.text( 0 )[ 0 ] == '\0';

			// a move under a hundredth formats nothing; a move past one, that axis only.
			before                              = rig.pushes( );
			rig.m_state.m_player.m_position.m_x = 150.004f;
			rig.frame( );
			const bool still                    = rig.pushes( ) == before;
			rig.m_state.m_player.m_position.m_y = -200.52f;
			rig.frame( );
			const bool one = rig.pushes( ) == before + 1 && std::strcmp( place.text( 1 ), "-200.52" ) == 0;

			// an axis switched off formats nothing; whole units read the rest again.
			const hud::option_table_t table = registry.options( position );
			const bool                off   = registry.set_value( position, table.find( "z" ), 0 ) &&
			                 registry.set_value( position, table.find( "decimals" ), 0 );
			before                              = rig.pushes( );
			rig.m_state.m_player.m_position.m_z = 900.0f;
			rig.frame( );

			// (the two options, and both axes with their widths, at once: the decimals changed)
			const bool whole = off && std::strcmp( place.text( 0 ), "150" ) == 0 &&
			                   std::strcmp( place.text( 1 ), "-201" ) == 0 &&
			                   std::strcmp( place.text( 2 ), "64.03" ) == 0 && rig.pushes( ) == before + 6;
			before = rig.pushes( );
			rig.frame( );
			const bool quiet = rig.pushes( ) == before;

			if( !( hidden && formatted && still && one && whole && quiet ) )
				std::printf( "hidden=%d formatted=%d (%s %s %s) still=%d one=%d whole=%d quiet=%d\n", hidden, formatted,
				             place.text( 0 ), place.text( 1 ), place.text( 2 ), still, one,
				             whole, quiet );

			return hidden && formatted && still && one && whole && quiet;
		}

		// the position shows the origin and reads no view offset; pointed at the eye it adds the offset, an
		// em dash where the eye isn't known. the choice is saved by its id.
		bool test_readout_eye( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			auto&             place    = rig.get< hud::PositionElement >( );
			FakeGame&         game     = rig.m_test_client.game( );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_player.m_known    = true;
			rig.m_state.m_player.m_position = { 100.0f, -200.5f, 0.03125f };

			constexpr vector_t eyes{ 0.0f, 0.0f, 64.0f };
			game.m_eye_offset = eyes;

			const std::size_t position = rig.find( "position" );
			const bool        shown    = registry.set_visible( position, true );
			rig.settle( );
			const bool origin = shown && std::strcmp( place.text( 2 ), "0.03" ) == 0 &&
			                    game.m_eye_reads == 0;

			// the eye: read each frame it shows.
			const std::size_t point = registry.options( position ).find( "point" );
			const bool        set   = registry.set_value( position, point, 1 );
			rig.frame( );
			rig.frame( );
			const bool eye = set && std::strcmp( place.text( 0 ), "100.00" ) == 0 &&
			                 std::strcmp( place.text( 1 ), "-200.50" ) == 0 &&
			                 std::strcmp( place.text( 2 ), "64.03" ) == 0 && game.m_eye_reads == 2;
			const bool saved = std::strstr( stored_text( registry, "cm", "position" ).c_str( ), "point=eye" ) !=
			                   nullptr;

			// ducked: the offset follows; unknown: an em dash.
			game.m_eye_offset->m_z = 28.0f;
			rig.frame( );
			const bool ducked = std::strcmp( place.text( 2 ), "28.03" ) == 0;
			game.m_eye_offset.reset( );
			rig.frame( );
			const bool unknown = std::strcmp( place.text( 2 ), "\xE2\x80\x94" ) == 0;

			// hidden: no reads; back to the origin: none either.
			game.m_eye_offset         = eyes;
			const std::int32_t reads  = game.m_eye_reads;
			const bool         hidden = registry.set_visible( position, false );
			rig.settle( );
			const bool no_hidden = hidden && game.m_eye_reads == reads;
			const bool back      = registry.set_visible( position, true ) && registry.set_value( position, point, 0 );
			rig.settle( );
			const bool feet = back && std::strcmp( place.text( 2 ), "0.03" ) == 0 &&
			                  game.m_eye_reads == reads;

			if( !( origin && eye && saved && ducked && unknown && no_hidden && feet ) )
				std::printf( "origin=%d eye=%d (%s %d) saved=%d ducked=%d unknown=%d no_hidden=%d feet=%d (%s %d)\n",
				             origin, eye, place.text( 2 ), game.m_eye_reads, saved, ducked, unknown,
				             no_hidden, feet, place.text( 2 ), game.m_eye_reads );

			return origin && eye && saved && ducked && unknown && no_hidden && feet;
		}

		// the editor's preview shows a readout that is hidden in the level once the player turns it on there, and an
		// option changed there shows at the next frame.
		bool test_readout_preview( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const auto&       velocity = rig.get< hud::VelocityElement >( );
			const std::size_t index    = rig.find( "velocity" );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_player.m_known    = true;
			rig.m_state.m_player.m_velocity = { 290.25f, -87.0f, 0.0f };
			rig.frame( );
			const bool none = velocity.text( 0 )[ 0 ] == '\0';

			const bool opened = rig.open( ) && rig.m_editor.set_shown( index, true );
			rig.frame( );
			const bool previews = std::strcmp( velocity.text( 0 ), "290.25" ) == 0 &&
			                      std::strcmp( velocity.text( 1 ), "-87.00" ) == 0;

			const bool set = registry.set_value( index, registry.options( index ).find( "decimals" ), 1 );
			rig.frame( );
			const bool changed = set && std::strcmp( velocity.text( 0 ), "290.3" ) == 0;

			if( !( none && opened && previews && changed ) )
				std::printf( "none=%d opened=%d previews=%d (%s) changed=%d\n", none, opened, previews,
				             velocity.text( 0 ), changed );

			return none && opened && previews && changed;
		}

		// in a level, a shown readout follows the mode at the next frame.
		bool readout_run_mode_in_level( ) {
			// the same in a level, where a shown readout reads at the next frame.
			editor_rig_t level;

			if( !level.start( ) )
				return false;

			std::snprintf( level.m_state.m_map, sizeof( level.m_state.m_map ), "sp_a1_intro2" );
			level.m_state.m_player.m_known    = true;
			level.m_state.m_player.m_velocity = { 290.1f, -87.0f, 0.0f };
			hud::HudRegistry& registry        = level.m_hud.registry( );
			const std::size_t shown           = level.find( "velocity" );
			const bool        set             = registry.set_visible( shown, true ) &&
			                 registry.set_value( shown, registry.options( shown ).find( "decimals" ), 9 );
			level.frame( );
			const bool level_run = std::strcmp( level.get< hud::VelocityElement >( ).text( 0 ), "290.10" ) == 0;
			level.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );

			for( int frame = 0; frame < 120 && registry.switching( ); ++frame )
				level.frame( );

			// each layout keeps its own options: the practice one is set to 9 too.
			const bool also = !registry.switching( ) && registry.set_visible( shown, true ) &&
			                  registry.set_value( shown, registry.options( shown ).find( "decimals" ), 9 );
			level.frame( );
			const bool level_practice = std::strcmp( level.get< hud::VelocityElement >( ).text( 0 ), "290.100006104" ) == 0;
			level.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );

			for( int frame = 0; frame < 120 && registry.switching( ); ++frame )
				level.frame( );

			level.frame( );
			const bool level_back = std::strcmp( level.get< hud::VelocityElement >( ).text( 0 ), "290.10" ) == 0;

			const bool level_holds = set && level_run && also && level_practice && level_back;
			if( !level_holds )
				std::printf( "  set=%d level_run=%d also=%d level_practice=%d level_back=%d (%s)\n", set, level_run,
				             also, level_practice, level_back, level.get< hud::VelocityElement >( ).text( 0 ) );

			return level_holds;
		}

		// Run mode shows a readout at most 2 decimal places, as the speedrun
		// rules allow: a layout set to 9 shows 2 in Run mode and 9 in
		// Practice, and switching the mode reads the axes again.
		bool test_readout_run_mode( ) {
			const bool capped = hud::shown_decimals( 9, run_mode_t::run ) == 2 &&
			                    hud::shown_decimals( 9, run_mode_t::practice ) == 9 &&
			                    hud::shown_decimals( 1, run_mode_t::run ) == 1 &&
			                    hud::shown_decimals( 0, run_mode_t::run ) == 0 &&
			                    hud::shown_decimals( 10, run_mode_t::practice ) == hud::max_readout_decimals;

			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_player.m_known    = true;
			rig.m_state.m_player.m_velocity = { 290.1f, -87.0f, 0.0f };
			rig.frame( );

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const auto&       velocity = rig.get< hud::VelocityElement >( );
			const std::size_t index    = rig.find( "velocity" );
			const bool        nine     = rig.open( ) && rig.m_editor.set_shown( index, true ) &&
			                  registry.set_value( index, registry.options( index ).find( "decimals" ), 9 );
			rig.frame( );
			const bool run = std::strcmp( velocity.text( 0 ), "290.10" ) == 0;
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			rig.frame( );
			const bool practice = std::strcmp( velocity.text( 0 ), "290.100006104" ) == 0;
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			rig.frame( );
			const bool back = std::strcmp( velocity.text( 0 ), "290.10" ) == 0;

			const bool level_holds = readout_run_mode_in_level( );

			const bool preview_holds = capped && nine && run && practice && back;
			if( !preview_holds )
				std::printf( "  capped=%d nine=%d run=%d practice=%d back=%d\n", capped, nine, run, practice, back );

			return preview_holds && level_holds;
		}

		constexpr test_t tests[]{
		    { "readout_format", test_readout_format },
		    { "readout_options", test_readout_options },
		    { "readout_cost", test_readout_cost },
		    { "readout_eye", test_readout_eye },
		    { "readout_run_mode", test_readout_run_mode },
		    { "readout_preview", test_readout_preview },
		};
	}

	const add_tests_t add{ tests };
}
