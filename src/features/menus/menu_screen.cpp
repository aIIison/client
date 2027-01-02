#include "menu_screen.h"

#include "boards/boards.h"
#include "bridge/engine_bridge.h"
#include "callback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "clock.h"
#include "cm_maps.h"
#include "console.h"
#include "coop/coop_lobby_screen.h"
#include "demos/demos_screen.h"
#include "find_or_add.h"
#include "fullgame/fullgame_screen.h"
#include "game_display.h"
#include "game_menu.h"
#include "player_card.h"
#include "practice/practice_screen.h"
#include "screen_input.h"
#include "settings/open_settings.h"
#include "workshop/workshop_screen.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <string_view>

namespace p2sr::menu {
	namespace {
		constexpr std::int32_t last_list_entry = static_cast< std::int32_t >( entry_t::quit );

		// when each part comes, in seconds after the player fell through the portal. the startup film has a sound for each:
		// but the first, the background: the mark, the name, the six entries, the two cards, Quit, the badge, and the mode
		// with the footer.
		constexpr float arrivals[]{ 0.00f, 0.26f, 0.33f, 0.40f, 0.46f, 0.52f, 0.58f,
		                            0.64f, 0.70f, 0.80f, 0.91f, 1.00f, 1.07f, 1.14f };

		// the screens the entries open, and their names for "not available yet".
		struct target_t {
			const char* m_screen;
			const char* m_name;
		};

		constexpr target_t targets[]{
		    { "challenge_mode", "Challenge mode" },
		    { "fullgame_menu", "Full game" },
		    { "practice", "Practice" },
		    { "workshop", "Workshop" },
		    { "demos", "Demos" },
		    { "settings", "Settings" },
		};

		// p2sr_menu: the chamber the main menu resumes (tests/game/menu_board_pb.cfg).
		void menu_command( const sdk::CCommand& ) {
			const MenuScreen&  menu = g_client.get< MenuScreen >( );
			const menu_view_t& view = menu.view( );

			const char* state        = menu.showing( ) ? "open" : "closed";
			const char* continue_map = view.m_has_continue ? view.m_continue_map : "none";

			console_print( "[p2sr] main menu: %s, continue %s, PB %s, WR %s, gap %s, rank %s\n", state,
			               continue_map, view.m_pb, view.m_world_record, view.m_gap,
			               view.m_rank[ 0 ] ? view.m_rank : "none" );
		}
	}

	// -- set-up --

	MenuScreen::MenuScreen( )
	    : Feature{ "main_menu", "show the client's main menu whenever the game is at its menu" } {
		goes_in( stage_t::menus );
		frontend( );

		// what its cards show.
		after< PlayerCard >( );
		after< boards::Boards >( );
	}

	MenuScreen::~MenuScreen( ) {
		remove( );
	}

	// it shows whenever the game is at its own menu, which hide_stock_menu keeps from drawing.
	void MenuScreen::install( ) {
		if( const std::string problem = get< GameDisplay >( ).ui_problem( document ); !problem.empty( ) ) {
			fail( problem );
			return;
		}

		add_settings( );

		// it opens and closes with the game's own menu.
		events( ).add_listener< map_loaded_event_t >( member_callback< &MenuScreen::map_loaded >, this );
		events( ).add_listener< mode_changed_event_t >( member_callback< &MenuScreen::mode_changed >, this );
		events( ).add_listener< frame_event_t >( member_callback< &MenuScreen::frame >, this );

		m_model     = ui( ).create_model( "menu" );
		m_installed = m_model != invalid_model && bind_model( ) && ui( ).add_screen( screen_id, document );

		if( !m_installed ) {
			fail( "the UI refused its document or data" );
			return;
		}

		refresh( );
	}

	void MenuScreen::first_frame( ) {
		m_pictures.start( static_cast< std::uint32_t >( unix_time( ) ) );

		game( ).add_command( "p2sr_menu", "Print the main menu's Continue card and recent PBs.", &menu_command );
	}

	void MenuScreen::add_settings( ) {
		// the chamber Continue offers lives in the config, so it survives restarts.
		m_last_chamber = find_or_add( config( ),
		                              { last_chamber_setting, "client", "Menu", "Last chamber",
		                                "The challenge mode chamber the main menu's Continue resumes.",
		                                setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );
	}

	bool MenuScreen::bind_model( ) {
		model_binder_t bind{ ui( ), m_model, this };

		// the entries, the mode and what sits around them.
		bind.value( "focus", m_focus );
		bind.value( "mode", m_mode );
		bind.value( "confirm_quit", m_confirm_quit );
		bind.value( "arrived", m_arrived );
		bind.also( m_badge.bind( ui( ), m_model ) );
		bind.also( m_backdrop.bind( ui( ), m_model ) );

		// a friend's coop invite, kept by the coop lobby.
		bind.also( get< coop_lobby::CoopLobbyScreen >( ).invite_card( ).bind( ui( ), m_model ) );

		// the chamber to resume.
		bind.value( "has_continue", m_view.m_has_continue );
		bind.value( "waiting", m_waiting );
		bind.value( "continue_name", m_view.m_continue_name );
		bind.value( "pb", m_view.m_pb );
		bind.value( "world_record", m_view.m_world_record );
		bind.value( "gap", m_view.m_gap );
		bind.value( "rank", m_view.m_rank );

		bind_events( bind );
		return bind.m_bound;
	}

	void MenuScreen::bind_events( model_binder_t& bind ) {
		bind.event< &MenuScreen::set_focus >( "focus" );
		bind.event< &MenuScreen::entry_pressed >( "select" );
		bind.event< &MenuScreen::mode_pressed >( "mode" );
		bind.event< &MenuScreen::key >( "key" );
	}

	void MenuScreen::remove( ) {
		events( ).remove_listeners( this );
		get< coop_lobby::CoopLobbyScreen >( ).invite_card( ).unbind( m_model );

		if( m_model != invalid_model ) {
			ui( ).close( screen_id );
			ui( ).destroy_model( m_model );
		}

		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
	}

	// -- what the menu shows --

	void MenuScreen::refresh( ) {
		// which chamber was played last?
		const char* last = m_last_chamber != invalid_setting ? config( ).text( m_last_chamber ) : "";

		// its world record and the player's place, when the boards know them.
		boards::Boards&   boards = get< boards::Boards >( );
		cm::board_entry_t board{ no_time, 0 };

		if( last[ 0 ] )
			boards.peek( last, board );

		// its times show together once the boards' first answer is in.
		m_waiting        = last[ 0 ] && boards.pending( last );
		m_board_revision = boards.revision( );
		m_store_revision = store( ).revision( );

		build_view( store( ), last, board, m_view );
		get< PlayerCard >( ).refresh( unix_time( ) );

		publish( );
	}

	void MenuScreen::publish( ) {
		if( m_model != invalid_model )
			ui( ).dirty_all( m_model );
	}

	bool MenuScreen::open( ) {
		if( !m_installed )
			return false;

		// its parts were still coming when it closed.
		if( m_arriving >= 0.0f )
			m_arrived = without_film;

		refresh( );
		m_confirm_quit = false;

		// the menu comes back with another picture each time.
		if( m_backdrop.start_slideshow( m_pictures ) )
			publish( );

		m_open = ui( ).open( screen_id ) || ui( ).showing( screen_id );
		return m_open;
	}

	void MenuScreen::close( ) {
		if( m_installed && m_open )
			ui( ).close( screen_id );

		// nothing moves or changes behind a running map.
		if( m_backdrop.stop( ) )
			publish( );

		m_open = false;
	}

	// -- after the startup film --

	void MenuScreen::hold( ) {
		m_arrived  = 0;
		m_arriving = -1.0f;
		publish( );
	}

	float MenuScreen::arrive( ) {
		// a restart went back to a map: the next time the menu opens it is whole.
		if( !m_open )
			m_arrived = without_film;

		m_arriving = 0.0f;
		publish( );

		return m_open ? *std::rbegin( arrivals ) : 0.0f;
	}

	bool MenuScreen::all_parts_there( ) const noexcept {
		return m_arrived == without_film || m_arrived == static_cast< std::int32_t >( std::size( arrivals ) );
	}

	void MenuScreen::bring_parts( float seconds ) {
		m_arriving += seconds;

		// the last one has stopped moving: from here on it is the menu as always.
		constexpr float settle_seconds = 0.4f;
		if( m_arriving > *std::rbegin( arrivals ) + settle_seconds ) {
			m_arrived = without_film;
			publish( );
			return;
		}

		const auto* const due     = std::upper_bound( std::begin( arrivals ), std::end( arrivals ), m_arriving );
		const auto        arrived = static_cast< std::int32_t >( due - std::begin( arrivals ) );
		if( arrived == m_arrived )
			return;

		m_arrived = arrived;
		publish( );
	}

	void MenuScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	// -- the entries --

	void MenuScreen::set_focus( std::int32_t focus ) {
		if( focus < 0 || focus >= static_cast< std::int32_t >( entry_t::count ) )
			return;

		// without a chamber to continue there is no card to focus.
		if( focus == static_cast< std::int32_t >( entry_t::resume ) && !m_view.m_has_continue )
			return;

		// another entry drops Quit's question.
		if( focus != m_focus )
			m_confirm_quit = false;

		m_focus = focus;
		publish( );
	}

	// one entry up or down the list, stopping at its ends.
	void MenuScreen::move_focus( std::int32_t step ) {
		set_focus( std::clamp( m_focus + step, 0, last_list_entry ) );
	}

	void MenuScreen::notice( const char* text ) {
		ui( ).toast( text, toast_t::info );
	}

	void MenuScreen::entry_pressed( std::int32_t entry ) {
		if( entry >= 0 && entry < static_cast< std::int32_t >( entry_t::count ) )
			activate( static_cast< entry_t >( entry ) );
	}

	void MenuScreen::mode_pressed( std::int32_t mode ) {
		if( mode != m_mode )
			client( ).set_mode( mode == 0 ? run_mode_t::run : run_mode_t::practice );
	}

	void MenuScreen::key( std::int32_t key ) {
		const auto resume = static_cast< std::int32_t >( entry_t::resume );

		switch( key ) {
		case ui_key::up:
			if( m_focus != resume )
				move_focus( -1 );

			break;
		case ui_key::down:
			if( m_focus != resume )
				move_focus( 1 );

			break;
		case ui_key::right:
			set_focus( resume );
			break;
		case ui_key::left:
			if( m_focus == resume )
				set_focus( static_cast< std::int32_t >( entry_t::challenge_mode ) );

			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			activate( static_cast< entry_t >( m_focus ) );
			break;
		case ui_key::escape:
			if( m_confirm_quit ) {
				m_confirm_quit = false;
				publish( );
			}

			break;
		case ui_key::tab:
			client( ).set_mode( m_mode == 0 ? run_mode_t::practice : run_mode_t::run );
			break;
		case ui_key::c:
			m_badge.open_check( );
			break;
		case ui_key::f1:
			activate( entry_t::settings );
			break;
		default:
			break;
		}
	}

	void MenuScreen::activate( entry_t entry ) {
		set_focus( static_cast< std::int32_t >( entry ) );

		if( entry == entry_t::quit ) {
			press_quit( );
			return;
		}

		m_confirm_quit = false;

		// Continue: the last chamber again.
		if( entry == entry_t::resume ) {
			if( !m_view.m_has_continue || !get< cm::CmScreen >( ).play_chamber( m_view.m_continue_map ) )
				notice( "Nothing to resume yet" );

			return;
		}

		if( entry >= entry_t::quit )
			return;

		// the others open a screen.
		const target_t& target = targets[ static_cast< std::size_t >( entry ) ];
		if( !open_screen( target.m_screen ) ) {
			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "%s isn't available yet", target.m_name );
			notice( text );
		}
	}

	bool MenuScreen::open_screen( const char* screen ) {
		const std::string_view wanted = screen;

		// every screen but Practice starts sessions that go back to the browser.
		if( wanted != practice::PracticeScreen::screen_id )
			get< cm::CmFinishScreen >( ).set_chamber_list( cm::chamber_list_t::browser );

		// open the one it names.
		if( wanted == settings::SettingsScreen::screen_id )
			return get< settings::OpenSettings >( ).open( );

		if( wanted == cm::CmScreen::screen_id )
			return get< cm::CmScreen >( ).open( );

		if( wanted == fullgame::FullgameScreen::screen_id )
			return get< fullgame::FullgameScreen >( ).open( );

		if( wanted == practice::PracticeScreen::screen_id )
			return get< practice::PracticeScreen >( ).open( );

		if( wanted == workshop::WorkshopScreen::screen_id )
			return get< workshop::WorkshopScreen >( ).open( );

		if( wanted == demos::DemosScreen::screen_id )
			return get< demos::DemosScreen >( ).open( );

		if( wanted == coop_lobby::CoopLobbyScreen::screen_id )
			return get< coop_lobby::CoopLobbyScreen >( ).open( );

		return false;
	}

	// the first press asks; the next one quits.
	void MenuScreen::press_quit( ) {
		m_confirm_quit = !m_confirm_quit;
		publish( );

		if( !m_confirm_quit )
			get< GameMenu >( ).quit_game( );
	}

	// -- events --

	// a chamber loaded is the one Continue offers next.
	void MenuScreen::map_loaded( const map_loaded_event_t& event ) {
		if( m_last_chamber != invalid_setting && event.m_map && find_cm_map( event.m_map ) )
			config( ).set_text( m_last_chamber, event.m_map );
	}

	void MenuScreen::mode_changed( const mode_changed_event_t& event ) {
		m_mode = event.m_mode == run_mode_t::run ? 0 : 1;
		publish( );
	}

	// the boards have answered since the card was built.
	bool MenuScreen::boards_answered( ) const {
		return get< boards::Boards >( ).revision( ) != m_board_revision;
	}

	// a run was deleted on the Full game screen, over this menu.
	bool MenuScreen::store_changed( ) const {
		return store( ).revision( ) != m_store_revision;
	}

	void MenuScreen::frame( const frame_event_t& event ) {
		// the game's own menu is up when no map runs and none is loading.
		const bool wanted  = on( ) && !m_kept_closed;
		const bool at_menu = wanted && event.m_state->m_map[ 0 ] == '\0' && !event.m_state->m_loading;

		if( at_menu && !m_open )
			open( );
		else if( !at_menu && m_open )
			close( );
		else if( m_open && ( boards_answered( ) || store_changed( ) ) )
			refresh( );

		if( m_open && m_arriving >= 0.0f && m_arrived != without_film )
			bring_parts( event.m_frame_time );

		// the next picture, every ChamberBackdrop::slide_seconds.
		if( m_open && m_backdrop.tick( event.m_frame_time ) )
			publish( );
	}
}
