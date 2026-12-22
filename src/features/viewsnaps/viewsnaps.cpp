#include "viewsnaps.h"

#include "viewsnaps_base.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>

namespace p2sr::viewsnaps {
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
		if( !sources.m_events || !sources.m_config || !sources.m_run || !sources.m_cvar || !sources.m_where )
			return false;

		m_sources = sources;
		if( sources.m_base_folder )
			m_base = read_route_folder( sources.m_base_folder, true );
		if( sources.m_user_folder ) {
			std::vector< route_file_t > files = read_route_files( sources.m_user_folder, false );
			migrate( files );
			for( route_file_t& file : files ) {
				m_user_maps.push_back( file.m_map );
				for( snap_route_t& route : file.m_routes )
					m_user.push_back( std::move( route ) );
			}
		}
		rebuild( );

		setting_id_t* const ids[]{ &m_auto_divider,  &m_divider,        &m_auto_arm,     &m_show_hint,
		                           &m_saved_setting, &m_routes_setting, &m_picks_setting };
		static_assert( std::size( ids ) == row_count, "one id for each row" );
		const setting_info_t* infos = rows( );
		for( std::size_t index = 0; index < row_count; ++index )
			*ids[ index ] = find_or_add( infos[ index ] );

		bool ok = true;
		for( setting_id_t* const setting : ids )
			ok = ok && *setting != invalid_setting;
		// the base set's online update row sits under the feature's own, before the maps' route rows.
		base_updates_enabled( *m_sources.m_config );
		m_installed = true;
		move_config_routes( );
		migrate_choices( );
		add_route_rows( );
		ok = ok && m_sources.m_config->add_listener( &on_setting, this ) &&
		     m_sources.m_events->add_listener< map_loaded_event_t >( &on_map_loaded, this ) &&
		     m_sources.m_events->add_listener< level_start_event_t >( &on_level_start, this ) &&
		     m_sources.m_events->add_listener< restart_event_t >( &on_reset< restart_event_t >, this ) &&
		     m_sources.m_events->add_listener< timer_reset_event_t >( &on_reset< timer_reset_event_t >, this ) &&
		     m_sources.m_events->add_listener< frame_event_t >( &on_first_frame, this );
		return ok;
	}

	void Viewsnaps::remove( ) {
		if( !m_installed )
			return;

		m_sources.m_config->remove_listener( &on_setting, this );
		m_sources.m_events->remove_listeners( this );
		m_installed   = false;
		m_ready       = false;
		m_load_armed  = false;
		m_put_back_on = false;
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

	bool Viewsnaps::run( const std::string& command ) const {
		return m_sources.m_run( m_sources.m_context, command.c_str( ) );
	}

	float Viewsnaps::cvar( const char* name, float fallback ) const {
		float value = fallback;
		return m_sources.m_cvar( m_sources.m_context, name, value ) && std::isfinite( value ) ? value : fallback;
	}

	std::string Viewsnaps::cvar_text( const char* name, float fallback ) const {
		std::string text;
		if( m_sources.m_cvar_text && m_sources.m_cvar_text( m_sources.m_context, name, text ) &&
		    number_text( text.c_str( ) ) )
			return text;
		return kept_text( nullptr, cvar( name, fallback ) );
	}

	void Viewsnaps::toast( const char* text, bool warning ) const {
		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, text, warning );
	}

	std::uint32_t Viewsnaps::row_divider( ) const {
		const std::int32_t value = m_sources.m_config->integer( m_divider );
		return value < 1 ? 1 : static_cast< std::uint32_t >( value );
	}

	void Viewsnaps::migrate_choices( ) {
		// a value the retired choice settings kept becomes the pick of each
		// map with a route of that choice and variant, unless the map has one.
		for( const char* name : retired_choice_settings ) {
			const setting_id_t setting =
			    find_or_add( { name, "client", section, "Retired viewsnap route choice", "", setting_type_t::text, 0.0,
			                   0.0, 0.0, "", nullptr, 0, setting_store_t::state } );
			const std::string value = setting != invalid_setting ? m_sources.m_config->text( setting ) : "";
			if( value.empty( ) )
				continue;
			std::string picks = m_sources.m_config->text( m_picks_setting );
			for( const snap_route_t& route : m_routes ) {
				if( route.m_choice == name && equal_without_case( route.m_variant.c_str( ), value.c_str( ) ) &&
				    picks_get( picks, file_map( route ) ).empty( ) )
					picks = picks_set( picks, file_map( route ), pick_key( route ) );
			}
			m_applying = true;
			m_sources.m_config->set_text( m_picks_setting, picks.c_str( ) );
			m_sources.m_config->set_text( setting, "" );
			m_applying = false;
		}
	}

	void Viewsnaps::find_route( ) {
		settings::here_t here;
		bool             challenge{ };
		std::string      category;
		m_sources.m_where( m_sources.m_context, here, challenge, category );
		m_route = nullptr;
		// the route picked for this map in its route row, while it holds here.
		const std::string key = pick_of( here.m_map );
		for( const snap_route_t& route : m_routes ) {
			if( !m_route && !key.empty( ) && pick_matches( route, key ) && route_holds( route, here, category ) )
				m_route = &route;
		}
		if( !m_route )
			m_route = route_for( m_routes, here, category );
		sync_route_rows( );
	}

	std::string Viewsnaps::pick_of( const std::string& map ) const {
		return m_picks_setting != invalid_setting ? picks_get( m_sources.m_config->text( m_picks_setting ), map )
		                                          : std::string{ };
	}

	bool Viewsnaps::pick( const snap_route_t& route ) {
		const settings::here_t place = here( );
		if( !m_installed || place.m_map.empty( ) || !holds_here( route ) )
			return false;
		if( &route == m_route )
			return true;

		set_pick( place.m_map, pick_key( route ) );
		return true;
	}

	bool Viewsnaps::pick_map( const std::string& map, const snap_route_t& route ) {
		if( !m_installed || map.empty( ) )
			return false;

		set_pick( map, pick_key( route ) );
		return true;
	}

	void Viewsnaps::set_pick( const std::string& map, const std::string& key ) {
		// a snap armed from the route before is put back.
		if( m_armed >= 0 )
			restore( );
		m_applying = true;
		m_sources.m_config->set_text( m_picks_setting,
		                              picks_set( m_sources.m_config->text( m_picks_setting ), map, key ).c_str( ) );
		m_applying = false;
		find_route( );
		show( );
		if( m_changed )
			m_changed( m_changed_context );
	}

	namespace {
		// the strings a map's route row shows: Config keeps pointers to them for good.
		struct route_row_text_t {
			std::string                     m_name;
			std::string                     m_label;
			std::vector< std::string >      m_ids;
			std::vector< std::string >      m_labels;
			std::vector< setting_choice_t > m_choices;
		};

		std::deque< route_row_text_t >& route_row_texts( ) {
			static std::deque< route_row_text_t > texts;
			return texts;
		}

		bool same_hint( const hint_view_t& left, const hint_view_t& right ) {
			return left.m_shown == right.m_shown && left.m_title == right.m_title && left.m_step == right.m_step &&
			       left.m_steps == right.m_steps && left.m_label == right.m_label && left.m_move == right.m_move &&
			       left.m_aim == right.m_aim && left.m_lock == right.m_lock && left.m_note == right.m_note;
		}

		// two pick keys name the same route, "yours:" and "srconfigs:" aside (pick_matches).
		bool same_pick( const std::string& left, const std::string& right ) {
			return route_choice_id( left ) == route_choice_id( right );
		}
	}

	// a choice row for each map that has more than one route, the player's
	// and the base set's: its value is the map's entry in the picks.
	void Viewsnaps::add_route_rows( ) {
		std::vector< std::string > maps;
		for( const std::vector< snap_route_t >* routes : { &m_routes } ) {
			for( const snap_route_t& route : *routes ) {
				for( const std::string& map : route.m_places.m_maps ) {
					if( std::find( maps.begin( ), maps.end( ), map ) == maps.end( ) )
						maps.push_back( map );
				}
			}
		}

		for( const std::string& map : maps ) {
			route_row_text_t& text = route_row_texts( ).emplace_back( );
			route_row_t       row{ invalid_setting, map, {} };
			for( const std::vector< snap_route_t >* routes : { &m_routes } ) {
				for( const snap_route_t& route : *routes ) {
					const std::string key = pick_key( route );
					if( std::find( route.m_places.m_maps.begin( ), route.m_places.m_maps.end( ), map ) ==
					        route.m_places.m_maps.end( ) ||
					    std::any_of( row.m_keys.begin( ), row.m_keys.end( ),
					                 [ & ]( const std::string& known ) { return same_pick( known, key ); } ) )
						continue;
					row.m_keys.push_back( key );
					text.m_ids.push_back( route_choice_id( key ) );
					// the row is labelled with the map, so each choice is the route's own name.
					text.m_labels.push_back( route_label( route ) );
				}
			}
			if( row.m_keys.size( ) < 2 ) {
				route_row_texts( ).pop_back( );
				continue;
			}

			text.m_name  = route_row_prefix + map;
			text.m_label = settings::map_label( map );
			for( std::size_t index = 0; index < text.m_ids.size( ); ++index )
				text.m_choices.push_back( { text.m_ids[ index ].c_str( ), text.m_labels[ index ].c_str( ) } );
			const setting_info_t info{ text.m_name.c_str( ),
			                           "client",
			                           section,
			                           text.m_label.c_str( ),
			                           "Which of this map's viewsnap routes arms.",
			                           setting_type_t::choice,
			                           0.0,
			                           0.0,
			                           0.0,
			                           text.m_ids[ 0 ].c_str( ),
			                           text.m_choices.data( ),
			                           text.m_choices.size( ) };
			row.m_setting = find_or_add( info );
			if( row.m_setting == invalid_setting ) {
				route_row_texts( ).pop_back( );
				continue;
			}
			m_route_rows.push_back( std::move( row ) );
		}
		sync_route_rows( );
	}

	// each row shows its map's pick, and for the map loaded the route that
	// arms there while the pick is empty.
	void Viewsnaps::sync_route_rows( ) {
		if( m_route_rows.empty( ) || m_picks_setting == invalid_setting )
			return;

		const bool previous = m_applying;
		m_applying          = true;
		for( const route_row_t& row : m_route_rows ) {
			std::string key = pick_of( row.m_map );
			if( key.empty( ) && m_route && !m_route->m_places.m_maps.empty( ) &&
			    m_route->m_places.m_maps.front( ) == row.m_map )
				key = pick_key( *m_route );
			const auto        found = std::find_if( row.m_keys.begin( ), row.m_keys.end( ),
			                                        [ & ]( const std::string& each ) { return same_pick( each, key ); } );
			const std::string id    = route_choice_id( found == row.m_keys.end( ) ? row.m_keys.front( ) : *found );
			if( id != m_sources.m_config->text( row.m_setting ) )
				m_sources.m_config->set_text( row.m_setting, id.c_str( ) );
		}
		m_applying = previous;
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

	void Viewsnaps::set_enabled( bool enabled ) {
		if( enabled == m_enabled )
			return;

		m_enabled = enabled;
		if( m_ready && !enabled )
			restore( );
		show( );
	}

	const char* Viewsnaps::note( ) const {
		if( m_sources.m_zoomed && m_sources.m_zoomed( m_sources.m_context ) )
			return "Zoomed in: the snap lands off until you zoom out";
		if( cvar( "m_filter", 0.0f ) != 0.0f )
			return "Mouse smoothing is on: the snap may land a little off";
		return "";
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

		if( !m_saved_on ) {
			// the console runs a restore's commands later: a load that reset
			// the run at its level end and arms at its map load still reads
			// the snap's values, which are then the player's put back.
			const saved_mouse_t live{ cvar_text( "sensitivity", 3.0f ), cvar_text( "m_yaw", default_turn ),
			                          cvar_text( "m_customaccel", 0.0f ), cvar_text( "m_rawinput", 1.0f ) };
			const bool          queued = m_put_back_on && kept_value( live.m_sensitivity ) == m_values.m_sensitivity &&
			                    kept_value( live.m_yaw ) == m_values.m_yaw;
			m_saved       = queued ? m_put_back : live;
			m_put_back_on = false;
			m_saved_on    = true;
			m_applying    = true;
			m_sources.m_config->set_text( m_saved_setting, saved_text( m_saved ).c_str( ) );
			m_applying = false;
		}

		const snap_step_t& step = m_route->m_steps[ index ];
		snap_values_t      values;
		const float        own = kept_value( m_saved.m_sensitivity );
		if( !snap_values( step, own, row_divider( ), values ) ) {
			toast( "This snap can't be armed with your sensitivity.", true );
			return false;
		}

		run( value_command( "sensitivity", values.m_sensitivity ) );
		run( value_command( "m_yaw", values.m_yaw ) );
		run( "m_customaccel 0" );
		// the divider acts on the raw mouse read, which the game uses only
		// with raw input; Reset mouse puts the player's own back.
		run( "m_rawinput 1" );
		m_dividers = snap_dividers( step, values, own, kept_value( m_saved.m_yaw ),
		                            m_sources.m_config->toggle( m_auto_divider ) );
		m_sources.m_set_divider( m_sources.m_context, m_dividers.m_x, m_dividers.m_y );

		m_armed     = static_cast< std::int32_t >( index );
		m_from_load = false;
		m_step      = step;
		m_values    = values;
		show( );
		return true;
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
			m_saved_on = false;
			m_applying = true;
			m_sources.m_config->set_text( m_saved_setting, "" );
			m_applying = false;
		}
		m_dividers = { };
		if( was_armed && m_sources.m_set_divider )
			m_sources.m_set_divider( m_sources.m_context, 1, 1 );
		show( );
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
			toast( "Viewsnaps are off: turn them on in Session settings, under Run.", false );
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
	}

	void Viewsnaps::show( ) {
		hint_view_t view;
		const bool  intro = m_route && !m_route->m_intro.empty( );
		view.m_shown      = m_enabled && m_installed && m_sources.m_config->toggle( m_show_hint ) &&
		               ( m_armed >= 0 || intro );
		if( m_armed >= 0 && m_route && static_cast< std::size_t >( m_armed ) < m_route->m_steps.size( ) ) {
			view.m_title = kind_label( m_step.m_kind );
			view.m_step  = static_cast< std::size_t >( m_armed ) + 1;
			view.m_steps = m_route->m_steps.size( );
			view.m_label = "Move";
			// a mini-snap is aimed by eye: its rough turn has a row of its own.
			if( m_step.m_kind == snap_kind_t::mini ) {
				view.m_move = player_hint( m_step.m_hint );
				view.m_aim  = mini_aim( m_step );
			} else {
				view.m_move = player_hint( m_step.m_hint.empty( ) ? direction_hint( m_step ) : m_step.m_hint );
			}
			view.m_lock = lock_hint( m_step );
			view.m_note = note( );
		} else if( m_armed >= 0 ) {
			view.m_title = "Armed";
			view.m_label = "Reset";
			view.m_move  = "Reset mouse puts your mouse back";
		} else if( intro ) {
			view.m_title = m_route->m_name.empty( ) ? "Viewsnap" : m_route->m_name;
			view.m_label = "Setup";
			view.m_move  = player_hint( m_route->m_intro );
		}

		if( same_hint( view, m_view ) )
			return;
		m_view = std::move( view );
		if( m_sources.m_hint )
			m_sources.m_hint( m_sources.m_context, m_view );
	}

	void Viewsnaps::on_setting( void* context, setting_id_t setting ) {
		auto& self = *static_cast< Viewsnaps* >( context );
		if( self.m_applying || !self.m_installed )
			return;

		if( setting == self.m_auto_divider || setting == self.m_divider ) {
			// a snap armed for the old divider arms again with the new one.
			if( self.m_ready && self.m_armed >= 0 )
				self.arm( static_cast< std::size_t >( self.m_armed ), true );
		} else if( setting == self.m_picks_setting ) {
			self.find_route( );
			self.show( );
		} else if( setting == self.m_show_hint ) {
			self.show( );
		} else if( const auto row =
		               std::find_if( self.m_route_rows.begin( ), self.m_route_rows.end( ),
		                             [ setting ]( const route_row_t& each ) { return each.m_setting == setting; } );
		           row != self.m_route_rows.end( ) ) {
			// the row's pick: the key its id names.
			const std::string id    = self.m_sources.m_config->text( setting );
			const auto        found = std::find_if( row->m_keys.begin( ), row->m_keys.end( ),
			                                        [ & ]( const std::string& key ) { return route_choice_id( key ) == id; } );
			if( found != row->m_keys.end( ) )
				self.set_pick( row->m_map, *found );
		} else if( setting == self.m_routes_setting ) {
			// an older config brought back: its routes join the files.
			self.move_config_routes( );
		}
	}

	// a challenge mode load arms its first snap here, while the game still
	// loads: the engine's level init, before any frame of the new map reads
	// the mouse, so the very first counts the player gives are divided, and
	// so are any the mouse made during the load, still summed in the input
	// system. the routes were read at install, so nothing waits on a file.
	// the level start's frame may come after the game's first reads.
	void Viewsnaps::on_map_loaded( void* context, const map_loaded_event_t& ) {
		auto& self        = *static_cast< Viewsnaps* >( context );
		self.m_load_armed = false;
		if( !self.m_enabled || !self.m_ready || !self.load_arms( ) )
			return;

		self.find_route( );
		if( self.m_armed >= 0 )
			self.restore( );
		self.m_load_armed = self.m_route && self.m_route->m_auto_arm && self.arm( 0, true );
		self.m_from_load  = self.m_load_armed;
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
		// the map load armed already; the restart before this start left it alone.
		const bool armed_at_load = self.m_load_armed;
		self.m_load_armed        = false;
		if( armed_at_load || !self.m_enabled || !self.m_ready || !self.load_arms( ) ) {
			self.show( );
			return;
		}

		// the map load couldn't arm (viewsnaps came on with this level's
		// rows): the start arms. a snap still armed outside challenge mode
		// stays until the player resets it.
		if( self.m_armed >= 0 )
			self.restore( );
		if( self.m_route && self.m_route->m_auto_arm )
			self.arm( 0, true );
		self.show( );
	}

	bool Viewsnaps::load_arms( ) const {
		settings::here_t here;
		bool             challenge{ };
		std::string      category;
		m_sources.m_where( m_sources.m_context, here, challenge, category );
		return load_may_arm( challenge ) && m_sources.m_config->toggle( m_auto_arm );
	}

	// a reset run or a restarted map (restart_level, the CM restart, the
	// instant and auto restart, a fullgame run reset by loading its start)
	// disarms the snap and puts the player's mouse values back at once, as
	// Reset mouse does. a challenge mode restart arms its first snap again
	// at its map load, and the restart (with the timer reset it brings),
	// told at the level start that follows, leaves that snap armed.
	template < typename event_type >
	void Viewsnaps::on_reset( void* context, const event_type& ) {
		auto& self = *static_cast< Viewsnaps* >( context );
		if( self.m_armed >= 0 && !self.m_load_armed )
			self.restore( );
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

	bool Viewsnaps::user_map( const std::string& map ) const {
		return std::find( m_user_maps.begin( ), m_user_maps.end( ), map ) != m_user_maps.end( );
	}

	void Viewsnaps::rebuild( ) {
		m_route  = nullptr;
		m_routes = m_user;
		for( const snap_route_t& route : m_base ) {
			if( !user_map( file_map( route ) ) )
				m_routes.push_back( route );
		}
	}

	std::vector< snap_route_t > Viewsnaps::set_of( const std::string& map ) const {
		std::vector< snap_route_t > set;
		for( const snap_route_t& route : m_routes ) {
			if( file_map( route ) == map )
				set.push_back( route );
		}
		return set;
	}

	void Viewsnaps::changed_routes( ) {
		// Record sets m_recorded after this; every other edit makes it stale.
		m_recorded = -1;
		rebuild( );
		find_route( );
		show( );
		if( m_changed )
			m_changed( m_changed_context );
	}

	Viewsnaps::set_origin_t Viewsnaps::origin( ) const {
		const std::string map = here( ).m_map;
		if( user_map( map ) )
			return set_origin_t::user;
		return set_of( map ).empty( ) ? set_origin_t::none : set_origin_t::base;
	}

	bool Viewsnaps::has_base( ) const {
		const std::string map = here( ).m_map;
		return std::any_of( m_base.begin( ), m_base.end( ),
		                    [ & ]( const snap_route_t& route ) { return file_map( route ) == map; } );
	}

	std::vector< const snap_route_t* > Viewsnaps::map_set( ) const {
		std::vector< const snap_route_t* > set;
		const std::string                  map = here( ).m_map;
		for( const snap_route_t& route : m_routes ) {
			if( !map.empty( ) && file_map( route ) == map )
				set.push_back( &route );
		}
		return set;
	}

	bool Viewsnaps::save_set( std::vector< snap_route_t > routes ) {
		const std::string map = here( ).m_map;
		if( !m_installed || map.empty( ) || routes.size( ) > max_player_routes )
			return false;
		for( snap_route_t& route : routes ) {
			if( route.m_name.empty( ) || route.m_steps.size( ) > max_steps )
				return false;
			route.m_builtin = false;
			if( file_map( route ) != map )
				route.m_places.m_maps.insert( route.m_places.m_maps.begin( ), map );
		}

		if( m_sources.m_user_folder && !write_route_file( m_sources.m_user_folder, map, routes ) )
			toast( "Your viewsnap routes couldn't be saved.", true );
		m_user.erase( std::remove_if( m_user.begin( ), m_user.end( ),
		                              [ & ]( const snap_route_t& route ) { return file_map( route ) == map; } ),
		              m_user.end( ) );
		m_user.insert( m_user.end( ), routes.begin( ), routes.end( ) );
		if( !user_map( map ) )
			m_user_maps.push_back( map );
		changed_routes( );
		return true;
	}

	bool Viewsnaps::reset_to_base( ) {
		return reset_to_base( here( ).m_map );
	}

	bool Viewsnaps::reset_to_base( const std::string& map ) {
		if( !m_installed || !user_map( map ) )
			return false;
		if( m_sources.m_user_folder && !remove_route_file( m_sources.m_user_folder, map ) ) {
			toast( "Your viewsnap routes for this map couldn't be deleted.", true );
			return false;
		}

		m_user.erase( std::remove_if( m_user.begin( ), m_user.end( ),
		                              [ & ]( const snap_route_t& route ) { return file_map( route ) == map; } ),
		              m_user.end( ) );
		m_user_maps.erase( std::find( m_user_maps.begin( ), m_user_maps.end( ), map ) );
		m_editing = -1;
		changed_routes( );
		return true;
	}

	void Viewsnaps::migrate( std::vector< route_file_t >& files ) {
		// an older file is written again in this version's format (version
		// 2's pitch-only and yaw-only kinds as a locked snap, no divider of
		// its own). One from before sets (version 1) sat beside the base
		// routes, its own arming first: the base routes it didn't replace
		// join it once, after its own, so the map keeps every route it had.
		for( route_file_t& file : files ) {
			if( file.m_version >= file_version )
				continue;
			for( const snap_route_t& base : m_base ) {
				if( file.m_version >= 2 )
					break;
				const bool replaced =
				    std::any_of( file.m_routes.begin( ), file.m_routes.end( ), [ & ]( const snap_route_t& mine ) {
					    return mine.m_name == base.m_name && mine.m_choice == base.m_choice &&
					           mine.m_variant == base.m_variant;
				    } );
				if( file_map( base ) == file.m_map && !replaced && file.m_routes.size( ) < max_player_routes ) {
					file.m_routes.push_back( base );
					file.m_routes.back( ).m_builtin = false;
				}
			}
			write_route_file( m_sources.m_user_folder, file.m_map, file.m_routes );
		}
	}

	void Viewsnaps::move_config_routes( ) {
		if( m_routes_setting == invalid_setting || !m_sources.m_user_folder )
			return;

		std::vector< snap_route_t > moved = parse_routes( m_sources.m_config->text( m_routes_setting ) );
		if( moved.empty( ) )
			return;

		// each map's moved routes join its set (the base set's, the first time), before them.
		std::vector< std::string > maps;
		for( const snap_route_t& route : moved ) {
			if( std::find( maps.begin( ), maps.end( ), file_map( route ) ) == maps.end( ) )
				maps.push_back( file_map( route ) );
		}
		bool ok = true;
		for( const std::string& map : maps ) {
			std::vector< snap_route_t > set;
			for( const snap_route_t& route : moved ) {
				if( file_map( route ) == map )
					set.push_back( route );
			}
			for( snap_route_t& route : set_of( map ) ) {
				if( set.size( ) < max_player_routes )
					set.push_back( std::move( route ) );
			}
			for( snap_route_t& route : set )
				route.m_builtin = false;
			if( !write_route_file( m_sources.m_user_folder, map, set ) ) {
				ok = false;
				continue;
			}
			m_user.erase( std::remove_if( m_user.begin( ), m_user.end( ),
			                              [ & ]( const snap_route_t& route ) { return file_map( route ) == map; } ),
			              m_user.end( ) );
			m_user.insert( m_user.end( ), set.begin( ), set.end( ) );
			if( !user_map( map ) )
				m_user_maps.push_back( map );
		}
		// the setting empties only once the files hold them.
		if( !ok )
			return;

		m_applying = true;
		m_sources.m_config->set_text( m_routes_setting, "[]" );
		m_applying = false;
		changed_routes( );
	}

	bool Viewsnaps::record( ) {
		if( !m_installed )
			return false;
		// a route-building tool: it reads the view and changes nothing, so it works in Run mode too.
		float pitch{ };
		float yaw{ };
		if( !m_sources.m_view || !m_sources.m_view( m_sources.m_context, pitch, yaw ) || !std::isfinite( pitch ) ||
		    !std::isfinite( yaw ) ) {
			toast( "Load a map to record a snap.", false );
			return false;
		}

		if( !m_from_on ) {
			m_from                 = { clamp_pitch( pitch ), wrap_yaw( yaw ) };
			m_from_on              = true;
			const std::string text = "Snap start kept at " + format_decimal( m_from.m_pitch ) + "\xC2\xB0, " +
			                         format_decimal( m_from.m_yaw ) +
			                         "\xC2\xB0. Turn to where it lands and press Record snap again.";
			toast( text.c_str( ), false );
			if( m_changed )
				m_changed( m_changed_context );
			return true;
		}

		// the route being edited while it is for here, else the first of the player's set that is, else a new one.
		std::vector< snap_route_t > set    = set_of( here( ).m_map );
		std::int32_t                target = m_editing >= 0 && static_cast< std::size_t >( m_editing ) < set.size( ) &&
                                      holds_here( set[ static_cast< std::size_t >( m_editing ) ] )
		                                         ? m_editing
		                                         : -1;
		// on the base set a snap with no route open starts a route of the player's own.
		for( std::size_t index = 0; target < 0 && origin( ) == set_origin_t::user && index < set.size( ); ++index ) {
			if( holds_here( set[ index ] ) )
				target = static_cast< std::int32_t >( index );
		}
		if( target < 0 && set.size( ) < max_player_routes ) {
			snap_route_t route;
			route.m_name = "My route";
			route.m_places.m_maps.push_back( here( ).m_map );
			set.push_back( std::move( route ) );
			target = static_cast< std::int32_t >( set.size( ) - 1 );
		}
		if( target < 0 || set[ static_cast< std::size_t >( target ) ].m_steps.size( ) >= max_steps ) {
			toast( target < 0 ? "No room for another route." : "That route has as many snaps as it can take.", true );
			return false;
		}

		snap_route_t& route = set[ static_cast< std::size_t >( target ) ];
		route.m_steps.push_back( recorded_step( m_from.m_pitch, m_from.m_yaw, pitch, yaw ) );
		m_from_on               = false;
		m_editing               = target;
		const std::string text  = "Snap " + std::to_string( route.m_steps.size( ) ) + " added to " + route.m_name + ".";
		const auto        added = static_cast< std::int32_t >( route.m_steps.size( ) - 1 );
		save_set( std::move( set ) );
		// the panel shows the new snap: it shows again with it marked.
		m_recorded = added;
		if( m_changed )
			m_changed( m_changed_context );
		toast( text.c_str( ), false );
		return true;
	}

	void Viewsnaps::command( int count, const char* const* arguments, print_fn_t print, void* context ) {
		char        line[ 512 ];
		const char* what = count > 1 ? arguments[ 1 ] : "status";
		if( std::strcmp( what, "arm" ) == 0 && count > 2 ) {
			const long step = std::strtol( arguments[ 2 ], nullptr, 10 );
			std::snprintf( line, sizeof( line ), "[p2sr] viewsnap: arm %ld %s", step,
			               step >= 1 && arm( static_cast< std::size_t >( step - 1 ), false ) ? "armed" : "refused" );
			print( context, line );
		} else if( std::strcmp( what, "divide" ) == 0 && count > 3 ) {
			// pairs of raw x and y, one read each.
			std::int32_t      raw[ most_divide_reads * 2 ]{ };
			std::int32_t      game[ most_divide_reads * 2 ]{ };
			const std::size_t reads = std::min( static_cast< std::size_t >( count - 2 ) / 2, most_divide_reads );
			for( std::size_t index = 0; index < reads * 2; ++index )
				raw[ index ] = static_cast< std::int32_t >( std::strtol( arguments[ 2 + index ], nullptr, 10 ) );
			if( !m_sources.m_divide || !m_sources.m_divide( m_sources.m_context, raw, reads, game ) ) {
				print( context, "[p2sr] viewsnap: divide: no count divider here" );
				return;
			}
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
			if( m_armed >= 0 ) {
				// the game turns right for +x and down for +y, a read at a time.
				// the target: the locked axis stays where it starts.
				const view_t from{ clamp_pitch( m_step.m_from_pitch ), wrap_yaw( m_step.m_from_yaw ) };
				const view_t turn = step_turn( m_step );
				const view_t target{ clamp_pitch( from.m_pitch + turn.m_pitch ), wrap_yaw( from.m_yaw + turn.m_yaw ) };
				view_t       after = from;
				for( std::size_t read = 0; read < reads; ++read )
					after = apply_counts( after, m_values, game[ read * 2 ], game[ read * 2 + 1 ] );
				const bool lands = std::fabs( after.m_pitch - target.m_pitch ) < 0.001f &&
				                   std::fabs( wrap_yaw( after.m_yaw - target.m_yaw ) ) < 0.001f;
				std::snprintf( line, sizeof( line ), "[p2sr] viewsnap: view %.4f %.4f target %.4f %.4f %s (%.9g %.9g)",
				               after.m_pitch, after.m_yaw, target.m_pitch, target.m_yaw,
				               lands || !kind_locks( m_step.m_kind ) ? "lands" : "misses", after.m_pitch, after.m_yaw );
				print( context, line );
			}
		} else {
			std::snprintf( line, sizeof( line ),
			               "[p2sr] viewsnap: %s, %zu routes, route %s, armed %d of %zu, needs %d %d counts, "
			               "sensitivity %s m_yaw %s, saved %s, divider %u %u, auto %s%s",
			               m_enabled ? "on" : "off", m_routes.size( ), m_route ? m_route->m_name.c_str( ) : "none",
			               m_armed + 1, m_route ? m_route->m_steps.size( ) : 0, m_armed >= 0 ? m_values.m_counts_x : 0,
			               m_armed >= 0 ? m_values.m_counts_y : 0, cvar_text( "sensitivity", 0.0f ).c_str( ),
			               cvar_text( "m_yaw", 0.0f ).c_str( ), m_saved_on ? saved_text( m_saved ).c_str( ) : "none",
			               static_cast< unsigned >( m_dividers.m_x ), static_cast< unsigned >( m_dividers.m_y ),
			               m_sources.m_config->toggle( m_auto_divider ) ? "on" : "off",
			               m_armed >= 0 && m_from_load ? ", armed at the map load" : "" );
			print( context, line );
		}
	}
}
