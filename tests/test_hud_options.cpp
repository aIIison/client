#include "tests.h"

#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_hud.h"
#include "hud/hud.h"
#include "hud/hud_layout.h"
#include "hud_test_support.h"
#include "test_support.h"
#include "triggers/triggers.h"
#include "ui.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		// which tables are refused, and the headings over a table's groups.
		bool option_checks_ok( ) {
			using hud::option_t;
			using hud::option_type_t;

			const option_t same_id[]{ sample_options[ 0 ], sample_options[ 0 ] };
			const option_t common_id[]{
			    { "size", "Size", option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr } };
			const option_t bad_default[]{
			    { "count", "Count", option_type_t::number, 3, 0, 8, 2, nullptr, 0, nullptr, nullptr } };
			const option_t no_choices[]{
			    { "style", "Style", option_type_t::choice, 0, 0, 0, 0, nullptr, 0, nullptr, nullptr } };
			const option_t bad_id[]{
			    { "Rows", "Rows", option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr } };
			const bool checks = hud::valid_options( sample_options, 4 ) && hud::valid_options( nullptr, 0 ) &&
			                    !hud::valid_options( same_id, 2 ) && !hud::valid_options( common_id, 1 ) &&
			                    !hud::valid_options( bad_default, 1 ) && !hud::valid_options( no_choices, 1 ) &&
			                    !hud::valid_options( bad_id, 1 ) &&
			                    !hud::valid_options( sample_options, hud::max_element_options + 1 );

			// a group's heading over the option that starts it: 1 to 15 characters.
			option_t grouped[]{ sample_options[ 0 ], sample_options[ 1 ] };
			grouped[ 1 ].m_group = "Numbers";
			const hud::option_table_t grouped_table{ grouped, 2 };
			const bool                headings = hud::valid_options( grouped, 2 ) &&
			                      std::strcmp( hud::row_heading( grouped_table, 0 ), "Look" ) == 0 &&
			                      std::strcmp( hud::row_heading( grouped_table, 1 ), "" ) == 0 &&
			                      std::strcmp( hud::row_heading( grouped_table, 3 ), "Content" ) == 0 &&
			                      std::strcmp( hud::row_heading( grouped_table, 4 ), "Numbers" ) == 0 &&
			                      std::strcmp( hud::row_heading( grouped_table, 5 ), "" ) == 0;

			// one that says how the element looks goes up to the common ones, without a heading of its own.
			grouped[ 1 ].m_group = hud::look_group;
			const bool look      = hud::option_in_row( grouped_table, 3 ) == 4 &&
			                  hud::option_in_row( grouped_table, 4 ) == 3 &&
			                  hud::option_in_row( grouped_table, 5 ) == 5 &&
			                  std::strcmp( hud::row_heading( grouped_table, 3 ), "" ) == 0 &&
			                  std::strcmp( hud::row_heading( grouped_table, 4 ), "Content" ) == 0;

			grouped[ 1 ].m_group     = "A heading too long";
			const bool long_heading  = !hud::valid_options( grouped, 2 );
			grouped[ 1 ].m_group     = "";
			const bool empty_heading = !hud::valid_options( grouped, 2 );

			if( !( checks && headings && look && long_heading && empty_heading ) )
				std::printf( "  checks=%d headings=%d look=%d long_heading=%d empty_heading=%d\n", checks, headings,
				             look, long_heading, empty_heading );

			return checks && headings && look && long_heading && empty_heading;
		}

		// how the editor shows each kind of value.
		bool option_values_shown( ) {
			const hud::option_table_t table{ sample_options, 4 };
			const hud::option_t&      style = sample_options[ 2 ];

			char percent[ 24 ], speed[ 24 ], choice[ 24 ], toggle[ 24 ];
			hud::format_value( *table.at( hud::option_size ), 120, percent, sizeof( percent ) );
			hud::format_value( sample_options[ 3 ], 500, speed, sizeof( speed ) );
			hud::format_value( style, 1, choice, sizeof( choice ) );
			hud::format_value( sample_options[ 0 ], 0, toggle, sizeof( toggle ) );
			const bool shown = std::strcmp( percent, "120%" ) == 0 && std::strcmp( speed, "500 u/s" ) == 0 &&
			                   std::strcmp( choice, "Long" ) == 0 && std::strcmp( toggle, "Off" ) == 0;

			if( !shown )
				std::printf( "  shown %s %s %s %s\n", percent, speed, choice, toggle );

			return shown;
		}

		// the table: its checks, defaults (the common options first), steps
		// within their ranges and how the editor shows each value.
		bool test_option_table( ) {
			using hud::option_t;
			using hud::option_type_t;
			const hud::option_table_t table{ sample_options, 4 };

			const hud::option_values_t values   = hud::default_values( table );
			const bool                 defaults = table.count( ) == 7 && values[ hud::option_size ] == 100 &&
			                      values[ hud::option_opacity ] == 100 && values[ hud::option_background ] == 1 &&
			                      values[ 3 ] == 1 && values[ 4 ] == 4 && values[ 5 ] == 0 && values[ 6 ] == 500 &&
			                      table.find( "count" ) == 4 && table.find( "size" ) == hud::option_size &&
			                      table.find( "none" ) == table.count( ) && !table.at( 7 );

			const option_t& count = sample_options[ 1 ];
			const option_t& style = sample_options[ 2 ];
			std::int32_t    typed{ };
			const bool      number = hud::parse_number( count, "5.9 lines", typed ) && typed == 6 &&
			                    hud::parse_number( count, "99", typed ) && typed == 8 &&
			                    !hud::parse_number( count, "", typed ) && typed == 8 &&
			                    hud::step_value( count, 2, 10 ) == 8 && hud::step_value( count, 2, 0.1 ) == 4;
			const bool steps = number && hud::step_value( count, 4, 1 ) == 6 && hud::step_value( count, 8, 1 ) == 8 &&
			                   hud::step_value( count, 0, -1 ) == 0 && hud::step_value( style, 0, 1 ) == 1 &&
			                   hud::step_value( style, 1, 1 ) == 1 &&
			                   hud::step_value( sample_options[ 0 ], 1, 1 ) == 0 && hud::valid_value( count, 6 ) &&
			                   !hud::valid_value( count, 5 ) && !hud::valid_value( count, 10 ) &&
			                   !hud::valid_value( style, 2 );

			// the size goes by tens, Alt a whole percent; a wide range
			// (the speed meter's, 100 to 2000 by 50) steps by its value's size.
			const option_t& size = *table.at( hud::option_size );
			const option_t  meter{ "meter", "Meter", option_type_t::number, 500, 100, 2000, 50, nullptr, 0,
                                  "u/s", nullptr };
			const bool      sized = hud::step_value( size, 105, 1 ) == 110 && hud::step_value( size, 105, 0.1 ) == 106 &&
			                   hud::step_value( size, 100, -1 ) == 90 && hud::step_value( meter, 100, 1 ) == 200 &&
			                   hud::step_value( meter, 100, -1 ) == 100 && hud::step_value( meter, 150, -1 ) == 100;

			const bool common = hud::scale_of( values ) == 1.0f && hud::opacity_of( values ) == 1.0f &&
			                    hud::panel_of( values );

			const bool checks = option_checks_ok( );
			const bool shown  = option_values_shown( );
			if( !( checks && defaults && steps && sized && shown && common ) )
				std::printf( "  checks=%d defaults=%d steps=%d sized=%d shown=%d common=%d\n", checks, defaults, steps,
				             sized, shown, common );

			return checks && defaults && steps && sized && shown && common;
		}

		// a layout's setting is the placement and the options off their defaults. four words read as all
		// defaults; an unknown option or a value it doesn't take is skipped.
		bool test_option_setting( ) {
			const hud::option_table_t table{ sample_options, 4 };
			hud::option_values_t      values = hud::default_values( table );
			values[ hud::option_size ]       = 120;
			values[ table.find( "style" ) ]  = 1;
			values[ table.find( "rows" ) ]   = 0;
			const hud::placement_t placement{ { hud::anchor_t::top_right, -0.025f, 0.044f }, true };
			const std::string      text  = hud::format_setting( placement, table, values );
			const bool             saved = text == "1 top_right -0.025 0.044 size=120 rows=0 style=long" &&
			                   hud::format_setting( placement, table, hud::default_values( table ) ) ==
			                       "1 top_right -0.025 0.044";

			hud::placement_t     read_place{ };
			hud::option_values_t read = hud::default_values( table );
			const bool           back = hud::parse_setting( text.c_str( ), table, read_place, read ) && read == values &&
			                  hud::same_placement( read_place, placement );

			hud::option_values_t old  = values;
			const bool           four = hud::parse_setting( "0 center 0.1 -0.2", table, read_place, old ) &&
			                  old == hud::default_values( table ) && !read_place.m_visible;

			hud::option_values_t skipped = hud::default_values( table );
			const bool           loose =
			    hud::parse_setting( "1 top_left 0 0 size=250 count=3 nothing=1 style=wide opacity=50 rows=x speed=900",
			                        table, read_place, skipped ) &&
			    skipped[ hud::option_size ] == 100 && skipped[ table.find( "count" ) ] == 4 &&
			    skipped[ table.find( "style" ) ] == 0 && skipped[ hud::option_opacity ] == 50 &&
			    skipped[ table.find( "rows" ) ] == 1 && skipped[ table.find( "speed" ) ] == 900;

			hud::option_values_t untouched = values;
			const bool           refused   = !hud::parse_setting( "1 nowhere 0 0 size=50", table, read_place, untouched ) &&
			                     untouched == values;

			if( !( saved && back && four && loose && refused ) )
				std::printf( "saved=%d (%s) back=%d four=%d loose=%d refused=%d\n", saved, text.c_str( ), back, four,
				             loose, refused );

			return saved && back && four && loose && refused;
		}

		// what the HUD works out from its options: the decimal places cut a
		// formatted time or delta, the splits shown keep the next one and the
		// one after it in view, and the meter fills at the option's speed.
		bool test_option_values( ) {
			char time[ 16 ] = "1:02.37", delta[ 16 ] = "-0.04", plain[ 16 ] = "12", none[ 16 ] = "9.4";
			hud::trim_decimals( time, 1 );
			hud::trim_decimals( delta, 1 );
			hud::trim_decimals( plain, 1 );
			hud::trim_decimals( none, 2 );
			const bool trimmed = std::strcmp( time, "1:02.3" ) == 0 && std::strcmp( delta, "-0.0" ) == 0 &&
			                     std::strcmp( plain, "12" ) == 0 && std::strcmp( none, "9.4" ) == 0;

			const bool window = hud::split_window( 3, 1, 5 ) == 0 && hud::split_window( 10, 0, 3 ) == 0 &&
			                    hud::split_window( 10, 5, 3 ) == 4 && hud::split_window( 10, 9, 3 ) == 7 &&
			                    hud::split_window( 10, 10, 3 ) == 7 && hud::split_window( 10, 10, 0 ) == 10;

			const bool fill = hud::meter_fill( 250.0, 500.0f ) == 50 && hud::meter_fill( 250.0, 1000.0f ) == 25 &&
			                  hud::meter_fill( 900.0, 500.0f ) == 100;

			return trimmed && window && fill;
		}

		// each layout keeps its own options, read back by a
		// later install; Reset puts the defaults back; a mod's element (no
		// m_apply) takes the common options, and no others.
		bool test_option_layouts( ) {
			using hud::layout_id_t;
			TempFolder folder{ "hud_options" };
			Ui         ui;
			bool       saved{ }, back{ }, reset{ }, refused{ };
			{
				hud::HudRegistry registry;
				registry.install( ui, nullptr, folder.path( ) );
				hud::hud_element_t element{ "chip", "x.rml", "Chip", 0.1f, 0.1f, true };
				element.m_options      = sample_options;
				element.m_option_count = 4;
				element.m_apply        = []( void*, const char*, const hud::option_values_t& ) {};
				const bool added       = registry.add( element ) &&
				                   registry.add( { "mod_chip", "/mods/m/chip.rml", "Mod chip", 0.2f, 0.2f, true } );
				const std::size_t count = registry.options( 0 ).find( "count" );
				registry.select( layout_id_t::practice, 0.0, false );
				saved = added && registry.set_value( 0, count, 8 ) &&
				        registry.set_value( 0, hud::option_opacity, 60 ) && !registry.set_value( 0, count, 7 ) &&
				        stored_text( registry, "practice", "chip" ) == "1 top_left 0.1 0.1 opacity=60 count=8" &&
				        registry.values( 0, layout_id_t::challenge_mode ) ==
				            hud::default_values( registry.options( 0 ) ) &&
				        stored_text( registry, "cm", "chip" ) == "1 top_left 0.1 0.1";
				refused = registry.set_value( 1, hud::option_size, 120 ) &&
				          registry.applied( 1 )[ hud::option_size ] == 120 &&
				          !registry.set_value( 1, hud::common_option_count, 1 ) &&
				          registry.options( 1 ).count( ) == hud::common_option_count;
			}

			{
				hud::HudRegistry registry;
				registry.install( ui, nullptr, folder.path( ) );
				hud::hud_element_t element{ "chip", "x.rml", "Chip", 0.1f, 0.1f, true };
				element.m_options      = sample_options;
				element.m_option_count = 4;
				element.m_apply        = []( void*, const char*, const hud::option_values_t& ) {};
				registry.add( element );
				const hud::option_values_t practice = registry.values( 0, layout_id_t::practice );

				back = practice[ registry.options( 0 ).find( "count" ) ] == 8 && practice[ hud::option_opacity ] == 60;

				registry.select( layout_id_t::practice, 0.0, false );
				registry.reset( 0 );
				reset = registry.values( 0 ) == hud::default_values( registry.options( 0 ) );
			}

			if( !( saved && back && reset && refused ) )
				std::printf( "saved=%d back=%d reset=%d refused=%d\n", saved, back, reset, refused );

			return saved && back && reset && refused;
		}

		// an option change reaches only its element (the timer's also its view), the same value again pushes
		// nothing, and later frames push no more than before.
		bool test_option_isolation( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry&          registry = rig.m_hud.registry( );
			const std::size_t          timer    = rig.find( "timer" );
			const std::size_t          chip     = rig.find( "hud_value_chip" );
			const hud::option_values_t speed    = *rig.m_hud.view( "speed" );
			const hud::option_values_t status   = *rig.m_hud.view( "status" );
			const hud::option_values_t styles[]{ registry.applied( rig.find( "speed" ) ),
			                                     registry.applied( rig.find( "status" ) ), registry.applied( chip ) };
			const std::size_t          splits = registry.options( timer ).find( "splits" );

			// frames with nothing changing push nothing, before and after.
			rig.frame( );
			const std::uint64_t idle = rig.m_hud.pushes( );
			rig.frame( );
			const bool quiet = rig.m_hud.pushes( ) == idle;

			const std::uint64_t before  = rig.m_hud.pushes( );
			const bool          changed = registry.set_value( timer, hud::option_size, 130 ) &&
			                     registry.set_value( timer, splits, 2 );
			const std::uint64_t pushed     = rig.m_hud.pushes( ) - before;
			const bool          timer_view = registry.applied( timer )[ hud::option_size ] == 130 &&
			                        ( *rig.m_hud.view( "timer" ) )[ splits ] == 2;
			const bool others = speed == *rig.m_hud.view( "speed" ) && status == *rig.m_hud.view( "status" ) &&
			                    styles[ 0 ] == registry.applied( rig.find( "speed" ) ) &&
			                    styles[ 1 ] == registry.applied( rig.find( "status" ) ) &&
			                    styles[ 2 ] == registry.applied( chip );

			const std::uint64_t again = rig.m_hud.pushes( );
			registry.set_value( timer, hud::option_size, 130 );
			const bool same = rig.m_hud.pushes( ) == again;

			rig.frame( );
			const std::uint64_t later = rig.m_hud.pushes( );
			rig.frame( );
			const bool still = rig.m_hud.pushes( ) == later;

			if( !( quiet && changed && pushed > 0 && timer_view && others && same && still ) )
				std::printf( "quiet=%d changed=%d pushed=%u view=%d others=%d same=%d still=%d\n", quiet, changed,
				             static_cast< unsigned >( pushed ), timer_view, others, same, still );

			return quiet && changed && pushed > 0 && timer_view && others && same && still;
		}

		// Settings' HUD scale, in percent, reaches the registry, and the elements keep their own size.
		bool test_hud_scale( ) {
			editor_rig_t rig;
			if( !rig.start( ) )
				return false;

			const hud::HudRegistry& registry = rig.m_hud.registry( );
			const setting_id_t      scale    = rig.m_config.find( "hud_scale" );
			const bool              whole    = near( registry.scale( ), 1.0f );

			rig.m_config.set_integer( scale, 150 );
			const bool larger = near( registry.scale( ), 1.5f ) && near( hud::scale_of( registry.values( 0 ) ), 1.0f );

			return whole && larger;
		}

		// size, opacity and background reach every element through the UI, the fullgame timer's and a mod's
		// too, each only its own.
		bool test_option_any_element( ) {
			Events             events;
			Config             config;
			Ui                 ui;
			hud::Hud           hud;
			fullgame::Timer    timer;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;
			fullgame::FullgameHud fullgame_hud;

			if( !hud.install( sources ) || !timer.install( { &events, nullptr, &config, nullptr } ) ||
			    !fullgame_hud.install( ui, events, hud.registry( ), timer ) )
				return false;

			hud::HudRegistry&          registry     = hud.registry( );
			const bool                 added        = registry.add( { "mod_chip", "/mods/m/chip.rml", "Mod chip", 0.2f, 0.2f, true } );
			const std::size_t          fullgame     = element_index( registry, fullgame::FullgameHud::element_id );
			const std::size_t          chip         = element_index( registry, "mod_chip" );
			const hud::option_values_t timer_before = registry.applied( element_index( registry, "timer" ) );
			const hud::option_values_t defaults     = hud::default_values( { } );
			const bool                 start        = added && fullgame < registry.count( ) && chip < registry.count( ) &&
			                   registry.applied( fullgame ) == hud::default_values( registry.options( fullgame ) ) &&
			                   registry.applied( chip ) == defaults;

			const bool set = registry.set_value( fullgame, hud::option_size, 150 ) &&
			                 registry.set_value( fullgame, hud::option_background, 0 ) &&
			                 registry.set_value( chip, hud::option_opacity, 40 ) &&
			                 registry.set_value( chip, hud::option_size, 80 );
			const hud::option_values_t full_shown     = registry.applied( fullgame );
			const hud::option_values_t chip_shown     = registry.applied( chip );
			const bool                 fullgame_style = hud::scale_of( full_shown ) == 1.5f && hud::opacity_of( full_shown ) == 1.0f &&
			                            !hud::panel_of( full_shown );
			const bool chip_style = near( hud::scale_of( chip_shown ), 0.8f ) &&
			                        near( hud::opacity_of( chip_shown ), 0.4f ) && hud::panel_of( chip_shown );
			const bool alone = registry.applied( element_index( registry, "timer" ) ) == timer_before;

			// what the registry hands the UI, the UI takes for these ids.
			const bool taken = ui.set_hud_element_style( fullgame::FullgameHud::element_id, hud::scale_of( full_shown ),
			                                             hud::opacity_of( full_shown ), false ) &&
			                   ui.set_hud_element_style( "mod_chip", hud::scale_of( chip_shown ),
			                                             hud::opacity_of( chip_shown ), true );

			fullgame_hud.remove( );
			timer.remove( );
			hud.remove( );

			if( !( start && set && fullgame_style && chip_style && alone && taken ) )
				std::printf( "start=%d set=%d fullgame=%d chip=%d alone=%d taken=%d\n", start, set, fullgame_style,
				             chip_style, alone, taken );

			return start && set && fullgame_style && chip_style && alone && taken;
		}

		constexpr test_t tests[]{
		    { "option_table", test_option_table },
		    { "option_setting", test_option_setting },
		    { "option_values", test_option_values },
		    { "option_layouts", test_option_layouts },
		    { "option_isolation", test_option_isolation },
		    { "option_any_element", test_option_any_element },
		    { "hud_scale", test_hud_scale },
		};
	}

	test_table_t hud_options_tests( ) noexcept {
		return make_table( tests );
	}
}
