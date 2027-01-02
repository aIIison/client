#include "game_options/key_map_screen.h"
#include "game_options_test_support.h"
#include "key_map_test_support.h"
#include "screen_input.h"
#include "settings/keyboard.h"
#include "settings/settings_keys.h"
#include "tests.h"
#include "text.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// the key map's screen: each way to change a key, by mouse and by keyboard alone, its search, and waiting for a key.
namespace p2sr::tests {
	namespace {
		using game_options::map_place_t;

		namespace map_control = game_options::map_control;

		// where the keyboard's focus is, and the sentence under what the key does.
		std::int32_t KeyMapScreen::* g_control{ };
		char ( KeyMapScreen::*g_help )[ 160 ]{ };

		// the map over a made-up game with two keys, as the page keeps it.
		struct map_page_t {
			TestClient                     m_client;
			FakeGame&                      m_game{ m_client.game( ) };
			custom_actions::CustomActions& m_actions{ m_client.get< custom_actions::CustomActions >( ) };
			GameOptionsModel&              m_model{ m_client.get< GameOptionsScreen >( ).model( ) };
			KeyMapScreen                   m_map{ m_model };
			std::uint32_t                  m_edited{ };  // the action its editor opened for
			named_checks_t                 m_check;

			map_page_t( ) {
				m_game.m_keys         = { { key( "f" ), "+use" }, { key( "SPACE" ), "+jump" } };
				m_game.m_runs_at_once = true;
				m_model.refresh( );

				KeyMapScreen::page_t page{ };
				page.m_context     = this;
				page.m_changed     = []( void* context ) { static_cast< map_page_t* >( context )->m_map.publish( ); };
				page.m_show_list   = []( void* ) {};
				page.m_steps       = []( void*, std::uint32_t ) { return std::string{ }; };
				page.m_edit_action = []( void* context, std::uint32_t action ) {
					static_cast< map_page_t* >( context )->m_edited = action;
				};

				m_check( m_map.install( m_client.ui( ), page ), "installed" );
				m_map.opened( );
				m_map.publish( );
			}

			void press( std::int32_t pressed, int times = 1 ) {
				for( int press = 0; press < times; ++press )
					m_map.key( pressed, false, false );
			}

			std::string bound( const char* name ) {
				return m_game.m_keys[ key( name ) ];
			}

			// an action's place in the list, as it is filtered now.
			std::size_t action( const char* command ) {
				const auto actions = game_options::KeyMap{ m_model }.actions( m_map.place( ),
				                                                              game_options::map_filter_t::all );

				std::size_t index = 0;
				while( actions[ index ].m_command != command )
					++index;

				return index;
			}

			// what the picture says on the chosen key.
			std::string chosen_job( ) const {
				return ( m_map.*g_keys )[ m_map.chosen( ) ].m_job;
			}
		};

		// an action for a place, picked, removed and put back without the mouse.
		bool test_keyboard_alone( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			// a key goes to itself, Tab to challenge mode.
			page.press( ui_key::f );
			page.press( ui_key::tab, 3 );
			page.m_check( map.chosen_code( ) == key( "f" ), "F chosen" );
			page.m_check( map.place( ) == map_place_t::challenge_mode, "in challenge mode" );

			// Enter goes to the list, on what it does now: Use, with Zoom under it.
			page.press( ui_key::enter );
			page.press( ui_key::down );
			page.press( ui_key::enter );
			page.m_check( page.chosen_job( ) == "Zoom", "zooms in challenge mode" );
			page.m_check( page.bound( "f" ) == "+use", "the bind stays" );
			page.m_check( std::string{ page.m_model.undo_text( ) } == "F does Zoom instead of Use in challenge mode",
			              "says what it replaced" );

			// Delete takes it off, Undo puts it back.
			page.press( ui_key::del );
			page.m_check( page.chosen_job( ) == "Use", "cleared" );
			page.m_check( page.m_model.undo( ), "undone" );
			map.publish( );
			page.m_check( page.chosen_job( ) == "Zoom", "back" );

			// everywhere the key does what it did.
			page.press( ui_key::tab, 3 );
			page.m_check( map.place( ) == map_place_t::everywhere && page.chosen_job( ) == "Use", "Use everywhere" );

			return page.m_check.m_passed;
		}

		// the job that is changed stays open, and the map stays where it shows.
		bool test_job_controls( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			const std::int32_t job    = map_control::job_stride;
			const std::int32_t toggle = map_control::mode +
			                            static_cast< std::int32_t >( custom_actions::mode_t::toggle );
			const std::int32_t blue_chip = map_control::place + 2;

			// Use only for Blue: an action of its own from here on, and the bind is gone.
			map.select_key( key( "f" ) );
			map.act( job + map_control::open );
			map.act( job + blue_chip );
			page.m_check( page.bound( "f" ).empty( ), "no bind left" );
			page.m_check( map.*g_job_count == 1 && ( map.*g_jobs )[ 0 ].m_open, "still open" );
			page.m_check( std::strcmp( ( map.*g_jobs )[ 0 ].m_place, "Blue" ) == 0, "only for Blue" );

			// a toggle there.
			map.act( job + toggle );
			page.m_check( ( map.*g_jobs )[ 0 ].m_open && ( map.*g_jobs )[ 0 ].m_mode == 1, "a toggle" );

			// off its place it is a bind again.
			map.act( job + toggle + 1 );
			map.act( job + blue_chip );
			page.m_check( page.bound( "f" ) == "+use", "bound again" );

			// letters find a map, and Enter takes the first.
			map.act( job + map_control::maps );
			page.press( ui_key::g );
			page.press( ui_key::o );
			page.press( ui_key::o );
			page.press( ui_key::enter );
			page.m_check( page.m_actions.actions( )[ 0 ].m_place.m_maps.size( ) == 1, "only on one map" );

			// step by step it is as it was.
			while( page.m_model.undo( ) )
				map.publish( );

			page.m_check( page.bound( "f" ) == "+use" && page.m_actions.actions( ).empty( ), "all undone" );

			return page.m_check.m_passed;
		}

		std::size_t index_of( const KeyMapScreen& map, const char* name ) {
			std::size_t index = 0;
			while( std::strcmp( ( map.*g_keys )[ index ].m_label, name ) != 0 )
				++index;

			return index;
		}

		// a key dragged onto another swaps them; so does Swap with another key, which waits for one.
		bool test_swaps( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			map.drag_key( index_of( map, "F" ) );
			map.drop( index_of( map, "Space" ) );
			page.m_check( page.bound( "f" ) == "+jump" && page.bound( "SPACE" ) == "+use", "swapped by the mouse" );
			page.m_check( map.chosen_code( ) == key( "SPACE" ), "goes where the key went" );

			// it waits, and Esc changes nothing.
			map.act( map_control::swap );
			page.m_check( map.waiting( ), "waits" );
			map.captured( sdk::KEY_ESCAPE );
			page.m_check( !map.waiting( ) && page.bound( "SPACE" ) == "+use", "cancelled" );

			map.act( map_control::swap );
			map.captured( key( "g" ) );
			page.m_check( page.bound( "g" ) == "+use" && page.bound( "SPACE" ).empty( ), "moved" );
			page.m_check( map.chosen_code( ) == key( "g" ), "goes along" );

			return page.m_check.m_passed;
		}

		// with a key chosen, a click on an action puts it there at once, instead of what it did.
		bool test_key_first( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			map.click_key( index_of( map, "F" ) );
			map.click_action( page.action( "+duck" ) );
			page.m_check( page.bound( "f" ) == "+duck" && page.chosen_job( ) == "Duck", "ducks instead" );
			page.m_check( ( map.*g_keys )[ map.chosen( ) ].m_flash != 0, "lights up" );

			// beside it with Add another, once.
			map.act( map_control::add );
			map.click_action( page.action( "+use" ) );
			page.m_check( page.bound( "f" ) == "+duck; +use", "both" );
			map.click_action( page.action( "+jump" ) );
			page.m_check( page.bound( "f" ) == "+jump", "instead again" );
			page.m_check( page.bound( "SPACE" ) == "+jump", "its other key keeps it" );

			// the x of its job.
			map.act( map_control::job_stride + map_control::remove );
			page.m_check( page.bound( "f" ).empty( ) && map.*g_job_count == 0, "removed" );

			// step by step it is as it was.
			while( page.m_model.undo( ) )
				map.publish( );
			page.m_check( page.bound( "f" ) == "+use", "all undone" );

			return page.m_check.m_passed;
		}

		// under a place, the x of what the key does everywhere only holds it back there.
		bool test_held_back( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			map.select_key( key( "f" ) );
			map.set_place( static_cast< std::int32_t >( map_place_t::challenge_mode ) );
			map.act( map_control::job_stride + map_control::remove );
			page.m_check( page.chosen_job( ) == "Nothing", "nothing in challenge mode" );
			page.m_check( page.bound( "f" ) == "+use", "the bind stays" );

			// its usual action there again is no job of its own.
			map.click_action( page.action( "+use" ) );
			page.m_check( page.chosen_job( ) == "Use" && page.m_actions.actions( ).empty( ), "the usual one again" );

			return page.m_check.m_passed;
		}

		// without a key chosen an action asks for one, and so does its key box with one: a press, or a click on the
		// picture.
		bool test_action_first( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			map.click_action( page.action( "+forward" ) );
			page.m_check( map.waiting( ), "waits for a key" );
			map.captured( key( "i" ) );
			page.m_check( page.bound( "i" ) == "+forward" && map.chosen_code( ) == key( "i" ), "on I" );

			map.ask_key( page.action( "+duck" ) );
			page.m_check( map.waiting( ) && page.bound( "i" ) == "+forward", "waits with I chosen" );
			map.click_key( index_of( map, "K" ) );
			page.m_check( !map.waiting( ) && page.bound( "k" ) == "+duck", "on K" );
			page.m_check( page.bound( "i" ) == "+forward", "I stays" );

			return page.m_check.m_passed;
		}

		// an action's sentence shows while the keyboard is on it, and while it waits for a key.
		bool test_action_sentence( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			page.m_game.m_keys[ key( "r" ) ] = "p2sr_restart";
			page.m_model.refresh( );

			const auto says_restart = [ &map ]( ) { return std::strstr( map.*g_help, "Restarts the level" ) != nullptr; };

			// in the list, on what the key does.
			map.select_key( key( "r" ) );
			page.m_check( !says_restart( ), "on the picture, what to do next" );
			page.press( ui_key::enter );
			page.m_check( says_restart( ), "in the list, what Restart does" );

			// the line under it is another action.
			page.press( ui_key::down );
			page.m_check( !says_restart( ), "one line down, not any more" );
			map.escape( );

			// its key box asks for a key.
			map.ask_key( page.action( "p2sr_restart" ) );
			page.m_check( says_restart( ), "waiting for a key, what it is for" );
			map.stop_waiting( );
			page.m_check( !says_restart( ), "what to do next again" );

			return page.m_check.m_passed;
		}

		// a new action gets the chosen key, and its editor opens.
		bool test_new_action( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			// past the last of the list.
			map.select_key( key( "k" ) );
			map.click_action( game_options::KeyMap{ page.m_model }
			                      .actions( map_place_t::everywhere, game_options::map_filter_t::all )
			                      .size( ) );

			const std::uint32_t action = page.m_actions.actions( ).empty( ) ? 0 : page.m_actions.actions( )[ 0 ].m_id;
			page.m_check( action != 0 && page.m_edited == action, "its editor opened" );
			page.m_check( page.bound( "k" ) == custom_actions::action_bind( action ), "on the key" );

			return page.m_check.m_passed;
		}

		// the search keeps the keys of what it found bright, by an action's name or a key's; Enter takes the first.
		bool test_search( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			const auto dimmed = [ &map ]( const char* name ) { return ( map.*g_keys )[ index_of( map, name ) ].m_dimmed; };

			map.search_actions( "jump" );
			page.m_check( !dimmed( "Space" ) && dimmed( "F" ), "Space jumps" );

			map.search_actions( "f" );
			page.m_check( !dimmed( "F" ), "F by its name" );

			map.search_actions( "zoom" );
			map.action_field_key( ui_key::enter );
			map.captured( key( "g" ) );
			page.m_check( page.bound( "g" ) == "+zoom", "Zoom on G" );

			// Esc empties it first.
			map.escape( );
			page.m_check( map.escape( ) || !dimmed( "F" ), "all bright" );

			return page.m_check.m_passed;
		}

		// the arrows reach the panel, the filters and the list, and Esc comes back to the picture first.
		bool test_arrows( ) {
			map_page_t    page;
			KeyMapScreen& map = page.m_map;

			// down past the last row, on the first job.
			map.select_key( key( "SPACE" ) );
			page.press( ui_key::down );
			page.m_check( map.*g_control == map_control::job_stride, "on the job's More" );

			page.m_check( map.escape( ), "Esc comes back" );
			page.m_check( map.*g_control == map_control::none && !map.escape( ), "and then leaves the page" );

			return page.m_check.m_passed;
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
			const auto* const before = ( page.m_map.*g_keys ).data( );
			page.m_map.opened( );
			page.m_map.publish( );

			page.m_check( ( page.m_map.*g_keys ).data( ) == before, "the list stays where it is" );
			page.m_check( page.m_map.chosen_code( ) == key( "w" ), "the same key is chosen" );
			page.m_check( std::string{ ( page.m_map.*g_keys )[ page.m_map.chosen( ) ].m_label } == "Z",
			              "with its new name" );

			settings::set_keyboard( nullptr, 0 );

			return page.m_check.m_passed;
		}

		constexpr test_t tests[]{
		    { "key map screen by keyboard", test_keyboard_alone },
		    { "key map screen a job's controls", test_job_controls },
		    { "key map screen swaps", test_swaps },
		    { "key map screen key first", test_key_first },
		    { "key map screen held back in a place", test_held_back },
		    { "key map screen action first", test_action_first },
		    { "key map screen action's sentence", test_action_sentence },
		    { "key map screen new action", test_new_action },
		    { "key map screen search", test_search },
		    { "key map screen arrows", test_arrows },
		    { "key map screen later layout", test_later_layout },
		};
	}

	template struct private_member_t< g_control, &KeyMapScreen::m_control >;
	template struct private_member_t< g_help, &KeyMapScreen::m_help >;

	const add_tests_t add{ tests };
}
