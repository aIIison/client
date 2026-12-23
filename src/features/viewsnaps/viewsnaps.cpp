#include "viewsnaps.h"

#include "find_or_add.h"
#include "viewsnaps_base.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

// arming a map's snaps: the settings, the mouse values, the hint and the events they follow. Which
// routes a map has is in viewsnaps_sets.cpp.
namespace p2sr::viewsnaps {
	namespace {
		// the same hint as before: nothing to show again.
		bool same_hint( const hint_view_t& left, const hint_view_t& right ) {
			const bool same_step = left.m_shown == right.m_shown && left.m_step == right.m_step &&
			                       left.m_steps == right.m_steps;
			const bool same_top  = left.m_title == right.m_title && left.m_label == right.m_label;
			const bool same_rows = left.m_move == right.m_move && left.m_aim == right.m_aim &&
			                       left.m_lock == right.m_lock && left.m_note == right.m_note;

			return same_step && same_top && same_rows;
		}
	}

	const setting_info_t* rows( ) noexcept {
		static const setting_info_t infos[ row_count ]{
		    { auto_divider_setting, "client", section, "Auto count divider",
		      "Picks the count divider for each snap, so it fires after the same mouse movement your own sensitivity "
		      "needs to turn that far. Aiming between snaps is never divided. Off uses the Count divider.",
		      setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		    { divider_setting, "client", section, "Count divider",
		      "How far the mouse moves before the game sees one count while a snap is armed, in your mouse's counts. "
		      "Higher gives you more time to stop.",
		      setting_type_t::integer, static_cast< double >( default_divider ), 1.0,
		      static_cast< double >( max_divider ), nullptr },
		    { auto_arm_setting, "client", section, "Arm at a challenge mode load",
		      "Arms the map's first snap as a challenge mode map loads, before your first input. Off, press Arm next "
		      "snap yourself.",
		      setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		    { hint_setting, "client", section, "Show the snap hint",
		      "Shows the armed snap and which way to move the mouse on the HUD.", setting_type_t::toggle, 1.0, 0.0, 1.0,
		      nullptr },
		    { saved_setting, "client", section, "Saved mouse values", "", setting_type_t::text, 0.0, 0.0, 0.0, "",
		      nullptr, 0, setting_store_t::state },
		    { routes_setting, "client", section, "Your viewsnap routes", "", setting_type_t::text, 0.0, 0.0, 0.0, "[]",
		      nullptr, 0, setting_store_t::state },
		    { picks_setting, "client", section, "The viewsnap route picked for each map", "", setting_type_t::text, 0.0,
		      0.0, 0.0, "", nullptr, 0, setting_store_t::state },
		};

		return infos;
	}

	// -- set-up --

	Viewsnaps::~Viewsnaps( ) {
		remove( );
	}

	bool Viewsnaps::install( const sources_t& sources ) {
		remove( );

		if( !sources.m_events || !sources.m_config || !sources.m_run || !sources.m_cvar || !sources.m_where )
			return false;

		m_sources = sources;

		read_sets( );

		const bool settings_added = add_settings( );
		m_installed               = true;

		// what older versions kept elsewhere moves to its place, then each map's route row can show it.
		move_config_routes( );
		migrate_choices( );
		add_route_rows( );

		return settings_added && listen( );
	}

	bool Viewsnaps::add_settings( ) {
		// in the order of rows( ).
		setting_id_t* const ids[]{ &m_auto_divider,  &m_divider,        &m_auto_arm,     &m_show_hint,
		                           &m_saved_setting, &m_routes_setting, &m_picks_setting };
		static_assert( std::size( ids ) == row_count, "one id for each row" );

		const setting_info_t* infos     = rows( );
		bool                  all_added = true;

		for( std::size_t index = 0; index < row_count; ++index ) {
			*ids[ index ] = find_or_add( *m_sources.m_config, infos[ index ] );
			all_added     = all_added && *ids[ index ] != invalid_setting;
		}

		// the base set's online update row sits under the feature's own, before the maps' route rows.
		base_updates_enabled( *m_sources.m_config );
		return all_added;
	}

	bool Viewsnaps::listen( ) {
		Events& events = *m_sources.m_events;

		return m_sources.m_config->add_listener( member_callback< &Viewsnaps::setting_changed >, this ) &&
		       events.add_listener< map_loaded_event_t >( member_callback< &Viewsnaps::map_loaded >, this ) &&
		       events.add_listener< level_start_event_t >( member_callback< &Viewsnaps::level_started >, this ) &&
		       events.add_listener< restart_event_t >( member_callback< &Viewsnaps::map_restarted >, this ) &&
		       events.add_listener< timer_reset_event_t >( member_callback< &Viewsnaps::run_reset >, this ) &&
		       events.add_listener< frame_event_t >( member_callback< &Viewsnaps::first_frame >, this );
	}

	void Viewsnaps::remove( ) {
		if( !m_installed )
			return;

		m_sources.m_config->remove_listener( member_callback< &Viewsnaps::setting_changed >, this );
		m_sources.m_events->remove_listeners( this );
		m_installed   = false;
		m_ready       = false;
		m_load_armed  = false;
		m_put_back_on = false;

		// the routes, and everything that points into them.
		m_routes.clear( );
		m_base.clear( );
		m_user.clear( );
		m_user_maps.clear( );
		m_route_rows.clear( );
		m_route    = nullptr;
		m_armed    = -1;
		m_editing  = -1;
		m_recorded = -1;
		m_from_on  = false;
	}

	// -- the game's console and our settings --

	bool Viewsnaps::run( const std::string& command ) const {
		return m_sources.m_run( m_sources.m_context, command.c_str( ) );
	}

	float Viewsnaps::cvar( const char* name, float fallback ) const {
		float      value = fallback;
		const bool known = m_sources.m_cvar( m_sources.m_context, name, value );

		return known && std::isfinite( value ) ? value : fallback;
	}

	std::string Viewsnaps::cvar_text( const char* name, float fallback ) const {
		std::string text;

		// the engine's own text, when it is a number.
		if( m_sources.m_cvar_text && m_sources.m_cvar_text( m_sources.m_context, name, text ) &&
		    number_text( text.c_str( ) ) )
			return text;

		return kept_text( nullptr, cvar( name, fallback ) );
	}

	void Viewsnaps::toast( const char* text, bool warning ) const {
		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, text, warning );
	}

	void Viewsnaps::write_setting( setting_id_t setting, const std::string& text ) {
		m_applying = true;
		m_sources.m_config->set_text( setting, text.c_str( ) );
		m_applying = false;
	}

	std::uint32_t Viewsnaps::row_divider( ) const {
		const std::int32_t value = m_sources.m_config->integer( m_divider );
		return value < 1 ? 1 : static_cast< std::uint32_t >( value );
	}

	// -- arming --

	void Viewsnaps::set_enabled( bool enabled ) {
		if( enabled == m_enabled )
			return;

		m_enabled = enabled;

		if( m_ready && !enabled )
			restore( );

		show( );
	}

	bool Viewsnaps::action( const char* name ) {
		if( !name )
			return false;

		const bool next  = std::strcmp( name, "next" ) == 0;
		const bool prev  = std::strcmp( name, "prev" ) == 0;
		const bool reset = std::strcmp( name, "reset" ) == 0;

		// recording only reads the view, so it works with viewsnaps off too.
		if( std::strcmp( name, "record" ) == 0 ) {
			record( );
			return true;
		}

		if( !next && !prev && !reset )
			return false;

		if( !m_enabled ) {
			toast( "Viewsnaps are off: turn them on in Session settings, under Run.", false );
			return true;
		}

		if( reset )
			restore( );
		else if( next )
			arm_next( );
		else if( m_armed > 0 )
			arm( static_cast< std::size_t >( m_armed ) - 1, false );

		return true;
	}

	void Viewsnaps::arm_next( ) {
		const std::size_t step = m_armed >= 0 ? static_cast< std::size_t >( m_armed ) + 1 : 0;

		// past the last step the route is done: the mouse comes back, as srconfigs' last snap does.
		if( m_armed >= 0 && m_route && step >= m_route->m_steps.size( ) )
			restore( );
		else
			arm( step, false );
	}

	bool Viewsnaps::try_step( const snap_route_t& route, std::size_t step ) {
		if( !m_enabled ) {
			toast( "Viewsnaps are off: turn them on in Session settings, under Run.", false );
			return false;
		}

		if( !pick( route ) ) {
			toast( "This route isn't for the map you're on.", false );
			return false;
		}

		return arm( step, false );
	}

	bool Viewsnaps::arm( std::size_t index, bool quiet ) {
		if( !m_enabled || !m_ready )
			return false;

		if( !m_route || index >= m_route->m_steps.size( ) ) {
			if( !quiet )
				toast( "No viewsnaps for this map", false );

			return false;
		}

		if( !m_sources.m_set_divider ) {
			toast( "Viewsnaps need the client's raw mouse read, which this system doesn't have yet.", true );
			return false;
		}

		// keep the player's own values, unless a snap armed before this one did.
		if( !m_saved_on )
			save_mouse( );

		// work out what this step sets.
		const snap_step_t& step = m_route->m_steps[ index ];
		const float        own  = kept_value( m_saved.m_sensitivity );
		snap_values_t      values;

		if( !snap_values( step, own, row_divider( ), values ) ) {
			toast( "This snap can't be armed with your sensitivity.", true );
			return false;
		}

		// set it. the divider acts on the raw mouse read, which the game uses only with raw input.
		run( value_command( "sensitivity", values.m_sensitivity ) );
		run( value_command( "m_yaw", values.m_yaw ) );
		run( "m_customaccel 0" );
		run( "m_rawinput 1" );

		m_dividers = snap_dividers( step, values, own, kept_value( m_saved.m_yaw ),
		                            m_sources.m_config->toggle( m_auto_divider ) );
		m_sources.m_set_divider( m_sources.m_context, m_dividers.m_x, m_dividers.m_y );

		// remember it, for the hint and the console.
		m_armed     = static_cast< std::int32_t >( index );
		m_from_load = false;
		m_step      = step;
		m_values    = values;
		show( );

		return true;
	}

	saved_mouse_t Viewsnaps::live_mouse( ) const {
		saved_mouse_t live;
		live.m_sensitivity = cvar_text( "sensitivity", 3.0f );
		live.m_yaw         = cvar_text( "m_yaw", default_turn );
		live.m_customaccel = cvar_text( "m_customaccel", 0.0f );
		live.m_rawinput    = cvar_text( "m_rawinput", 1.0f );

		return live;
	}

	// the console runs a restore's commands later. a load that puts the mouse back at its level end
	// and arms at its map load still reads the snap's values: the player's are then the ones queued.
	bool Viewsnaps::put_back_queued( const saved_mouse_t& live ) const {
		return m_put_back_on && kept_value( live.m_sensitivity ) == m_values.m_sensitivity &&
		       kept_value( live.m_yaw ) == m_values.m_yaw;
	}

	void Viewsnaps::save_mouse( ) {
		const saved_mouse_t live = live_mouse( );

		m_saved       = put_back_queued( live ) ? m_put_back : live;
		m_put_back_on = false;
		m_saved_on    = true;

		// into the config too, so they survive a crash.
		write_setting( m_saved_setting, saved_text( m_saved ) );
	}

	void Viewsnaps::add_held( player_cvars_t& held ) const {
		if( !m_saved_on && !put_back_queued( live_mouse( ) ) )
			return;

		const saved_mouse_t& own = m_saved_on ? m_saved : m_put_back;

		held.push_back( { "sensitivity", own.m_sensitivity } );
		held.push_back( { "m_yaw", own.m_yaw } );
		held.push_back( { "m_customaccel", own.m_customaccel } );

		if( !own.m_rawinput.empty( ) )
			held.push_back( { "m_rawinput", own.m_rawinput } );
	}

	void Viewsnaps::restore( ) {
		const bool was_armed = m_armed >= 0;
		m_armed              = -1;

		if( m_saved_on ) {
			m_put_back    = m_saved;
			m_put_back_on = true;

			// verbatim: the engine keeps exactly the text it had.
			run( "sensitivity " + m_saved.m_sensitivity );
			run( "m_yaw " + m_saved.m_yaw );
			run( "m_customaccel " + m_saved.m_customaccel );

			if( !m_saved.m_rawinput.empty( ) )
				run( "m_rawinput " + m_saved.m_rawinput );

			// nothing is left for a crash to put back.
			m_saved_on = false;
			write_setting( m_saved_setting, "" );
		}

		// every raw count is a game count again.
		m_dividers = { };

		if( was_armed && m_sources.m_set_divider )
			m_sources.m_set_divider( m_sources.m_context, 1, 1 );

		show( );
	}

	void Viewsnaps::shutdown( ) {
		if( !m_ready )
			return;

		// the game's own config keeps the player's values, not a snap's.
		restore( );
	}

	// -- the hint --

	const char* Viewsnaps::note( ) const {
		if( m_sources.m_zoomed && m_sources.m_zoomed( m_sources.m_context ) )
			return "Zoomed in: the snap lands off until you zoom out";

		if( cvar( "m_filter", 0.0f ) != 0.0f )
			return "Mouse smoothing is on: the snap may land a little off";

		return "";
	}

	hint_view_t Viewsnaps::make_hint( ) const {
		const bool intro = m_route && !m_route->m_intro.empty( );
		const bool on    = m_enabled && m_installed && m_sources.m_config->toggle( m_show_hint );

		hint_view_t view;
		view.m_shown = on && ( m_armed >= 0 || intro );

		// before the first snap: what the route says to do.
		if( m_armed < 0 ) {
			if( intro ) {
				view.m_title = m_route->m_name.empty( ) ? "Viewsnap" : m_route->m_name;
				view.m_label = "Setup";
				view.m_move  = player_hint( m_route->m_intro );
			}

			return view;
		}

		// armed, but its route is gone (another map, or an edit).
		if( !m_route || static_cast< std::size_t >( m_armed ) >= m_route->m_steps.size( ) ) {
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
		else {
			view.m_move = player_hint( m_step.m_hint.empty( ) ? direction_hint( m_step ) : m_step.m_hint );
		}

		view.m_lock = lock_hint( m_step );
		view.m_note = note( );

		return view;
	}

	void Viewsnaps::show( ) {
		hint_view_t view = make_hint( );
		if( same_hint( view, m_view ) )
			return;

		m_view = std::move( view );

		if( m_sources.m_hint )
			m_sources.m_hint( m_sources.m_context, m_view );
	}

	// -- events --

	void Viewsnaps::setting_changed( setting_id_t setting ) {
		if( m_applying || !m_installed )
			return;

		// a snap armed for the old divider arms again with the new one.
		if( setting == m_auto_divider || setting == m_divider ) {
			if( m_ready && m_armed >= 0 )
				arm( static_cast< std::size_t >( m_armed ), true );

			return;
		}

		if( setting == m_picks_setting ) {
			find_route( );
			show( );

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

	bool Viewsnaps::load_arms( ) const {
		settings::here_t here;
		bool             challenge{ };
		std::string      category;
		m_sources.m_where( m_sources.m_context, here, challenge, category );

		return load_may_arm( challenge ) && m_sources.m_config->toggle( m_auto_arm );
	}

	// a challenge mode load arms its first snap here, while the game still loads, so the player's very
	// first counts are divided, and any the mouse made during the load. the level start may come after
	// the game first reads the mouse.
	void Viewsnaps::map_loaded( const map_loaded_event_t& ) {
		m_load_armed = false;

		if( !m_enabled || !m_ready || !load_arms( ) )
			return;

		find_route( );

		if( m_armed >= 0 )
			restore( );

		m_load_armed = m_route && m_route->m_auto_arm && arm( 0, true );
		m_from_load  = m_load_armed;
	}

	void Viewsnaps::level_started( const level_start_event_t& ) {
		// a start kept on the map before is no start here.
		if( m_from_on ) {
			m_from_on = false;
			tell_changed( );
		}

		find_route( );

		// the map load armed already; the restart before this start left it alone. a snap still armed
		// outside challenge mode stays until the player resets it.
		const bool armed_at_load = m_load_armed;
		m_load_armed             = false;

		if( armed_at_load || !m_enabled || !m_ready || !load_arms( ) ) {
			show( );
			return;
		}

		// the map load couldn't arm (viewsnaps came on with this level's rows): the start arms.
		if( m_armed >= 0 )
			restore( );

		if( m_route && m_route->m_auto_arm )
			arm( 0, true );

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

	void Viewsnaps::first_frame( const frame_event_t& ) {
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &Viewsnaps::first_frame >, this );
		m_ready = true;

		// a game that closed while armed (a crash) gets the player's values back.
		if( parse_saved( m_sources.m_config->text( m_saved_setting ), m_saved ) ) {
			m_saved_on = true;
			m_armed    = 0;
			restore( );
			toast( "Your mouse values are back from before the game closed with a snap armed.", false );
		}

		show( );
	}

	// -- p2sr_viewsnap --

	void Viewsnaps::command( int count, const char* const* arguments, print_fn_t print, void* context ) {
		const char* what = count > 1 ? arguments[ 1 ] : "status";

		if( std::strcmp( what, "arm" ) == 0 && count > 2 ) {
			const long step  = std::strtol( arguments[ 2 ], nullptr, 10 );
			const bool armed = step >= 1 && arm( static_cast< std::size_t >( step - 1 ), false );

			char line[ 512 ];
			std::snprintf( line, sizeof( line ), "[p2sr] viewsnap: arm %ld %s", step, armed ? "armed" : "refused" );
			print( context, line );
		}
		else if( std::strcmp( what, "divide" ) == 0 && count > 3 ) {
			divide_command( count, arguments, print, context );
		}
		else {
			print_status( print, context );
		}
	}

	void Viewsnaps::divide_command( int count, const char* const* arguments, print_fn_t print, void* context ) const {
		// pairs of raw x and y, one read each.
		std::int32_t raw[ most_divide_reads * 2 ]{ };
		std::int32_t game[ most_divide_reads * 2 ]{ };

		const std::size_t reads = std::min( static_cast< std::size_t >( count - 2 ) / 2, most_divide_reads );
		for( std::size_t index = 0; index < reads * 2; ++index )
			raw[ index ] = static_cast< std::int32_t >( std::strtol( arguments[ 2 + index ], nullptr, 10 ) );

		if( !m_sources.m_divide || !m_sources.m_divide( m_sources.m_context, raw, reads, game ) ) {
			print( context, "[p2sr] viewsnap: divide: no count divider here" );
			return;
		}

		// what went in, and the game counts that came out in all.
		std::string  text = "[p2sr] viewsnap: divide raw";
		std::int64_t game_x{ };
		std::int64_t game_y{ };

		for( std::size_t read = 0; read < reads; ++read ) {
			text += " " + std::to_string( raw[ read * 2 ] ) + " " + std::to_string( raw[ read * 2 + 1 ] );
			game_x += game[ read * 2 ];
			game_y += game[ read * 2 + 1 ];
		}

		text += " game " + std::to_string( game_x ) + " " + std::to_string( game_y );
		print( context, text.c_str( ) );

		if( m_armed < 0 )
			return;

		// where should the armed step land? a locked axis stays where it starts.
		const view_t from{ clamp_pitch( m_step.m_from_pitch ), wrap_yaw( m_step.m_from_yaw ) };
		const view_t turn = step_turn( m_step );
		const view_t target{ clamp_pitch( from.m_pitch + turn.m_pitch ), wrap_yaw( from.m_yaw + turn.m_yaw ) };

		// turn the view as the game does, a read at a time.
		view_t after = from;

		for( std::size_t read = 0; read < reads; ++read )
			after = apply_counts( after, m_values, game[ read * 2 ], game[ read * 2 + 1 ] );

		const bool lands = std::fabs( after.m_pitch - target.m_pitch ) < 0.001f &&
		                   std::fabs( wrap_yaw( after.m_yaw - target.m_yaw ) ) < 0.001f;

		// a turn or set sensitivity step has no target to miss.
		const char* verdict = lands || !kind_locks( m_step.m_kind ) ? "lands" : "misses";

		char line[ 512 ];
		std::snprintf( line, sizeof( line ), "[p2sr] viewsnap: view %.4f %.4f target %.4f %.4f %s (%.9g %.9g)",
		               after.m_pitch, after.m_yaw, target.m_pitch, target.m_yaw, verdict, after.m_pitch, after.m_yaw );
		print( context, line );
	}

	void Viewsnaps::print_status( print_fn_t print, void* context ) const {
		const bool        armed       = m_armed >= 0;
		const std::string sensitivity = cvar_text( "sensitivity", 0.0f );
		const std::string yaw         = cvar_text( "m_yaw", 0.0f );
		const char*       route       = m_route ? m_route->m_name.c_str( ) : "none";
		const std::size_t steps       = m_route ? m_route->m_steps.size( ) : 0;
		const std::string saved       = m_saved_on ? saved_text( m_saved ) : "none";

		// what the armed step turns, and the rows.
		const int   counts_x     = armed ? m_values.m_counts_x : 0;
		const int   counts_y     = armed ? m_values.m_counts_y : 0;
		const char* state        = m_enabled ? "on" : "off";
		const char* auto_divider = m_sources.m_config->toggle( m_auto_divider ) ? "on" : "off";
		const char* at_load      = armed && m_from_load ? ", armed at the map load" : "";

		char line[ 512 ];
		std::snprintf( line, sizeof( line ),
		               "[p2sr] viewsnap: %s, %zu routes, route %s, armed %d of %zu, needs %d %d counts, "
		               "sensitivity %s m_yaw %s, saved %s, divider %u %u, auto %s%s",
		               state, m_routes.size( ), route, m_armed + 1, steps, counts_x, counts_y, sensitivity.c_str( ),
		               yaw.c_str( ), saved.c_str( ), static_cast< unsigned >( m_dividers.m_x ),
		               static_cast< unsigned >( m_dividers.m_y ), auto_divider, at_load );
		print( context, line );
	}
}
