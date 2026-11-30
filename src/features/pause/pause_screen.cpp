#include "pause_screen.h"

#include "demos_screen/demos_screen.h"
#include "screen_input.h"
#include "text.h"

#include <cstring>

namespace p2sr::pause {
	namespace {
		// the entries as the menu shows them, top to bottom.
		constexpr entry_t shown[]{ entry_t::resume, entry_t::restart, entry_t::settings, entry_t::hud_layout, entry_t::exit_to_menu, entry_t::quit };
		static_assert( sizeof( shown ) / sizeof( shown[ 0 ] ) == static_cast< std::size_t >( entry_t::count ), "every entry is shown once" );

		constexpr std::int32_t last_entry = static_cast< std::int32_t >( entry_t::count ) - 1;

		// an entry's place in the menu; the end for an unknown one.
		std::size_t shown_at( std::int32_t entry ) noexcept {
			std::size_t place{ };
			while( place < sizeof( shown ) / sizeof( shown[ 0 ] ) && static_cast< std::int32_t >( shown[ place ] ) != entry )
				++place;
			return place;
		}
	}

	void build_view( const game_state_t& state, pause_view_t& view ) {
		view = { };
		copy_text( view.m_map, demos::map_display_name( state.m_map ) );
		const char* detail = state.m_demo_playback                    ? "Demo"
		                     : state.m_challenge_mode                 ? "Challenge mode"
		                     : state.m_coop_role != coop_role_t::none ? "Coop"
		                                                              : "Single player";
		copy_text( view.m_detail, detail );
		view.m_can_restart = state.m_map[ 0 ] && state.m_challenge_mode && !state.m_demo_playback && state.m_coop_role != coop_role_t::guest;
	}

	PauseScreen::~PauseScreen( ) {
		remove( );
	}

	bool PauseScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		if( m_sources.m_events )
			m_sources.m_events->add_listener< mode_changed_event_t >( &on_mode_changed, this );

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( "pause" );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_integer( m_model, "focus", &m_focus ) && ui.bind_integer( m_model, "mode", &m_mode ) && ui.bind_toggle( m_model, "legal", &m_legal ) &&
		             ui.bind_text( m_model, "badge", m_badge, sizeof( m_badge ) ) && ui.bind_text( m_model, "map", m_view.m_map, sizeof( m_view.m_map ) ) &&
		             ui.bind_text( m_model, "detail", m_view.m_detail, sizeof( m_view.m_detail ) ) && ui.bind_toggle( m_model, "can_restart", &m_view.m_can_restart );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "focus", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t entry{ };
			if( argument_number( arguments, count, entry ) )
				static_cast< PauseScreen* >( context )->set_focus( entry );
		} );
		event( "select", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t entry{ };
			if( argument_number( arguments, count, entry ) && entry >= 0 && entry < static_cast< std::int32_t >( entry_t::count ) )
				static_cast< PauseScreen* >( context )->activate( static_cast< entry_t >( entry ) );
		} );
		event( "mode", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*                  screen  = static_cast< PauseScreen* >( context );
			const pause_actions_t& actions = screen->m_sources.m_actions;
			std::int32_t           mode{ };
			if( argument_number( arguments, count, mode ) && mode != screen->m_mode && actions.m_set_mode )
				actions.m_set_mode( actions.m_context, mode == 0 ? run_mode_t::run : run_mode_t::practice );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< PauseScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
	}

	void PauseScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_sources   = { };
	}

	bool PauseScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		if( m_sources.m_state )
			build_view( *m_sources.m_state, m_view );
		else
			m_view = { };
		m_focus = static_cast< std::int32_t >( entry_t::resume );
		publish( );
		if( m_open )
			return true;

		m_open = m_sources.m_ui->open( screen_id ) || m_sources.m_ui->showing( screen_id );
		// the game resuming or the map ending closes it, so it watches frames only while open.
		if( m_open && m_sources.m_events )
			m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );

		return m_open;
	}

	void PauseScreen::close( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		if( m_installed && m_open )
			m_sources.m_ui->close( screen_id );
		m_open = false;
	}

	void PauseScreen::set_badge( const char* text, bool legal ) {
		if( !text || ( legal == m_legal && std::strcmp( text, m_badge ) == 0 ) )
			return;

		copy_text( m_badge, text );
		m_legal = legal;
		publish( );
	}

	void PauseScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void PauseScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	// Restart can't be focused where it can't act.
	void PauseScreen::set_focus( std::int32_t focus ) {
		if( focus < 0 || focus > last_entry || ( focus == static_cast< std::int32_t >( entry_t::restart ) && !m_view.m_can_restart ) )
			return;

		m_focus = focus;
		publish( );
	}

	void PauseScreen::move_focus( std::int32_t step ) {
		const auto count = static_cast< std::int32_t >( sizeof( shown ) / sizeof( shown[ 0 ] ) );
		for( std::int32_t place = static_cast< std::int32_t >( shown_at( m_focus ) ) + step; place >= 0 && place < count; place += step ) {
			const auto focus = static_cast< std::int32_t >( shown[ place ] );
			if( focus != static_cast< std::int32_t >( entry_t::restart ) || m_view.m_can_restart ) {
				set_focus( focus );
				return;
			}
		}
	}

	void PauseScreen::key( std::int32_t key ) {
		const pause_actions_t& actions = m_sources.m_actions;
		switch( key ) {
		case ui_key::up:
			move_focus( -1 );
			break;
		case ui_key::down:
			move_focus( 1 );
			break;
		case ui_key::enter:
			activate( static_cast< entry_t >( m_focus ) );
			break;
		case ui_key::escape:
			activate( entry_t::resume );
			break;
		case ui_key::tab:
			if( actions.m_set_mode )
				actions.m_set_mode( actions.m_context, m_mode == 0 ? run_mode_t::practice : run_mode_t::run );
			break;
		case ui_key::f1:
			activate( entry_t::settings );
			break;
		default:
			break;
		}
	}

	void PauseScreen::activate( entry_t entry ) {
		const pause_actions_t& actions = m_sources.m_actions;
		void* const            context = actions.m_context;
		switch( entry ) {
		case entry_t::resume:
			close( );
			if( actions.m_resume )
				actions.m_resume( context );
			break;
		case entry_t::restart:
			if( !m_view.m_can_restart ) {
				notice( "Restart works in a challenge mode chamber" );
				break;
			}
			close( );
			if( !actions.m_restart || !actions.m_restart( context ) )
				notice( "The chamber couldn't restart" );
			break;
		case entry_t::settings:
			set_focus( static_cast< std::int32_t >( entry ) );
			if( !actions.m_settings || !actions.m_settings( context ) )
				notice( "Settings isn't available yet" );
			break;
		case entry_t::exit_to_menu:
			close( );
			if( !actions.m_exit || !actions.m_exit( context ) )
				notice( "Couldn't leave the map" );
			break;
		case entry_t::quit:
			if( actions.m_quit )
				actions.m_quit( context );
			break;
		case entry_t::hud_layout:
			set_focus( static_cast< std::int32_t >( entry ) );
			if( !actions.m_hud_layout || !actions.m_hud_layout( context ) )
				notice( "The HUD layout editor isn't available" );
			break;
		default:
			break;
		}
	}

	void PauseScreen::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* screen   = static_cast< PauseScreen* >( context );
		screen->m_mode = event.m_mode == run_mode_t::run ? 0 : 1;
		screen->publish( );
	}

	// only while open: the game's UI hiding (a second Esc or start press the
	// engine took, gameui_hide from the console), the map ending or the
	// switch going off closes it.
	void PauseScreen::on_frame( void* context, const frame_event_t& event ) {
		auto*                  screen  = static_cast< PauseScreen* >( context );
		const pause_actions_t& actions = screen->m_sources.m_actions;
		const bool             in_map  = event.m_state && event.m_state->m_map[ 0 ] != '\0' && !event.m_state->m_loading;
		const bool             paused  = !actions.m_paused || actions.m_paused( actions.m_context );
		if( !screen->m_enabled.load( std::memory_order_relaxed ) || !in_map || !paused )
			screen->close( );
	}
}
