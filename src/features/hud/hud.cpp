#include "hud.h"

#include "boards/playback.h"
#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "find_or_add.h"
#include "game_display.h"
#include "hud_element.h"
#include "menus/pause_screen.h"
#include "pause_takeover.h"
#include "report.h"
#include "run/timer.h"

#include <algorithm>
#include <string>

namespace p2sr::hud {
	namespace {
		// how every element looks; without it none shows.
		constexpr const char* element_style{ "screens/hud/hud_element.rcss" };

		// each element's own size comes on top (option_size).
		constexpr setting_info_t scale_setting{ "hud_scale",
		                                        "client",
		                                        "HUD",
		                                        "HUD scale",
		                                        "The size of the whole HUD, on top of each element's own size.",
		                                        setting_type_t::integer,
		                                        100.0,
		                                        50.0,
		                                        200.0,
		                                        nullptr };
	}

	Hud::Hud( ) : Feature{ "hud", "draw the in-run HUD: timer, splits, speed, inputs and status" } {
		goes_in( stage_t::hud );
		row( "HUD", "HUD", "Timer, splits, speed, inputs and status while you play." );
	}

	void Hud::install( ) {
		// until its row says so.
		set_enabled( false );

		const std::string problem = get< GameDisplay >( ).ui_problem( element_style );

		if( !problem.empty( ) ) {
			fail( problem );
			return;
		}

		// the game tells the HUD about frames, levels and modes, also while its row is off.
		Events&    heard    = events( );
		const bool listens  = heard.add_listener< frame_event_t >( member_callback< &Hud::on_frame >, this );
		const bool levels   = heard.add_listener< level_start_event_t >( member_callback< &Hud::on_level_start >, this );
		const bool switches = heard.add_listener< mode_changed_event_t >( member_callback< &Hud::on_mode >, this );

		m_registry.install( ui( ), &config( ), client( ).user_data( ).c_str( ) );

		// the player's scale for all of it.
		m_scale = find_or_add( config( ), scale_setting );
		config( ).add_listener( member_callback< &Hud::on_setting >, this );
		on_setting( m_scale );

		// the mode's layout: the elements take their place in it as they come.
		m_layout = choose_layout( m_practice ? run_mode_t::practice : run_mode_t::run, m_challenge_mode );
		m_registry.select( m_layout, m_clock, false );

		// hidden until a map runs.
		ui( ).set_hud_visible( false );

		if( !listens || !levels || !switches )
			fail( "the UI refused its document or data" );
	}

	void Hud::remove( ) {
		// stop listening before anything goes.
		events( ).remove_listeners( this );
		config( ).remove_listener( member_callback< &Hud::on_setting >, this );

		m_registry.remove( );
		m_elements.clear( );

		m_player        = { };
		m_visible       = false;
		m_preview       = false;
		m_clock         = 0.0;
		m_warning_check = 0.0;
		m_warning_until = 0.0;
	}

	void Hud::report( Report& report ) const {
		const char* word = m_visible ? "shown" : "hidden";

		if( !m_enabled.load( std::memory_order_relaxed ) )
			word = "off";
		else if( m_preview )
			word = "editing";

		report.state( "hud_layout", word );
		report.value( "layout", layout_name( m_layout ) );
	}

	void Hud::on_setting( setting_id_t setting ) {
		if( setting == m_scale )
			m_registry.set_scale( static_cast< float >( config( ).integer( m_scale ) ) / 100.0f );
	}

	// -- the elements --

	bool Hud::join( HudElementBase& element, const hud_element_t& info, const layout_t& placed_before ) {
		if( !m_registry.add( info, &placed_before ) )
			return false;

		m_elements.push_back( &element );
		return true;
	}

	void Hud::leave( HudElementBase& element, const char* id ) {
		const auto found = std::find( m_elements.begin( ), m_elements.end( ), &element );
		if( found == m_elements.end( ) )
			return;

		m_elements.erase( found );
		m_registry.remove_element( id );
	}

	// -- the layout and the editor --

	// the mode's layout, shown at once while the HUD is hidden and faded in while it shows. the editor keeps showing the
	// one it edits.
	void Hud::pick_layout( ) {
		const layout_id_t layout = choose_layout( m_practice ? run_mode_t::practice : run_mode_t::run, m_challenge_mode );
		if( layout == m_layout )
			return;

		m_layout = layout;

		if( !m_preview )
			m_registry.select( layout, m_clock, m_visible );
	}

	void Hud::set_preview( bool preview ) {
		if( preview == m_preview )
			return;

		m_preview = preview;
		m_registry.set_editing( preview );

		// the mode's layout again, whichever the editor showed last.
		if( !preview )
			m_registry.select( m_layout, m_clock, false );

		ui( ).set_hud_visible( preview || m_visible );
	}

	// -- a frame --

	void Hud::update( const game_state_t& state, float frame_time ) {
		const float seconds = std::max( frame_time, 0.0f );
		m_clock += seconds;

		// move a layout switch and the slides on.
		if( m_registry.switching( ) || m_registry.sliding( ) )
			m_registry.tick( m_clock );

		m_registry.set_covered( covered( ) );

		// a new map's challenge mode flag, set before it loads, picks the layout.
		follow_challenge_mode( state );

		// the editor shows it wherever the player is.
		if( !m_preview )
			show_in_level( state );

		if( m_visible && !m_preview )
			update_warning( state );
		else
			end_warning( );

		// whose values show, unless the player hid the HUD in a demo.
		const bool shown = m_preview || ( m_visible && !m_registry.away( ) );

		// a demo's values come from its file, when the client started it.
		if( !shown )
			m_player = { };
		else if( state.m_demo_playback )
			m_player = get< boards::PlaybackControls >( ).player( );
		else
			m_player = state.m_player;

		const hud_frame_t frame{ state, m_player, m_clock, seconds, shown,
		                         m_preview, m_practice, m_challenge_mode };

		for( HudElementBase* const element : m_elements )
			element->frame( frame );
	}

	// a watched challenge mode demo shows the challenge mode HUD as the live run did. during playback only the watched
	// run says so: the game's challenge mode flag is the player's own session's, and a fullgame run's demo isn't one.
	void Hud::follow_challenge_mode( const game_state_t& state ) {
		const bool watched = get< timer::Timer >( ).watching( );

		m_challenge_mode = state.m_demo_playback ? watched : state.m_challenge_mode;
		pick_layout( );
	}

	// hidden in menus, while loading and while switched off.
	void Hud::show_in_level( const game_state_t& state ) {
		const bool in_level = state.m_map[ 0 ] != '\0' && !state.m_loading;
		const bool visible  = in_level && m_enabled.load( std::memory_order_relaxed );
		if( visible == m_visible )
			return;

		m_visible = visible;
		ui( ).set_hud_visible( visible );
	}

	// from the pause menu's opening until the game goes on, so the HUD doesn't come back for a screen opened from it.
	bool Hud::covered( ) {
		const bool paused = get< PauseTakeover >( ).game_ui_visible( );

		m_pause_menu_up = paused && ( m_pause_menu_up || get< pause::PauseScreen >( ).showing( ) );
		return m_pause_menu_up;
	}

	void Hud::update_warning( const game_state_t& state ) {
		// only a partner on another machine can go silent.
		const bool online = state.m_coop_role != coop_role_t::none && !state.m_splitscreen;
		if( !online || state.m_demo_playback ) {
			end_warning( );
			return;
		}

		if( m_clock < m_warning_check )
			return;

		m_warning_check = m_clock + warning_check_seconds;

		if( game( ).connection_warning( ) )
			m_warning_until = m_clock + warning_hold_seconds;

		m_registry.set_lowered( m_clock < m_warning_until );
	}

	void Hud::end_warning( ) {
		m_warning_until = 0.0;
		m_registry.set_lowered( false );
	}

	void Hud::on_frame( const frame_event_t& event ) {
		update( *event.m_state, event.m_frame_time );
	}

	void Hud::on_level_start( const level_start_event_t& event ) {
		for( HudElementBase* const element : m_elements )
			element->level_started( event.m_map );
	}

	void Hud::on_mode( const mode_changed_event_t& event ) {
		m_practice = event.m_mode == run_mode_t::practice;
		pick_layout( );
	}
}
