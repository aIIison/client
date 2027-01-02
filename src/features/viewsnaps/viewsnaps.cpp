#include "viewsnaps.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "core_start.h"
#include "custom_actions/custom_actions.h"
#include "find_or_add.h"
#include "latency/mouse_reads.h"
#include "report.h"
#include "settings/feature_settings.h"
#include "settings/held_values.h"
#include "settings/settings_keys.h"
#include "text.h"
#include "ui.h"
#include "viewsnap_hud.h"
#include "viewsnaps_base.h"
#include "viewsnaps_panel.h"

#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>

// arming a map's snaps: the settings, the mouse values, the hint, the events they follow and what a demo says of them.
// Which routes a map has is in viewsnaps_sets.cpp.
namespace p2sr::viewsnaps {
	namespace {
		constexpr const char* off_text{ "Viewsnaps are off: turn them on in Session settings, under Viewsnaps." };

		// no snap arms at a load or by Try snap without a key to go on from it: it holds the player's mouse.
		constexpr const char* unarmed_title{ "Viewsnap not armed" };
		constexpr const char* no_key_text{ "Arm next snap has no key. Bind one in Settings > Keys & mouse." };

		// the same snap: a mouse set for one is set for the other. their hints may differ.
		bool same_snap( const snap_step_t& left, const snap_step_t& right ) noexcept {
			const bool same_from = left.m_from_pitch == right.m_from_pitch && left.m_from_yaw == right.m_from_yaw;
			const bool same_to   = left.m_to_pitch == right.m_to_pitch && left.m_to_yaw == right.m_to_yaw;
			const bool same_way  = left.m_kind == right.m_kind && left.m_lock == right.m_lock &&
			                      left.m_turn == right.m_turn;

			return same_from && same_to && same_way;
		}

		// the same hint as before: nothing to show again.
		bool same_hint( const hint_view_t& left, const hint_view_t& right ) {
			const bool same_step = left.m_shown == right.m_shown && left.m_step == right.m_step &&
			                       left.m_steps == right.m_steps;
			const bool same_top  = left.m_title == right.m_title && left.m_label == right.m_label;
			const bool same_rows = left.m_move == right.m_move && left.m_aim == right.m_aim &&
			                       left.m_lock == right.m_lock && left.m_key == right.m_key && left.m_note == right.m_note;

			return same_step && same_top && same_rows;
		}

		// the viewsnap binds: next, prev, reset, record and edit.
		void snap_command( const sdk::CCommand& command ) {
			if( argument_is( command, 1, "edit" ) )
				g_client.get< ViewsnapsPanel >( ).open_in_level( );
			else if( !g_client.get< Viewsnaps >( ).action( command.Arg( 1 ) ) )
				console_print( "[p2sr] usage: p2sr_snap next|prev|reset|record|edit\n" );
		}
	}

	const setting_info_t* rows( ) noexcept {
		static const setting_info_t infos[ row_count ]{
		    { auto_divider_setting, "client", section, "Automatic divider",
		      "Each snap picks what suits your sensitivity.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		    { divider_setting, "client", section, "Count divider",
		      "How far the mouse moves before the game sees one count.", setting_type_t::integer,
		      static_cast< double >( default_divider ), 1.0, static_cast< double >( max_divider ), nullptr },
		    { auto_arm_setting, "client", section, "Arm when the map loads",
		      "The first snap is ready as a challenge mode map loads. Needs a key for Arm next snap.",
		      setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		    { hint_setting, "client", section, "Show the hint", "Which snap is armed, and which way to move.",
		      setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		    { routes_setting, "client", section, "Your viewsnap routes", "", setting_type_t::text, 0.0, 0.0, 0.0, "[]",
		      nullptr, 0, setting_store_t::state },
		    { picks_setting, "client", section, "The viewsnap route picked for each map", "", setting_type_t::text, 0.0,
		      0.0, 0.0, "", nullptr, 0, setting_store_t::state },
		};

		return infos;
	}

	// -- set-up --

	Viewsnaps::Viewsnaps( )
	    : Feature{ "viewsnaps",
	               "arm a map's viewsnaps from srconfigs' routes: a key sets sensitivity, m_yaw and the raw mouse read's "
	               "count divider so one count up and one right lands the view on the snap, and Reset mouse puts your "
	               "values back; the client never moves the view (Windows, with m_rawinput 1)" } {
		after< settings::HeldValues >( );
		row( section, "Viewsnaps", "One count up and one right lands the view on the shot." );
	}

	void Viewsnaps::install( ) {
		read_sets( );

		const bool settings_added = add_settings( );

		// what older versions kept elsewhere moves to its place, then each map's route row can show it.
		move_config_routes( );
		migrate_choices( );
		update_route_rows( );
		sync_route_rows( );

		if( !settings_added || !listen( ) )
			fail( "their settings or listeners couldn't be added" );

		// the player's own files that can't be read, as the Viewsnaps page names them.
		for( const broken_file_t& file : m_broken )
			early_log( "[p2sr] viewsnaps: %s", broken_text( file ).c_str( ) );
	}

	void Viewsnaps::first_frame( ) {
		game( ).add_word_command( "p2sr_snap", "Viewsnaps: arm a snap, reset the mouse, record or edit",
		                          "next|prev|reset|record|edit", &snap_command );
		game( ).add_old_command( "p2sr_viewsnap", "Now p2sr_snap.", &snap_command );

		// the row goes; the routes can still be read and edited.
		if( !get< MouseReads >( ).mouse( ).divider_installed( ) )
			client( ).feature_failed( which( ), "they need the game's mouse read, which isn't hooked on this build" );
	}

	bool Viewsnaps::add_settings( ) {
		// in the order of rows( ).
		setting_id_t* const ids[]{ &m_auto_divider, &m_divider, &m_auto_arm, &m_show_hint, &m_routes_setting, &m_picks_setting };
		static_assert( std::size( ids ) == row_count, "one id for each row" );

		const setting_info_t* infos     = rows( );
		bool                  all_added = true;

		for( std::size_t index = 0; index < row_count; ++index ) {
			*ids[ index ] = find_or_add( config( ), infos[ index ] );
			all_added     = all_added && *ids[ index ] != invalid_setting;
		}

		// the base set's online update row sits under the feature's own, before the maps' route rows.
		base_updates_enabled( config( ) );
		return all_added;
	}

	bool Viewsnaps::listen( ) {
		// listen< >( ) is for what follows only while it is on: the route and its rows do while viewsnaps are off too.
		Events& events = this->events( );

		return config( ).add_listener( member_callback< &Viewsnaps::setting_changed >, this ) &&
		       events.add_listener< mode_changed_event_t >( member_callback< &Viewsnaps::mode_changed >, this ) &&
		       events.add_listener< map_loaded_event_t >( member_callback< &Viewsnaps::map_loaded >, this ) &&
		       events.add_listener< level_start_event_t >( member_callback< &Viewsnaps::level_started >, this ) &&
		       events.add_listener< restart_event_t >( member_callback< &Viewsnaps::map_restarted >, this ) &&
		       events.add_listener< timer_reset_event_t >( member_callback< &Viewsnaps::run_reset >, this ) &&
		       events.add_listener< frame_event_t >( member_callback< &Viewsnaps::console_ready >, this );
	}

	void Viewsnaps::remove( ) {
		config( ).remove_listener( member_callback< &Viewsnaps::setting_changed >, this );
		events( ).remove_listeners( this );

		m_ready      = false;
		m_load_armed = false;

		// the routes, and everything that points into them.
		m_routes.clear( );
		m_base.clear( );
		m_user.clear( );
		m_broken.clear( );
		m_route_rows.clear( );
		m_route    = nullptr;
		m_armed    = -1;
		m_editing  = -1;
		m_recorded = -1;
		m_from_on  = false;

		m_map.clear( );
		m_played = false;
	}

	// -- the game's console and our settings --

	float Viewsnaps::cvar( const char* name, float fallback ) const {
		float      value = fallback;
		const bool known = client( ).variable_value( name, value );

		return known && std::isfinite( value ) ? value : fallback;
	}

	// the player's own value of a cvar, whatever a snap has set.
	std::string Viewsnaps::own_text( const char* name, float fallback ) const {
		const std::string text = get< settings::HeldValues >( ).without( settings::HeldValues::viewsnap,
		                                                                 settings::held_kind_t::option, name );

		return text.empty( ) ? value_text( cvar( name, fallback ) ) : text;
	}

	// for as long as a snap is armed.
	void Viewsnaps::hold( const char* name, const std::string& text ) {
		settings::HeldValues&                held   = get< settings::HeldValues >( );
		const settings::HeldValues::change_t change = held.begin( settings::HeldValues::viewsnap,
		                                                          settings::held_kind_t::option, name );

		const std::string command = std::string{ name } + " " + text;
		const bool        sent    = game( ).run_command( command.c_str( ) );
		held.end( change, sent ? text : "" );
	}

	void Viewsnaps::write_setting( setting_id_t setting, const std::string& text ) {
		m_applying = true;
		config( ).set_text( setting, text.c_str( ) );
		m_applying = false;
	}

	std::uint32_t Viewsnaps::row_divider( ) const {
		const std::int32_t value = config( ).integer( m_divider );
		return value < 1 ? 1 : static_cast< std::uint32_t >( value );
	}

	// -- arming --

	void Viewsnaps::set_enabled( bool enabled ) {
		if( m_ready && !enabled )
			restore( );

		show( );
	}

	bool Viewsnaps::action( const char* name ) {
		if( !name )
			return false;

		const bool next     = std::strcmp( name, "next" ) == 0;
		const bool previous = std::strcmp( name, "prev" ) == 0;
		const bool reset    = std::strcmp( name, "reset" ) == 0;

		// recording only reads the view, so it works with viewsnaps off too.
		if( std::strcmp( name, "record" ) == 0 ) {
			record( );
			return true;
		}

		if( !next && !previous && !reset )
			return false;

		if( !on( ) ) {
			ui( ).toast( off_text );
			return true;
		}

		if( reset )
			restore( );
		else if( next )
			arm_next( );
		else if( m_armed > 0 && armed_in_route( ) )
			arm( static_cast< std::size_t >( m_armed ) - 1, false );

		return true;
	}

	void Viewsnaps::arm_next( ) {
		// a snap whose route is gone goes on with the first of the route in use.
		if( !armed_in_route( ) ) {
			arm( 0, false );
			return;
		}

		// past the last step the route is done: the mouse comes back, as srconfigs' last snap does.
		const std::size_t step = static_cast< std::size_t >( m_armed ) + 1;

		if( step >= m_route->m_steps.size( ) )
			restore( );
		else
			arm( step, false );
	}

	bool Viewsnaps::armed_in_route( ) const {
		const std::size_t steps = m_route ? m_route->m_steps.size( ) : 0;
		if( m_armed < 0 || static_cast< std::size_t >( m_armed ) >= steps )
			return false;

		return same_snap( m_route->m_steps[ static_cast< std::size_t >( m_armed ) ], m_step );
	}

	bool Viewsnaps::try_step( const snap_route_t& route, std::size_t step ) {
		if( !on( ) ) {
			ui( ).toast( off_text );
			return false;
		}

		if( bound_arm_key( ) == sdk::KEY_NONE ) {
			ui( ).toast( ( std::string{ unarmed_title } + ": " + no_key_text ).c_str( ) );
			return false;
		}

		if( !pick( route ) ) {
			ui( ).toast( "This route isn't for the map you're on." );
			return false;
		}

		return arm( step, false );
	}

	bool Viewsnaps::arm( std::size_t index, bool quiet ) {
		if( !on( ) || !m_ready )
			return false;

		if( !m_route || index >= m_route->m_steps.size( ) ) {
			if( !quiet )
				ui( ).toast( "No viewsnaps for this map" );

			return false;
		}

		if( !set_mouse( m_route->m_steps[ index ] ) )
			return false;

		m_armed = static_cast< std::int32_t >( index );

		// a load says so itself.
		if( !quiet )
			m_armed_by = armed_by_t::player;

		// the route is played through once its last snap was armed.
		if( index + 1 == m_route->m_steps.size( ) )
			m_played = true;

		show( );

		return true;
	}

	bool Viewsnaps::set_mouse( const snap_step_t& step ) {
		// work out what this step sets, from the player's own values.
		const float   own     = kept_value( own_text( "sensitivity", 3.0f ) );
		const float   own_yaw = kept_value( own_text( "m_yaw", default_turn ) );
		snap_values_t values;

		if( !snap_values( step, own, row_divider( ), values ) ) {
			ui( ).toast( "This snap can't be armed with your sensitivity.", toast_t::warning );
			return false;
		}

		// set it. the divider acts on the raw mouse read, which the game uses only with raw input.
		hold( "sensitivity", value_text( values.m_sensitivity ) );
		hold( "m_yaw", value_text( values.m_yaw ) );
		hold( "m_customaccel", "0" );
		hold( "m_rawinput", "1" );

		m_dividers = snap_dividers( step, values, own, own_yaw, config( ).toggle( m_auto_divider ) );
		get< MouseReads >( ).mouse( ).set_count_divider( m_dividers.m_x, m_dividers.m_y );

		// remember it, for the hint and the demos.
		m_step   = step;
		m_values = values;

		return true;
	}

	void Viewsnaps::restore( ) {
		const bool was_armed = m_armed >= 0;
		m_armed              = -1;

		get< settings::HeldValues >( ).release( settings::HeldValues::viewsnap );

		// every raw count is a game count again.
		m_dividers = { };

		if( was_armed )
			get< MouseReads >( ).mouse( ).set_count_divider( 1, 1 );

		show( );
	}

	// a snap holds the player's mouse until Arm next snap is past the last one, or Reset mouse. a load and Try snap arm
	// none for a player who has no key to go on with.
	std::int32_t Viewsnaps::bound_arm_key( ) const {
		return arm_key( game( ), get< custom_actions::CustomActions >( ).actions( ),
		                get< settings::FeatureSettings >( ).here( ) );
	}

	// -- the hint --

	const char* Viewsnaps::note( ) const {
		if( client( ).game_state( ).m_player.m_buttons & sdk::IN_ZOOM )
			return "Zoomed in: the snap lands off until you zoom out";

		if( cvar( "m_filter", 0.0f ) != 0.0f )
			return "Mouse smoothing is on: the snap may land a little off";

		return "";
	}

	hint_view_t Viewsnaps::make_hint( ) const {
		const bool wanted = on( ) && config( ).toggle( m_show_hint );

		hint_view_t view;

		// before the first snap: that there is one, how to arm it, and what the route says to do first.
		if( m_armed < 0 ) {
			const bool intro = m_route && !m_route->m_intro.empty( );
			const bool demo  = client( ).game_state( ).m_demo_playback;
			const bool offer = m_route && !m_route->m_steps.empty( ) && !m_played && !demo;

			view.m_shown = wanted && ( intro || offer );
			if( !view.m_shown )
				return view;

			if( intro ) {
				view.m_title = m_route->m_name.empty( ) ? "Viewsnap" : m_route->m_name;
				view.m_label = "Setup";
				view.m_move  = player_hint( m_route->m_intro );
			}
			else {
				view.m_title = "Viewsnap available";
				view.m_label = "Route";
				view.m_move  = m_route->m_name;
			}

			// the key, or that there is none.
			const std::int32_t code = bound_arm_key( );
			const char* const  name = code != sdk::KEY_NONE ? settings::key_display_name( code ) : nullptr;

			if( code == sdk::KEY_NONE )
				view.m_note = no_key_text;
			else if( name )
				view.m_key = name;

			return view;
		}

		view.m_shown = wanted;

		// armed, but its route is gone.
		if( !armed_in_route( ) ) {
			view.m_title = "Armed";
			view.m_label = "Reset";
			view.m_move  = "Reset mouse puts your mouse back";

			return view;
		}

		// the armed snap, and its place in the route.
		view.m_title = kind_label( m_step.m_kind );
		view.m_step  = static_cast< std::size_t >( m_armed ) + 1;
		view.m_steps = m_route->m_steps.size( );
		view.m_label = "Move";

		// a mini-snap is aimed by eye: its rough turn has a row of its own.
		if( m_step.m_kind == snap_kind_t::mini ) {
			view.m_move = player_hint( m_step.m_hint );
			view.m_aim  = mini_aim( m_step );
		}
		else
			view.m_move = player_hint( m_step.m_hint.empty( ) ? direction_hint( m_step ) : m_step.m_hint );

		view.m_lock = lock_hint( m_step );
		view.m_note = note( );

		return view;
	}

	void Viewsnaps::show( ) {
		hint_view_t view = make_hint( );
		if( same_hint( view, m_view ) )
			return;

		m_view = std::move( view );
		get< ViewsnapHud >( ).show( m_view );
	}

	// -- events --

	void Viewsnaps::setting_changed( setting_id_t setting ) {
		if( m_applying )
			return;

		// a snap armed for the old divider gets the new one, also when its route is gone.
		if( setting == m_auto_divider || setting == m_divider ) {
			if( m_ready && m_armed >= 0 )
				set_mouse( m_step );

			return;
		}

		// off, loads don't arm any more: what one armed is put back, and what the player armed stays.
		if( setting == m_auto_arm ) {
			const bool off     = !config( ).toggle( m_auto_arm );
			const bool by_load = m_armed >= 0 && m_armed_by != armed_by_t::player;

			if( off && by_load )
				restore( );

			show( );
			return;
		}

		if( setting == m_picks_setting ) {
			update_route( );
			return;
		}

		if( setting == m_show_hint ) {
			show( );
			return;
		}

		// an older config brought back: its routes join the files.
		if( setting == m_routes_setting ) {
			move_config_routes( );
			return;
		}

		pick_from_row( setting );
	}

	// a route may be for Practice only.
	void Viewsnaps::mode_changed( const mode_changed_event_t& ) {
		update_route( );
	}

	Viewsnaps::load_answer_t Viewsnaps::judge_load( ) const {
		// a demo's map load is no attempt, although the game may still be in challenge mode.
		const game_state_t& state = client( ).game_state( );

		if( !load_may_arm( state.m_challenge_mode && !state.m_demo_playback ) )
			return load_answer_t::not_challenge_mode;

		if( !config( ).toggle( m_auto_arm ) )
			return load_answer_t::switched_off;

		if( !m_route || !m_route->m_auto_arm )
			return load_answer_t::no_route;

		return bound_arm_key( ) != sdk::KEY_NONE ? load_answer_t::armed : load_answer_t::no_key;
	}

	bool Viewsnaps::arm_at_load( armed_by_t by ) {
		if( m_load_answer != load_answer_t::armed )
			return false;

		if( !arm( 0, true ) ) {
			m_load_answer = load_answer_t::failed;
			return false;
		}

		m_armed_by = by;
		return true;
	}

	// a challenge mode load arms its first snap here, while the game still loads, so the player's very
	// first counts are divided, and any the mouse made during the load. the level start may come after
	// the game first reads the mouse.
	void Viewsnaps::map_loaded( const map_loaded_event_t& ) {
		level_loads( );
	}

	void Viewsnaps::level_loads( ) {
		m_load_armed  = false;
		m_load_answer = load_answer_t::none;
		m_played      = false;
		update_route( );

		if( !on( ) || !m_ready )
			return;

		m_load_answer = judge_load( );

		// a snap that an earlier load armed was for that level. the player's own stays, unless loads arm here.
		const bool arms    = load_allowed( );
		const bool by_load = m_armed_by != armed_by_t::player;

		if( m_armed >= 0 && ( arms || by_load ) )
			restore( );

		m_load_armed = arm_at_load( armed_by_t::map_load );
	}

	void Viewsnaps::level_started( const level_start_event_t& ) {
		// a start kept on the map before is no start here.
		m_from_on = false;
		update_route( );

		// the map load armed already; the restart before this start left it alone. outside challenge mode a snap the
		// player armed stays until they reset it.
		const bool armed_at_load = m_load_armed;
		m_load_armed             = false;

		if( armed_at_load || !on( ) || !m_ready )
			return;

		m_load_answer = judge_load( );
		if( !load_allowed( ) )
			return;

		if( m_armed >= 0 )
			restore( );

		// the map load couldn't arm: viewsnaps came on with this level's rows, or there is no key, as the card says.
		arm_at_load( armed_by_t::level_start );
		show( );
	}

	void Viewsnaps::map_restarted( const restart_event_t& ) {
		disarm( );
	}

	void Viewsnaps::run_reset( const timer_reset_event_t& ) {
		disarm( );
	}

	// a challenge mode restart arms its first snap again at its map load, and is told only at the level
	// start that follows: that snap stays armed.
	void Viewsnaps::disarm( ) {
		if( m_armed >= 0 && !m_load_armed )
			restore( );
	}

	void Viewsnaps::console_ready( const frame_event_t& ) {
		events( ).remove_listener< frame_event_t >( member_callback< &Viewsnaps::console_ready >, this );
		m_ready = true;

		show( );
	}

	// -- what a demo says of them --

	void Viewsnaps::report( Report& report ) const {
		report_route( report );
		report_armed( report );
		report_hint( report );
	}

	// a route of the base set by its name; the player's own by its content only.
	void Viewsnaps::report_route( Report& report ) const {
		const bool  known = m_route != nullptr;
		const bool  base  = known && m_route->m_builtin;
		const char* word  = state_word( );

		if( on( ) )
			word = known ? "ready" : "no_route";

		const char* const own = known ? "own" : "none";

		// whether loads arm its first step, as the route and the row have it, and what the last load did.
		const bool arms = known && m_route->m_auto_arm && config( ).toggle( m_auto_arm );

		static constexpr const char* answers[]{ "none", "not_challenge_mode", "switched_off", "no_route",
		                                        "no_key", "failed", "armed" };

		report.state( "viewsnaps", word );
		report.value( "route", base ? m_route->m_name.c_str( ) : own );
		report.value( "digest", m_route_digest.c_str( ) );
		report.value( "steps", known ? static_cast< int >( m_route->m_steps.size( ) ) : 0 );
		report.value( "loads_arm", arms );
		report.value( "last_load", answers[ static_cast< std::size_t >( m_load_answer ) ] );
	}

	// the step in full, so a route of the player's own can be checked without its file.
	void Viewsnaps::report_armed( Report& report ) const {
		const char* word = "off";

		if( armed( ) && m_armed_by == armed_by_t::player )
			word = "by_player";
		else if( armed( ) )
			word = m_armed_by == armed_by_t::map_load ? "by_load" : "by_level_start";

		report.state( "viewsnap_armed", word );

		if( !armed( ) )
			return;

		report.value( "step", m_armed + 1 );
		report.value( "kind", kind_label( m_step.m_kind ) );

		// what the mouse has now.
		report.value( "divider_x", static_cast< int >( m_dividers.m_x ) );
		report.value( "divider_y", static_cast< int >( m_dividers.m_y ) );
		report.value( "auto_divider", config( ).toggle( m_auto_divider ) );
		report.value( "sensitivity", static_cast< double >( m_values.m_sensitivity ) );
		report.value( "yaw", static_cast< double >( m_values.m_yaw ) );

		// the turn it is for.
		report.value( "from_pitch", static_cast< double >( m_step.m_from_pitch ) );
		report.value( "from_yaw", static_cast< double >( m_step.m_from_yaw ) );
		report.value( "to_pitch", static_cast< double >( m_step.m_to_pitch ) );
		report.value( "to_yaw", static_cast< double >( m_step.m_to_yaw ) );
	}

	// the card's text may be the player's own, so only what kind it is.
	void Viewsnaps::report_hint( Report& report ) const {
		const char* card = m_route && !m_route->m_intro.empty( ) ? "setup" : "available";
		if( armed( ) )
			card = "step";

		const bool wanted = on( ) && config( ).toggle( m_show_hint );

		report.state( "viewsnap_hint", wanted ? "on" : "off" );
		report.value( "card", m_view.m_shown ? card : "none" );
	}
}
