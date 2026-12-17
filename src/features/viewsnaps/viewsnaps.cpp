#include "viewsnaps.h"

#include "files.h"
#include "srconfigs_routes.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace p2sr::viewsnaps {
	namespace {
		constexpr setting_choice_t crazy_box_choices[]{
		    { "easy", "Easy" },
		    { "hard", "Hard" },
		    { "cm", "Challenge mode" },
		};
		constexpr setting_choice_t secret_panel_choices[]{
		    { "waffle", "Waffle" },
		    { "pancake", "Pancake" },
		    { "syrup", "Syrup" },
		};

		bool same_float( float left, float right ) noexcept {
			return std::fabs( left - right ) <= 1e-6f * std::fmax( 1.0f, std::fabs( right ) );
		}
	}

	const setting_info_t* rows( ) noexcept {
		static const setting_info_t infos[ row_count ]{
		    { on_load_setting, "client", section, "Arm the first snap at a load",
		      "Arms a map's first snap as it loads, in Practice mode and in challenge mode. A fullgame run never arms on its own: press Arm next snap.", setting_type_t::toggle, 1.0, 0.0,
		      1.0, nullptr },
		    { divider_setting, "client", section, "Count divider",
		      "How far the mouse moves before the game sees one count while a snap is armed, in your mouse's counts. Higher gives you more time to stop.", setting_type_t::integer,
		      static_cast< double >( default_divider ), 1.0, static_cast< double >( max_divider ), nullptr },
		    { auto_divider_setting, "client", section, "Auto count divider",
		      "Keeps the count divider on all the time and raises your sensitivity to match, so aiming feels the same and snaps never change the divider. Off puts your sensitivity back.",
		      setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr },
		    { hint_setting, "client", section, "Show the snap hint", "Shows the armed snap and which way to move the mouse on the HUD.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		    { crazy_box_setting, "client", section, "Crazy Box route", "Which of the Crazy Box snap routes the map arms.", setting_type_t::choice, 0.0, 0.0, 0.0, "easy", crazy_box_choices,
		      std::size( crazy_box_choices ) },
		    { secret_panel_setting, "client", section, "Secret Panel route", "Which of the Secret Panel snap routes the map arms.", setting_type_t::choice, 0.0, 0.0, 0.0, "waffle",
		      secret_panel_choices, std::size( secret_panel_choices ) },
		    { saved_setting, "client", section, "Saved mouse values", "", setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0 },
		    { auto_state_setting, "client", section, "Auto count divider state", "", setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0 },
		    { routes_setting, "client", section, "Your viewsnap routes", "", setting_type_t::text, 0.0, 0.0, 0.0, "[]", nullptr, 0 },
		};
		return infos;
	}

	Viewsnaps::~Viewsnaps( ) {
		remove( );
	}

	setting_id_t Viewsnaps::find_or_add( const setting_info_t& info ) {
		Config&            config  = *m_sources.m_config;
		const setting_id_t setting = config.find( info.m_name );
		return setting != invalid_setting ? setting : config.add( info );
	}

	bool Viewsnaps::install( const sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_config || !sources.m_run || !sources.m_cvar || !sources.m_mode || !sources.m_where )
			return false;

		m_sources = sources;
		std::string text;
		if( sources.m_routes_file && read_file( sources.m_routes_file, text ) )
			m_routes = parse_srconfigs_routes( text );

		setting_id_t* const ids[]{ &m_on_load, &m_divider, &m_auto_divider, &m_show_hint, &m_crazy_box, &m_secret_panel, &m_saved_setting, &m_auto_setting, &m_routes_setting };
		static_assert( std::size( ids ) == row_count, "one id for each row" );
		const setting_info_t* infos = rows( );
		for( std::size_t index = 0; index < row_count; ++index )
			*ids[ index ] = find_or_add( infos[ index ] );

		bool ok = true;
		for( const setting_id_t setting : { m_on_load, m_divider, m_auto_divider, m_show_hint, m_crazy_box, m_secret_panel, m_saved_setting, m_auto_setting, m_routes_setting } )
			ok = ok && setting != invalid_setting;
		if( m_routes_setting != invalid_setting )
			m_player = parse_routes( m_sources.m_config->text( m_routes_setting ) );
		ok = ok && m_sources.m_config->add_listener( &on_setting, this ) && m_sources.m_events->add_listener< level_start_event_t >( &on_level_start, this ) &&
		     m_sources.m_events->add_listener< frame_event_t >( &on_first_frame, this );
		m_installed = true;
		return ok;
	}

	void Viewsnaps::remove( ) {
		if( !m_installed )
			return;

		m_sources.m_config->remove_listener( &on_setting, this );
		m_sources.m_events->remove_listeners( this );
		m_installed = false;
		m_ready     = false;
		m_routes.clear( );
		m_player.clear( );
		m_route   = nullptr;
		m_armed   = -1;
		m_editing = -1;
		m_from_on = false;
	}

	bool Viewsnaps::run( const std::string& command ) const {
		return m_sources.m_run( m_sources.m_context, command.c_str( ) );
	}

	float Viewsnaps::cvar( const char* name, float fallback ) const {
		float value = fallback;
		return m_sources.m_cvar( m_sources.m_context, name, value ) && std::isfinite( value ) ? value : fallback;
	}

	void Viewsnaps::toast( const char* text, bool warning ) const {
		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, text, warning );
	}

	std::uint32_t Viewsnaps::row_divider( ) const {
		const std::int32_t value = m_sources.m_config->integer( m_divider );
		return value < 1 ? 1 : static_cast< std::uint32_t >( value );
	}

	const char* Viewsnaps::picked( const std::string& choice ) const {
		if( equal_without_case( choice, crazy_box_setting ) )
			return m_sources.m_config->text( m_crazy_box );
		if( equal_without_case( choice, secret_panel_setting ) )
			return m_sources.m_config->text( m_secret_panel );
		return nullptr;
	}

	void Viewsnaps::find_route( ) {
		settings::here_t here;
		bool             challenge{ };
		std::string      category;
		m_sources.m_where( m_sources.m_context, here, challenge, category );
		const pick_fn_t pick = []( void* context, const std::string& choice ) {
			return static_cast< const Viewsnaps* >( context )->picked( choice );
		};
		m_route = route_for( m_player, here, category, pick, this );
		if( !m_route )
			m_route = route_for( m_routes, here, category, pick, this );
	}

	void Viewsnaps::set_enabled( bool enabled ) {
		if( enabled == m_enabled )
			return;

		m_enabled = enabled;
		if( m_ready ) {
			if( !enabled )
				restore( );
			apply_auto( enabled && m_sources.m_config->toggle( m_auto_divider ) );
		}
		show( );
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
		// the divider acts on the raw mouse read, which the game uses only with raw input.
		if( cvar( "m_rawinput", 1.0f ) == 0.0f ) {
			toast( "Viewsnaps need Raw input: turn it on in Settings, Controls, Mouse.", true );
			return false;
		}

		if( !m_saved_on ) {
			m_saved    = { cvar( "sensitivity", 3.0f ), cvar( "m_yaw", default_turn ), static_cast< std::int32_t >( cvar( "m_customaccel", 0.0f ) ) };
			m_saved_on = true;
			m_applying = true;
			m_sources.m_config->set_text( m_saved_setting, saved_text( m_saved ).c_str( ) );
			m_sources.m_config->save( );
			m_applying = false;
		}

		const snap_step_t& step  = m_route->m_steps[ index ];
		const float        own   = m_auto_on ? m_auto.m_sensitivity : m_saved.m_sensitivity;
		const float        pitch = std::fabs( cvar( "m_pitch", default_turn ) );
		snap_values_t      values;
		if( !snap_values( step, own, m_auto_on ? m_auto.m_divider : row_divider( ), values, pitch > 0.0f ? pitch : default_turn ) ) {
			toast( "This snap can't be armed with your sensitivity.", true );
			return false;
		}

		run( value_command( "sensitivity", values.m_sensitivity ) );
		run( value_command( "m_yaw", values.m_yaw ) );
		run( "m_customaccel 0" );
		// the auto count divider stands: snaps keep it.
		if( !m_auto_on )
			m_sources.m_set_divider( m_sources.m_context, values.m_divider );

		m_armed      = static_cast< std::int32_t >( index );
		m_step       = step;
		m_values     = values;
		m_pitch_turn = pitch > 0.0f ? pitch : default_turn;
		if( cvar( "m_filter", 0.0f ) != 0.0f )
			toast( "Mouse smoothing (m_filter) is on, so the snap may land a little off.", true );
		if( m_sources.m_zoomed && m_sources.m_zoomed( m_sources.m_context ) )
			toast( "You're zoomed in, which turns the view less: the snap lands off until you zoom out.", true );
		show( );
		return true;
	}

	void Viewsnaps::restore( ) {
		const bool was_armed = m_armed >= 0;
		m_armed              = -1;
		if( m_saved_on ) {
			run( value_command( "sensitivity", m_saved.m_sensitivity ) );
			run( value_command( "m_yaw", m_saved.m_yaw ) );
			run( "m_customaccel " + std::to_string( m_saved.m_customaccel ) );
			m_saved_on = false;
			m_applying = true;
			m_sources.m_config->set_text( m_saved_setting, "" );
			m_sources.m_config->save( );
			m_applying = false;
		}
		if( was_armed && !m_auto_on && m_sources.m_set_divider )
			m_sources.m_set_divider( m_sources.m_context, 1 );
		show( );
	}

	void Viewsnaps::apply_auto( bool on ) {
		if( !m_sources.m_set_standing || ( !on && !m_auto_on ) )
			return;

		if( on ) {
			const float own = m_auto_on ? m_auto.m_sensitivity : cvar( "sensitivity", 3.0f );
			m_auto          = { own, auto_divider( own, row_divider( ) ) };
			m_auto_on       = true;
			m_sources.m_set_standing( m_sources.m_context, m_auto.m_divider );
			run( value_command( "sensitivity", static_cast< double >( own ) * m_auto.m_divider ) );
		} else {
			m_auto_on = false;
			m_sources.m_set_standing( m_sources.m_context, 1 );
			run( value_command( "sensitivity", m_auto.m_sensitivity ) );
		}
		m_applying = true;
		m_sources.m_config->set_text( m_auto_setting, m_auto_on ? auto_text( m_auto ).c_str( ) : "" );
		m_sources.m_config->save( );
		m_applying = false;
	}

	void Viewsnaps::sensitivity_changed( float value ) {
		// while armed the snap's sensitivity stands; Reset mouse puts back the saved one.
		if( !m_auto_on || m_armed >= 0 || !std::isfinite( value ) || value <= 0.0f || same_float( value, m_auto.m_sensitivity * static_cast< float >( m_auto.m_divider ) ) )
			return;

		m_auto.m_sensitivity = value;
		apply_auto( true );
	}

	bool Viewsnaps::action( const char* name ) {
		if( !name )
			return false;

		const bool next  = std::strcmp( name, "next" ) == 0;
		const bool prev  = std::strcmp( name, "prev" ) == 0;
		const bool reset = std::strcmp( name, "reset" ) == 0;
		if( std::strcmp( name, "record" ) == 0 ) {
			record( );
			return true;
		}
		if( !next && !prev && !reset )
			return false;
		if( !m_enabled ) {
			toast( "Viewsnaps are off: turn them on in Settings, Practice, Viewsnaps.", false );
			return true;
		}

		if( reset ) {
			restore( );
		} else if( next ) {
			// past the last step the route is done: the mouse comes back, as srconfigs' last snap does.
			if( m_armed >= 0 && m_route && static_cast< std::size_t >( m_armed ) + 1 >= m_route->m_steps.size( ) )
				restore( );
			else
				arm( m_armed >= 0 ? static_cast< std::size_t >( m_armed ) + 1 : 0, false );
		} else if( m_armed > 0 ) {
			arm( static_cast< std::size_t >( m_armed ) - 1, false );
		}
		return true;
	}

	void Viewsnaps::shutdown( ) {
		if( !m_ready )
			return;

		// the game's own config keeps the player's values, not a snap's.
		restore( );
		if( m_auto_on ) {
			m_sources.m_set_standing( m_sources.m_context, 1 );
			run( value_command( "sensitivity", m_auto.m_sensitivity ) );
		}
	}

	void Viewsnaps::show( ) {
		hint_view_t view;
		const bool  intro = m_route && !m_route->m_intro.empty( );
		view.m_shown      = m_enabled && m_installed && m_sources.m_config->toggle( m_show_hint ) && ( m_armed >= 0 || intro );
		view.m_route      = m_route && !m_route->m_name.empty( ) ? m_route->m_name : "Viewsnap";
		if( m_armed >= 0 && m_route && static_cast< std::size_t >( m_armed ) < m_route->m_steps.size( ) ) {
			view.m_step = step_label( static_cast< std::size_t >( m_armed ), m_route->m_steps.size( ) );
			view.m_hint = player_hint( m_step.m_hint.empty( ) ? direction_hint( m_step ) : m_step.m_hint );
		} else if( m_armed >= 0 ) {
			view.m_step = "Armed";
			view.m_hint = "Reset mouse puts your mouse back";
		} else if( intro ) {
			view.m_hint = player_hint( m_route->m_intro );
		}

		const bool changed = view.m_shown != m_view.m_shown || view.m_route != m_view.m_route || view.m_step != m_view.m_step || view.m_hint != m_view.m_hint;
		m_view             = std::move( view );
		if( changed && m_sources.m_hint )
			m_sources.m_hint( m_sources.m_context, m_view );
	}

	void Viewsnaps::on_setting( void* context, setting_id_t setting ) {
		auto& self = *static_cast< Viewsnaps* >( context );
		if( self.m_applying || !self.m_installed )
			return;

		Config& config = *self.m_sources.m_config;
		if( setting == self.m_auto_divider || ( setting == self.m_divider && self.m_auto_on ) ) {
			if( !self.m_ready )
				return;
			// a snap armed for the old divider is put back first.
			self.restore( );
			self.apply_auto( self.m_enabled && config.toggle( self.m_auto_divider ) );
		} else if( setting == self.m_crazy_box || setting == self.m_secret_panel ) {
			self.find_route( );
			self.show( );
		} else if( setting == self.m_show_hint ) {
			self.show( );
		} else if( setting == self.m_routes_setting ) {
			// a reset or an import: the list as the config has it now.
			self.m_player = parse_routes( config.text( self.m_routes_setting ) );
			self.find_route( );
			self.show( );
			if( self.m_changed )
				self.m_changed( self.m_changed_context );
		}
	}

	void Viewsnaps::on_level_start( void* context, const level_start_event_t& ) {
		auto& self = *static_cast< Viewsnaps* >( context );
		// a start kept on the map before is no start here.
		if( self.m_from_on ) {
			self.m_from_on = false;
			if( self.m_changed )
				self.m_changed( self.m_changed_context );
		}
		self.find_route( );
		if( !self.m_enabled || !self.m_ready ) {
			self.show( );
			return;
		}

		settings::here_t here;
		bool             challenge{ };
		std::string      category;
		self.m_sources.m_where( self.m_sources.m_context, here, challenge, category );
		// a fullgame run changes nothing on its own: a snap still armed stays
		// until the player resets it.
		if( !load_may_arm( self.m_sources.m_mode( self.m_sources.m_context ), challenge ) ) {
			self.show( );
			return;
		}

		if( self.m_armed >= 0 )
			self.restore( );
		if( self.m_route && self.m_route->m_auto_arm && self.m_sources.m_config->toggle( self.m_on_load ) )
			self.arm( 0, true );
		self.show( );
	}

	void Viewsnaps::on_first_frame( void* context, const frame_event_t& ) {
		auto& self = *static_cast< Viewsnaps* >( context );
		self.m_sources.m_events->remove_listener< frame_event_t >( &on_first_frame, &self );
		self.m_ready   = true;
		Config& config = *self.m_sources.m_config;

		// a game that closed while armed (a crash) gets the player's values back.
		if( parse_saved( config.text( self.m_saved_setting ), self.m_saved ) ) {
			self.m_saved_on = true;
			self.m_armed    = 0;
			self.restore( );
			self.toast( "Your mouse values are back from before the game closed with a snap armed.", false );
		}
		// the standing divider lives in memory: it comes back at each start.
		auto_divider_t state;
		if( parse_auto( config.text( self.m_auto_setting ), state ) ) {
			self.m_auto    = state;
			self.m_auto_on = true;
			if( self.m_enabled && config.toggle( self.m_auto_divider ) && self.m_sources.m_set_standing ) {
				self.m_sources.m_set_standing( self.m_sources.m_context, state.m_divider );
				self.run( value_command( "sensitivity", static_cast< double >( state.m_sensitivity ) * state.m_divider ) );
			} else {
				self.apply_auto( false );
			}
		} else {
			self.apply_auto( self.m_enabled && config.toggle( self.m_auto_divider ) );
		}
		self.show( );
	}

	settings::here_t Viewsnaps::here( std::string* category ) const {
		settings::here_t here;
		bool             challenge{ };
		std::string      words;
		if( m_installed )
			m_sources.m_where( m_sources.m_context, here, challenge, words );
		if( category )
			*category = std::move( words );
		return here;
	}

	bool Viewsnaps::holds_here( const snap_route_t& route ) const {
		std::string            category;
		const settings::here_t place = here( &category );
		return route_holds( route, place, category );
	}

	void Viewsnaps::save_routes( ) {
		m_applying = true;
		m_sources.m_config->set_text( m_routes_setting, routes_text( m_player ).c_str( ) );
		m_sources.m_config->save( );
		m_applying = false;
		find_route( );
		show( );
		if( m_changed )
			m_changed( m_changed_context );
	}

	std::int32_t Viewsnaps::copy_route( std::size_t builtin ) {
		if( !m_installed || builtin >= m_routes.size( ) || m_player.size( ) >= max_player_routes )
			return -1;

		snap_route_t copy = m_routes[ builtin ];
		copy.m_builtin    = false;
		m_player.push_back( std::move( copy ) );
		save_routes( );
		return static_cast< std::int32_t >( m_player.size( ) - 1 );
	}

	std::int32_t Viewsnaps::new_route( ) {
		const settings::here_t place = here( );
		if( !m_installed || place.m_map.empty( ) || m_player.size( ) >= max_player_routes )
			return -1;

		snap_route_t route;
		route.m_name = "My route";
		route.m_places.m_maps.push_back( place.m_map );
		m_player.push_back( std::move( route ) );
		save_routes( );
		return static_cast< std::int32_t >( m_player.size( ) - 1 );
	}

	bool Viewsnaps::set_route( std::size_t index, const snap_route_t& route ) {
		if( !m_installed || index >= m_player.size( ) || route.m_name.empty( ) || route.m_places.m_maps.empty( ) || route.m_steps.size( ) > max_steps )
			return false;

		m_player[ index ]           = route;
		m_player[ index ].m_builtin = false;
		save_routes( );
		return true;
	}

	bool Viewsnaps::delete_route( std::size_t index ) {
		if( !m_installed || index >= m_player.size( ) )
			return false;

		m_player.erase( m_player.begin( ) + static_cast< std::ptrdiff_t >( index ) );
		if( m_editing == static_cast< std::int32_t >( index ) )
			m_editing = -1;
		else if( m_editing > static_cast< std::int32_t >( index ) )
			--m_editing;
		save_routes( );
		return true;
	}

	bool Viewsnaps::record( ) {
		if( !m_installed )
			return false;
		// a route-building tool: it reads the view and changes nothing, but runs keep it out.
		if( m_sources.m_mode( m_sources.m_context ) == run_mode_t::run ) {
			toast( "Record snap from this view works in Practice mode.", false );
			return false;
		}
		float pitch{ };
		float yaw{ };
		if( !m_sources.m_view || !m_sources.m_view( m_sources.m_context, pitch, yaw ) || !std::isfinite( pitch ) || !std::isfinite( yaw ) ) {
			toast( "Load a map to record a snap.", false );
			return false;
		}

		if( !m_from_on ) {
			m_from                 = { clamp_pitch( pitch ), wrap_yaw( yaw ) };
			m_from_on              = true;
			const std::string text = "Snap start kept at " + format_decimal( m_from.m_pitch ) + "\xC2\xB0, " + format_decimal( m_from.m_yaw ) +
			                         "\xC2\xB0. Turn to where it lands and press Record snap again.";
			toast( text.c_str( ), false );
			if( m_changed )
				m_changed( m_changed_context );
			return true;
		}

		// the route being edited while it is for here, else the first of the player's that is.
		std::int32_t target = m_editing >= 0 && static_cast< std::size_t >( m_editing ) < m_player.size( ) && holds_here( m_player[ static_cast< std::size_t >( m_editing ) ] ) ? m_editing : -1;
		for( std::size_t index = 0; target < 0 && index < m_player.size( ); ++index ) {
			if( holds_here( m_player[ index ] ) )
				target = static_cast< std::int32_t >( index );
		}
		if( target < 0 )
			target = new_route( );
		if( target < 0 || m_player[ static_cast< std::size_t >( target ) ].m_steps.size( ) >= max_steps ) {
			toast( target < 0 ? "No room for another route." : "That route has as many snaps as it can take.", true );
			return false;
		}

		snap_route_t& route = m_player[ static_cast< std::size_t >( target ) ];
		route.m_steps.push_back( recorded_step( m_from.m_pitch, m_from.m_yaw, pitch, yaw ) );
		m_from_on              = false;
		m_editing              = target;
		const std::string text = "Snap " + std::to_string( route.m_steps.size( ) ) + " added to " + route.m_name + ".";
		save_routes( );
		toast( text.c_str( ), false );
		return true;
	}

	void Viewsnaps::command( int count, const char* const* arguments, print_fn_t print, void* context ) {
		char        line[ 512 ];
		const char* what = count > 1 ? arguments[ 1 ] : "status";
		if( std::strcmp( what, "arm" ) == 0 && count > 2 ) {
			const long step = std::strtol( arguments[ 2 ], nullptr, 10 );
			std::snprintf( line, sizeof( line ), "[p2sr] viewsnap: arm %ld %s", step, step >= 1 && arm( static_cast< std::size_t >( step - 1 ), false ) ? "armed" : "refused" );
			print( context, line );
		} else if( std::strcmp( what, "divide" ) == 0 && count > 3 ) {
			const std::int32_t raw_x = static_cast< std::int32_t >( std::strtol( arguments[ 2 ], nullptr, 10 ) );
			const std::int32_t raw_y = static_cast< std::int32_t >( std::strtol( arguments[ 3 ], nullptr, 10 ) );
			std::int32_t       game_x{ };
			std::int32_t       game_y{ };
			if( !m_sources.m_divide || !m_sources.m_divide( m_sources.m_context, raw_x, raw_y, game_x, game_y ) ) {
				print( context, "[p2sr] viewsnap: divide: no count divider here" );
				return;
			}
			std::snprintf( line, sizeof( line ), "[p2sr] viewsnap: divide raw %d %d game %d %d", raw_x, raw_y, game_x, game_y );
			print( context, line );
			if( m_armed >= 0 ) {
				// the game turns right for +x and down for +y.
				const view_t from{ clamp_pitch( m_step.m_from_pitch ), wrap_yaw( m_step.m_from_yaw ) };
				const view_t after = apply_counts( from, m_values, game_x, game_y, m_pitch_turn );
				const bool   lands = std::fabs( after.m_pitch - clamp_pitch( m_step.m_to_pitch ) ) < 0.001f && std::fabs( wrap_yaw( after.m_yaw - m_step.m_to_yaw ) ) < 0.001f;
				std::snprintf( line, sizeof( line ), "[p2sr] viewsnap: view %.4f %.4f target %.4f %.4f %s", after.m_pitch, after.m_yaw, clamp_pitch( m_step.m_to_pitch ),
				               wrap_yaw( m_step.m_to_yaw ), lands || m_step.m_kind != snap_kind_t::full ? "lands" : "misses" );
				print( context, line );
			}
		} else {
			std::snprintf( line, sizeof( line ), "[p2sr] viewsnap: %s, %zu routes, route %s, armed %d of %zu, needs %d %d counts, sensitivity %.9g m_yaw %.9g, saved %s, auto %s",
			               m_enabled ? "on" : "off", m_routes.size( ), m_route ? m_route->m_name.c_str( ) : "none", m_armed + 1, m_route ? m_route->m_steps.size( ) : 0,
			               m_armed >= 0 ? m_values.m_counts_x : 0, m_armed >= 0 ? m_values.m_counts_y : 0, cvar( "sensitivity", 0.0f ), cvar( "m_yaw", 0.0f ),
			               m_saved_on ? saved_text( m_saved ).c_str( ) : "none", m_auto_on ? auto_text( m_auto ).c_str( ) : "off" );
			print( context, line );
		}
	}
}
