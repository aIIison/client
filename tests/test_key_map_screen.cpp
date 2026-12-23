#include "game_options/key_map_screen.h"
#include "game_options_test_support.h"
#include "screen_input.h"
#include "settings/keyboard.h"
#include "settings/settings_keys.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// the key map's screen: its way with the keyboard alone, what the mouse drops, and waiting for a key.
namespace p2sr::tests {
	namespace {
		using game_options::KeyMapScreen;
		using game_options::map_place_t;

		namespace map_control = game_options::map_control;

		std::int32_t key( const char* name ) {
			return settings::key_named( name );
		}

		// the map over a made-up game with two keys, as the page keeps it.
		struct map_page_t {
			fake_game_t                   m_game;
			custom_actions::CustomActions m_actions;
			GameOptionsModel              m_model;
			Ui                            m_ui;
			KeyMapScreen                  m_map{ m_model };
			std::uint32_t                 m_edited{ };  // the action its editor opened for
			bool                          m_passed{ true };

			map_page_t( ) {
				m_game.m_binds = { { key( "f" ), "+use" }, { key( "SPACE" ), "+jump" } };

				sources_t sources = m_game.sources( );
				sources.m_actions = &m_actions;
				m_model.set_sources( sources );
				m_model.refresh( );

				KeyMapScreen::page_t page{ };
				page.m_context     = this;
				page.m_changed     = []( void* context ) { static_cast< map_page_t* >( context )->m_map.publish( ); };
				page.m_show_list   = []( void* ) {};
				page.m_steps       = []( void*, std::uint32_t ) { return std::string{ }; };
				page.m_edit_action = []( void* context, std::uint32_t action ) {
					static_cast< map_page_t* >( context )->m_edited = action;
				};

				expect( m_map.install( m_ui, page ), "installed" );
				m_map.opened( );
				m_map.publish( );
			}

			void expect( bool passed, const char* what ) {
				if( !passed )
					std::printf( "\n  %s\n", what );

				m_passed = m_passed && passed;
			}

			void press( std::int32_t pressed, int times = 1 ) {
				for( int press = 0; press < times; ++press )
					m_map.key( pressed, false, false );
			}

			std::string bound( const char* name ) {
				return m_game.m_binds[ key( name ) ];
			}

			// what the picture says on the chosen key.
			std::string chosen_job( ) const {
				return m_map.keys( )[ m_map.chosen( ) ].m_job;
			}
		};

		// an action for a place, picked, changed and cleared without the mouse.
		bool test_keyboard_alone( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			// a key goes to itself, Tab to challenge mode.
			page.press( ui_key::f );
			page.press( ui_key::tab, 3 );
			page.expect( map.chosen_code( ) == key( "f" ), "F chosen" );
			page.expect( map.place( ) == map_place_t::challenge_mode, "in challenge mode" );

			// Enter asks what it does, from what it does now: Use, with Zoom under it.
			page.press( ui_key::enter );
			page.press( ui_key::down );
			page.press( ui_key::enter );
			page.expect( page.chosen_job( ) == "Zoom", "zooms in challenge mode" );
			page.expect( page.bound( "f" ) == "+use", "the bind stays" );

			// the job that is open is the place's own, the second of the key.
			page.expect( map.job_count( ) == 2 && map.jobs( )[ 1 ].m_open, "its job is open" );

			// Delete takes it off, Undo puts it back.
			page.press( ui_key::del );
			page.expect( page.chosen_job( ) == "Use", "cleared" );
			page.expect( page.m_model.undo( ), "undone" );
			map.publish( );
			page.expect( page.chosen_job( ) == "Zoom", "back" );

			// everywhere the key does what it did.
			page.press( ui_key::tab, 3 );
			page.expect( map.place( ) == map_place_t::everywhere && page.chosen_job( ) == "Use", "Use everywhere" );

			return page.m_passed;
		}

		// the job that is changed stays open, and the map stays where it shows.
		bool test_job_controls( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			const std::int32_t job    = map_control::job_stride;
			const std::int32_t toggle = map_control::mode +
			                            static_cast< std::int32_t >( custom_actions::mode_t::toggle );
			const std::int32_t coop_chip = map_control::place + 1;

			// Use only in coop: an action of its own from here on, and the bind is gone.
			map.select_key( key( "f" ) );
			map.act( job + map_control::open );
			map.act( job + coop_chip );
			page.expect( page.bound( "f" ).empty( ), "no bind left" );
			page.expect( map.job_count( ) == 1 && map.jobs( )[ 0 ].m_open, "still open" );
			page.expect( std::strcmp( map.jobs( )[ 0 ].m_place, "Coop" ) == 0, "only in coop" );

			// a toggle there.
			map.act( job + toggle );
			page.expect( map.jobs( )[ 0 ].m_open && map.jobs( )[ 0 ].m_mode == 1, "a toggle" );

			// off its place it is a bind again, and the map goes to Everywhere to show it.
			map.act( job + toggle + 1 );
			map.set_place( static_cast< std::int32_t >( map_place_t::coop ) );
			map.act( job + coop_chip );
			page.expect( map.place( ) == map_place_t::everywhere, "shows Everywhere" );
			page.expect( page.bound( "f" ) == "+use", "bound again" );

			// letters find a map, and Enter takes the first.
			map.act( job + map_control::maps );
			page.press( ui_key::g );
			page.press( ui_key::o );
			page.press( ui_key::o );
			page.press( ui_key::enter );
			page.expect( page.m_actions.actions( )[ 0 ].m_place.m_maps.size( ) == 1, "only on one map" );

			// step by step it is as it was.
			while( page.m_model.undo( ) )
				map.publish( );

			page.expect( page.bound( "f" ) == "+use" && page.m_actions.actions( ).empty( ), "all undone" );

			return page.m_passed;
		}

		std::size_t index_of( const KeyMapScreen& map, const char* name ) {
			std::size_t index = 0;
			while( std::strcmp( map.keys( )[ index ].m_label, name ) != 0 )
				++index;

			return index;
		}

		// a key dragged onto another swaps them; so does Move to another key, which waits for one.
		bool test_swaps( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			map.drag_key( index_of( map, "F" ) );
			map.drop( index_of( map, "Space" ) );
			page.expect( page.bound( "f" ) == "+jump" && page.bound( "SPACE" ) == "+use", "swapped by the mouse" );
			page.expect( map.chosen_code( ) == key( "SPACE" ), "goes where the key went" );

			// it waits, and Esc changes nothing.
			map.act( map_control::move );
			page.expect( map.waiting( ), "waits" );
			map.captured( settings::key_escape );
			page.expect( !map.waiting( ) && page.bound( "SPACE" ) == "+use", "cancelled" );

			map.act( map_control::move );
			map.captured( key( "g" ) );
			page.expect( page.bound( "g" ) == "+use" && page.bound( "SPACE" ).empty( ), "moved" );
			page.expect( map.chosen_code( ) == key( "g" ), "goes along" );

			return page.m_passed;
		}

		// an action clicked with no key asking waits for one; a new one gets the key that asked, and its editor.
		bool test_actions( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			map.click_action( 0 );
			page.expect( map.waiting( ), "waits for a key" );
			map.captured( key( "i" ) );
			page.expect( page.bound( "i" ) == "+forward", "the first action, on I" );

			// Enter, then the new action: past the last of the list.
			map.select_key( key( "k" ) );
			page.press( ui_key::enter );
			map.click_action( game_options::KeyMap{ page.m_model }
			                      .actions( map_place_t::everywhere, game_options::map_filter_t::all )
			                      .size( ) );

			const std::uint32_t action = page.m_actions.actions( ).empty( ) ? 0 : page.m_actions.actions( )[ 0 ].m_id;
			page.expect( action != 0 && page.m_edited == action, "its editor opened" );
			page.expect( page.bound( "k" ) == custom_actions::action_bind( action ), "on the key" );

			return page.m_passed;
		}

		// the arrows reach the panel, the filters and the list, and Esc comes back to the picture first.
		bool test_arrows( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			// down past the last row, on the first job.
			map.select_key( key( "SPACE" ) );
			page.press( ui_key::down );
			page.expect( map.control( ) == map_control::job_stride, "on the job" );

			page.expect( map.escape( ), "Esc comes back" );
			page.expect( map.control( ) == map_control::none && !map.escape( ), "and then leaves the page" );

			return page.m_passed;
		}

		// the layout is known after the page was made: its keys have their names when it opens.
		bool test_later_layout( ) {
			map_page_t page;
			page.m_map.select_key( key( "w" ) );

			// a keyboard like a French one, with Z where a US one has W and a key beside the left Shift.
			std::vector< os::layout_key_t > layout( os::typing_place_count );

			for( std::size_t index = 0; index < layout.size( ); ++index ) {
				const std::uint8_t place = os::typing_places[ index ];

				layout[ index ].m_place      = place;
				layout[ index ].m_game_place = place;
				layout[ index ].m_ui_place   = place;
				copy_text( layout[ index ].m_label, place == 0x11 ? "Z" : "<" );
			}

			settings::set_keyboard( layout.data( ), layout.size( ) );

			// the UI keeps a pointer to the list, so that may not move.
			const auto* const before = page.m_map.keys( ).data( );
			page.m_map.opened( );
			page.m_map.publish( );

			page.expect( page.m_map.keys( ).data( ) == before, "the list stays where it is" );
			page.expect( page.m_map.chosen_code( ) == key( "w" ), "the same key is chosen" );
			page.expect( std::string{ page.m_map.keys( )[ page.m_map.chosen( ) ].m_label } == "Z",
			             "with its new name" );

			settings::set_keyboard( nullptr, 0 );

			return page.m_passed;
		}

		constexpr test_t tests[]{
		    { "key map screen by keyboard", test_keyboard_alone },
		    { "key map screen a job's controls", test_job_controls },
		    { "key map screen swaps", test_swaps },
		    { "key map screen actions", test_actions },
		    { "key map screen arrows", test_arrows },
		    { "key map screen later layout", test_later_layout },
		};
	}

	test_table_t key_map_screen_tests( ) noexcept {
		return make_table( tests );
	}
}
