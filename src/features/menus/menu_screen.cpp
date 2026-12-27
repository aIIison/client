#include "menu_screen.h"

#include "callback.h"
#include "clock.h"
#include "cm_maps.h"
#include "find_or_add.h"
#include "screen_input.h"
#include "text.h"
#include "version.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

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
		    { "fullgame", "Full game" },
		    { "practice", "Practice" },
		    { "workshop", "Workshop" },
		    { "demos", "Demos" },
		    { "settings", "Settings" },
		};

		const ui_field_t recent_fields[]{
		    { "index", ui_value_t::integer, offsetof( recent_pb_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( recent_pb_t, m_name ), sizeof( recent_pb_t::m_name ) },
		    { "number", ui_value_t::text, offsetof( recent_pb_t, m_number ), sizeof( recent_pb_t::m_number ) },
		    { "ago", ui_value_t::text, offsetof( recent_pb_t, m_ago ), sizeof( recent_pb_t::m_ago ) },
		    { "time", ui_value_t::text, offsetof( recent_pb_t, m_time ), sizeof( recent_pb_t::m_time ) },
		    { "delta", ui_value_t::text, offsetof( recent_pb_t, m_delta ), sizeof( recent_pb_t::m_delta ) },
		};
	}

	// -- set-up --

	MenuScreen::~MenuScreen( ) {
		remove( );
	}

	bool MenuScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		if( !m_sources.m_unix_time )
			m_sources.m_unix_time = &unix_time;

		std::snprintf( m_version, sizeof( m_version ), "v%s", version( ) );

		if( m_sources.m_config )
			add_settings( *m_sources.m_config );

		// it opens and closes with the game's own menu.
		if( Events* events = m_sources.m_events ) {
			events->add_listener< map_loaded_event_t >( member_callback< &MenuScreen::map_loaded >, this );
			events->add_listener< mode_changed_event_t >( member_callback< &MenuScreen::mode_changed >, this );
			events->add_listener< frame_event_t >( member_callback< &MenuScreen::frame >, this );
		}

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( "menu" );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && ui.add_screen( screen_id, document );
		refresh( );

		return m_installed;
	}

	void MenuScreen::add_settings( Config& config ) {
		// the chamber Continue offers lives in the config, so it survives restarts.
		m_last_chamber = find_or_add( config,
		                              { last_chamber_setting, "client", "Menu", "Last chamber",
		                                "The challenge mode chamber the main menu's Continue resumes.",
		                                setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );

		// the pictures behind the menu.
		m_cycle_pictures = find_or_add( config,
		                                { cycle_pictures_setting, "client", "Menu", "Moving chamber pictures",
		                                  "Behind the main menu.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );

		// the first start's import offer shows once.
		m_import_offered =
		    find_or_add( config, { import_offered_setting, "client", "Menu", "Import offered",
		                           "The main menu showed the first start's import offer.", setting_type_t::toggle, 0.0,
		                           0.0, 1.0, nullptr, nullptr, 0, setting_store_t::state } );
	}

	bool MenuScreen::bind_model( ) {
		Ui&            ui = *m_sources.m_ui;
		model_binder_t bind{ ui, m_model, this };

		// the entries, the mode and what sits around them.
		bind.value( "focus", m_focus );
		bind.value( "mode", m_mode );
		bind.value( "workshop", m_sources.m_workshop );
		bind.value( "confirm_quit", m_confirm_quit );
		bind.value( "version", m_version );
		bind.value( "arrived", m_arrived );
		bind.also( m_badge.bind( ui, m_model ) );
		bind.also( m_backdrop.bind( ui, m_model ) );
		bind.also( !m_sources.m_invite_card || m_sources.m_invite_card->bind( ui, m_model ) );

		// the import offer.
		bind.value( "offer_shown", m_offer_shown );
		bind.value( "offer_sar", m_offer_sar );
		bind.value( "offer_livesplit", m_offer_livesplit );
		bind.value( "offer_text", m_offer_text );

		// the Continue card, this session and the two lists.
		bind.value( "has_continue", m_view.m_has_continue );
		bind.value( "waiting", m_waiting );
		bind.value( "continue_name", m_view.m_continue_name );
		bind.value( "continue_detail", m_view.m_continue_detail );
		bind.value( "pb", m_view.m_pb );
		bind.value( "world_record", m_view.m_world_record );
		bind.value( "gap", m_view.m_gap );
		bind.value( "gap_behind", m_view.m_gap_behind );
		bind.value( "attempts", m_view.m_attempts );
		bind.value( "session_attempts", m_view.m_session_attempts );
		bind.value( "session_pbs", m_view.m_session_pbs );
		bind.value( "play_time", m_view.m_play_time );
		bind.list( "recent", recent_fields, m_view.m_recent.data( ), m_view.m_recent_count );

		// the status bar.
		const ui_field_t status_fields[]{
		    { "index", ui_value_t::integer, offsetof( status_row_t, m_index ), 0 },
		    { "text", ui_value_t::text, offsetof( status_row_t, m_text ), sizeof( status_row_t::m_text ) },
		    { "on", ui_value_t::toggle, offsetof( status_row_t, m_on ), 0 },
		};

		bind.list( "status", status_fields, m_status.data( ), m_status_count );

		bind_events( bind );
		return bind.m_bound;
	}

	void MenuScreen::bind_events( model_binder_t& bind ) {
		bind.event< &MenuScreen::set_focus >( "focus" );
		bind.event< &MenuScreen::entry_pressed >( "select" );
		bind.event< &MenuScreen::mode_pressed >( "mode" );
		bind.event< &MenuScreen::key >( "key" );
		bind.event< &MenuScreen::open_recent >( "recent" );
		bind.event< &MenuScreen::open_status >( "status" );
		bind.event( "offer", member_callback< &MenuScreen::offer_pressed > );
	}

	void MenuScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_invite_card )
			m_sources.m_invite_card->unbind( m_model );

		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_sources   = { };
	}

	// -- what the menu shows --

	void MenuScreen::refresh( ) {
		// which chamber does Continue offer?
		const char* last = "";
		if( m_sources.m_config && m_last_chamber != invalid_setting )
			last = m_sources.m_config->text( m_last_chamber );

		// its world record, when the boards know it.
		const menu_actions_t& actions = m_sources.m_actions;
		std::int32_t          world_record{ no_time };
		const bool            known = last[ 0 ] && actions.m_world_record &&
		                   actions.m_world_record( actions.m_context, last, world_record );
		if( !known )
			world_record = no_time;

		m_waiting        = last[ 0 ] && actions.m_board_pending && actions.m_board_pending( actions.m_context, last );
		m_board_revision = actions.m_board_revision ? actions.m_board_revision( actions.m_context ) : 0;

		m_store_revision = m_sources.m_store ? m_sources.m_store->revision( ) : 0;

		if( m_sources.m_store )
			build_view( *m_sources.m_store, last, m_sources.m_unix_time( ), world_record, m_view );
		else
			m_view = { };

		if( m_sources.m_player_card )
			m_sources.m_player_card->refresh( m_sources.m_unix_time( ) );

		publish( );
	}

	void MenuScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	bool MenuScreen::open( ) {
		if( !m_installed )
			return false;

		// its parts were still coming when it closed.
		if( m_arriving >= 0.0f )
			m_arrived = without_film;

		refresh( );
		m_confirm_quit = false;

		// the pictures start at the Continue card's chamber, then go on in a
		// new order every time the menu comes back.
		const Config* config = m_sources.m_config;
		const bool    cycle  = !config || m_cycle_pictures == invalid_setting || config->toggle( m_cycle_pictures );

		if( m_backdrop.start_slideshow( m_view.m_has_continue ? m_view.m_continue_map : "",
		                                static_cast< std::uint32_t >( m_sources.m_unix_time( ) ), cycle ) )
			publish( );

		m_open = m_sources.m_ui->open( screen_id ) || m_sources.m_ui->showing( screen_id );
		return m_open;
	}

	void MenuScreen::close( ) {
		if( m_installed && m_open )
			m_sources.m_ui->close( screen_id );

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

	void MenuScreen::set_status( const char* const* texts, const bool* on, std::size_t count ) {
		m_status_count = count < max_status ? count : max_status;
		for( std::size_t index = 0; index < m_status_count; ++index ) {
			status_row_t& row = m_status[ index ];
			row.m_index       = static_cast< std::int32_t >( index );
			row.m_on          = on && on[ index ];
			copy_text( row.m_text, texts ? texts[ index ] : "" );
		}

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

	// one entry up or down the list, stopping at its ends and passing over an entry that doesn't show.
	void MenuScreen::move_focus( std::int32_t step ) {
		std::int32_t next = m_focus + step;

		if( next == static_cast< std::int32_t >( entry_t::workshop ) && !m_sources.m_workshop )
			next += step;

		set_focus( std::clamp( next, 0, last_list_entry ) );
	}

	void MenuScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	void MenuScreen::set_mode( run_mode_t mode ) {
		if( m_sources.m_actions.m_set_mode )
			m_sources.m_actions.m_set_mode( m_sources.m_actions.m_context, mode );
	}

	void MenuScreen::entry_pressed( std::int32_t entry ) {
		if( entry >= 0 && entry < static_cast< std::int32_t >( entry_t::count ) )
			activate( static_cast< entry_t >( entry ) );
	}

	void MenuScreen::mode_pressed( std::int32_t mode ) {
		if( mode != m_mode )
			set_mode( mode == 0 ? run_mode_t::run : run_mode_t::practice );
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
			else if( m_offer_shown && all_parts_there( ) )
				answer_offer( offer_answer_t::not_now );

			break;
		case ui_key::tab:
			set_mode( m_mode == 0 ? run_mode_t::practice : run_mode_t::run );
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
		const menu_actions_t& actions = m_sources.m_actions;
		set_focus( static_cast< std::int32_t >( entry ) );

		if( entry == entry_t::quit ) {
			press_quit( );
			return;
		}

		m_confirm_quit = false;

		// Continue: the last chamber again.
		if( entry == entry_t::resume ) {
			const bool resumed = m_view.m_has_continue && actions.m_resume &&
			                     actions.m_resume( actions.m_context, m_view.m_continue_map );
			if( !resumed )
				notice( "Nothing to resume yet" );

			return;
		}

		if( entry >= entry_t::quit )
			return;

		// the others open a screen.
		const target_t& target = targets[ static_cast< std::size_t >( entry ) ];
		if( !actions.m_open || !actions.m_open( actions.m_context, target.m_screen ) ) {
			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "%s isn't available yet", target.m_name );
			notice( text );
		}
	}

	// the first press asks; the next one quits.
	void MenuScreen::press_quit( ) {
		m_confirm_quit = !m_confirm_quit;
		publish( );

		if( !m_confirm_quit && m_sources.m_actions.m_quit )
			m_sources.m_actions.m_quit( m_sources.m_actions.m_context );
	}

	bool MenuScreen::open_recent( std::int32_t index ) {
		const menu_actions_t& actions = m_sources.m_actions;

		if( index < 0 || static_cast< std::size_t >( index ) >= m_view.m_recent_count )
			return false;

		if( actions.m_open_chamber && actions.m_open_chamber( actions.m_context, m_view.m_recent[ index ].m_map ) )
			return true;

		notice( "That chamber can't open in Challenge mode" );
		return false;
	}

	bool MenuScreen::open_status( std::int32_t index ) {
		const menu_actions_t& actions = m_sources.m_actions;

		if( index < 0 || static_cast< std::size_t >( index ) >= m_status_count )
			return false;

		if( actions.m_open_setting && actions.m_open_setting( actions.m_context, m_status[ index ].m_text ) )
			return true;

		notice( "Settings isn't available yet" );
		return false;
	}

	// -- the import offer --

	bool MenuScreen::import_offered( ) const noexcept {
		const Config* config = m_sources.m_config;
		return config && m_import_offered != invalid_setting && config->toggle( m_import_offered );
	}

	bool MenuScreen::offer_imports( const import_offer_t& offer ) {
		const bool sar       = offer.m_sar && offer.m_import_sar;
		const bool livesplit = offer.m_import_livesplit != nullptr;
		if( !sar && !livesplit )
			return false;

		if( !m_installed || m_offer_shown || import_offered( ) )
			return false;

		// shown once: remembered now, so a game closed before an answer
		// doesn't ask again.
		if( Config* config = m_sources.m_config; config && m_import_offered != invalid_setting )
			config->set_toggle( m_import_offered, true );

		// show the card, with what it can bring over.
		m_offer           = offer;
		m_offer_sar       = sar;
		m_offer_livesplit = livesplit;
		m_offer_shown     = true;
		copy_text( m_offer_text, sar ? "Your SAR setup is in the game's cfg folder: bring its binds, settings and "
		                               "split triggers over, and your PBs and golds from a LiveSplit "
		                               "splits file."
		                             : "Bring your PBs, golds and attempts over from a LiveSplit splits file." );
		publish( );

		return true;
	}

	// offer('sar'), offer('livesplit') and offer('close'), which sounds as going back.
	void MenuScreen::offer_pressed( const char* const* arguments, std::size_t count ) {
		const char* answer = text_argument( arguments, count );

		if( std::strcmp( answer, "sar" ) == 0 )
			answer_offer( offer_answer_t::sar );
		else if( std::strcmp( answer, "livesplit" ) == 0 )
			answer_offer( offer_answer_t::livesplit );
		else
			answer_offer( offer_answer_t::not_now );
	}

	void MenuScreen::answer_offer( offer_answer_t answer ) {
		if( !m_offer_shown )
			return;

		// the card goes before the import's own review comes up.
		m_offer_shown = false;
		publish( );
		const import_offer_t offer = m_offer;
		m_offer                    = { };

		if( answer == offer_answer_t::sar && m_offer_sar )
			offer.m_import_sar( offer.m_context );
		else if( answer == offer_answer_t::livesplit && m_offer_livesplit )
			offer.m_import_livesplit( offer.m_context );
	}

	// -- events --

	// a chamber loaded is the one Continue offers next.
	void MenuScreen::map_loaded( const map_loaded_event_t& event ) {
		if( !m_sources.m_config || m_last_chamber == invalid_setting )
			return;

		if( event.m_map && find_cm_map( event.m_map ) )
			m_sources.m_config->set_text( m_last_chamber, event.m_map );
	}

	void MenuScreen::mode_changed( const mode_changed_event_t& event ) {
		m_mode = event.m_mode == run_mode_t::run ? 0 : 1;
		publish( );
	}

	// the boards have answered since the card was built.
	bool MenuScreen::boards_answered( ) const {
		const menu_actions_t& actions = m_sources.m_actions;
		return actions.m_board_revision && actions.m_board_revision( actions.m_context ) != m_board_revision;
	}

	// a run was deleted on the Full game screen, over this menu.
	bool MenuScreen::store_changed( ) const {
		return m_sources.m_store && m_sources.m_store->revision( ) != m_store_revision;
	}

	void MenuScreen::frame( const frame_event_t& event ) {
		// the game's own menu is up when no map runs and none is loading.
		const bool enabled = m_enabled.load( std::memory_order_relaxed );
		const bool at_menu = enabled && event.m_state->m_map[ 0 ] == '\0' && !event.m_state->m_loading;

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
