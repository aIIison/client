#include "key_map.h"

#include "challenge_mode/cm_model.h"
#include "game_options_model.h"
#include "run/rules.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <iterator>

// the key map's words: what each key does in a place, what differs there, and everything a key can do.
namespace p2sr::game_options {
	namespace {
		struct place_row_t {
			const char*           m_label;
			settings::condition_t m_only_in;
			settings::condition_t m_bits;  // a job with one of these is the place's
		};

		// in map_place_t's order.
		constexpr place_row_t places[]{
		    { "Everywhere", settings::only_in::anywhere, settings::only_in::anywhere },
		    { "Single player", settings::only_in::single_player, settings::only_in::single_player },
		    { "Coop", settings::only_in::coop, settings::only_in::coop | settings::only_in::colours },
		    { "Challenge mode", settings::only_in::challenge_mode, settings::only_in::challenge_mode },
		    { "Full game", settings::only_in::fullgame, settings::only_in::fullgame },
		    { "Practice", settings::only_in::practice, settings::only_in::practice },
		};
		static_assert( std::size( places ) == map_place_count );

		// the page's groups of key rows.
		struct group_kind_t {
			const char* m_group;
			job_kind_t  m_kind;
		};

		constexpr group_kind_t group_kinds[]{
		    { "Movement", job_kind_t::movement },
		    { "Portal gun", job_kind_t::portal_gun },
		    { "Interaction", job_kind_t::portal_gun },
		    { "Run", job_kind_t::runs },
		    { "Viewsnaps", job_kind_t::runs },
		    { "Practice", job_kind_t::practice },
		    { "Triggers", job_kind_t::practice },
		    { "Coop", job_kind_t::coop },
		    { "Demos", job_kind_t::game },
		    { "Game", job_kind_t::game },
		};

		// names that are too long for a key, or too wide to break there.
		struct short_name_t {
			const char* m_label;
			const char* m_short;
		};

		constexpr short_name_t short_names[]{
		    { "Move forward", "Forward" },
		    { "Move back", "Back" },
		    { "Move left", "Left" },
		    { "Move right", "Right" },
		    { "Fire blue portal", "Blue portal" },
		    { "Fire orange portal", "Orange portal" },
		    { "Save bookmark", "Save mark" },
		    { "Load bookmark", "Load mark" },
		    { "Save savestate", "Save state" },
		    { "Load savestate", "Load state" },
		    { "Set slot serial", "Slot serial" },
		    { "Arm next snap", "Next snap" },
		    { "Previous snap", "Last snap" },
		    { "Record snap from this view", "Record snap" },
		    { "Hide playback bar", "Hide bar" },
		    { "Drop a split zone", "Drop a split" },
		    { "Voice chat", "Voice" },
		    { "Gestures", "Gesture" },
		    { "Screenshot", "Screen-\nshot" },
		    { "Timescale", "Time-\nscale" },
		};

		// what follows a colon ("Split per chapter: toggle") is only in the key's panel.
		std::string short_name( const std::string& label ) {
			for( const short_name_t& name : short_names ) {
				if( label == name.m_label )
					return name.m_short;
			}

			return label.substr( 0, label.find( ": " ) );
		}

		job_kind_t kind_of( const char* group ) noexcept {
			for( const group_kind_t& kind : group_kinds ) {
				if( std::strcmp( group, kind.m_group ) == 0 )
					return kind.m_kind;
			}

			return job_kind_t::own;
		}

		// "Zoom" or "Zoom 2", as the actions made for a command are called.
		bool named_after( const std::string& name, const std::string& label ) noexcept {
			if( name.compare( 0, label.size( ), label ) != 0 )
				return false;

			const std::string rest = name.substr( label.size( ) );
			return rest.empty( ) || ( rest[ 0 ] == ' ' && all_digits( rest.substr( 1 ) ) );
		}

		// a place's name on a key, which is small: "CM", "Coop", "Map".
		std::string place_tag( const settings::place_t& place ) {
			struct tag_t {
				settings::condition_t m_bit;
				const char*           m_text;
			};

			constexpr tag_t tags[]{
			    { settings::only_in::challenge_mode, "CM" },
			    { settings::only_in::orange, "Orange" },
			    { settings::only_in::blue, "Blue" },
			    { settings::only_in::coop, "Coop" },
			    { settings::only_in::practice, "Prac" },
			    { settings::only_in::fullgame, "Full" },
			    { settings::only_in::single_player, "SP" },
			};

			for( const tag_t& tag : tags ) {
				if( place.m_where & tag.m_bit )
					return tag.m_text;
			}

			return "Map";
		}

		// the conditions a tab is one of: the players with their colours, or the modes.
		settings::condition_t group_of( map_place_t tab ) noexcept {
			const bool players = tab == map_place_t::single_player || tab == map_place_t::coop;

			return players ? settings::only_in::players | settings::only_in::colours : settings::only_in::modes;
		}

		// a place's maps for two players, or its others.
		std::vector< std::string > maps_of( const settings::place_t& place, bool coop ) {
			std::vector< std::string > maps;

			for( const std::string& map : place.m_maps ) {
				if( cm::coop_map( map.c_str( ) ) == coop )
					maps.push_back( map );
			}

			return maps;
		}
	}

	// -- the places --

	const char* map_place_label( map_place_t place ) noexcept {
		return places[ static_cast< std::size_t >( place ) ].m_label;
	}

	settings::place_t place_of( map_place_t place ) {
		settings::place_t made;
		made.m_where = places[ static_cast< std::size_t >( place ) ].m_only_in;

		return made;
	}

	bool place_in( const settings::place_t& place, map_place_t tab ) noexcept {
		if( tab == map_place_t::everywhere || place.empty( ) )
			return tab == map_place_t::everywhere && place.empty( );

		if( place.m_where != settings::only_in::anywhere )
			return ( place.m_where & places[ static_cast< std::size_t >( tab ) ].m_bits ) != 0;

		// maps alone.
		const auto  coop = []( const std::string& map ) { return cm::coop_map( map.c_str( ) ); };
		const auto& maps = place.m_maps;

		if( tab == map_place_t::coop )
			return std::any_of( maps.begin( ), maps.end( ), coop );

		return tab == map_place_t::single_player && !std::all_of( maps.begin( ), maps.end( ), coop );
	}

	settings::place_t place_under( const settings::place_t& place, map_place_t tab ) {
		if( tab == map_place_t::everywhere || !place_in( place, tab ) )
			return place;

		const place_row_t& row   = places[ static_cast< std::size_t >( tab ) ];
		settings::place_t  under = place;

		// the other groups' bits stay: they narrow the place wherever it is.
		under.m_where &= ~group_of( tab ) | row.m_bits;

		if( place.m_where == settings::only_in::anywhere )
			under.m_maps = maps_of( place, tab == map_place_t::coop );

		return under;
	}

	settings::place_t place_without( const settings::place_t& place, map_place_t tab ) {
		if( tab == map_place_t::everywhere )
			return { };

		if( !place_in( place, tab ) )
			return place;

		settings::place_t left = place;

		// maps alone.
		if( place.m_where == settings::only_in::anywhere ) {
			left.m_maps = maps_of( place, tab != map_place_t::coop );
			return left;
		}

		// without another bit of the tab's group it would work in more places than before.
		left.m_where &= ~places[ static_cast< std::size_t >( tab ) ].m_bits;
		if( ( left.m_where & group_of( tab ) ) == 0 )
			return { };

		return left;
	}

	// -- the names --

	const std::string* single_command( const custom_actions::action_t& action ) noexcept {
		const bool single = action.m_steps.size( ) == 1 && action.m_mode == custom_actions::mode_t::press;
		if( !single || action.m_steps[ 0 ].m_kind != custom_actions::step_kind_t::game_action )
			return nullptr;

		return &action.m_steps[ 0 ].m_row;
	}

	bool does_nothing( const custom_actions::action_t& action ) noexcept {
		return action.m_steps.empty( ) && named_after( action.m_name, nothing_name );
	}

	const custom_actions::action_t* KeyMap::action_of( const key_job_t& job ) const noexcept {
		if( job.m_source != key_source_t::action || !m_model.custom_actions( ) )
			return nullptr;

		return m_model.custom_actions( )->find( job.m_action );
	}

	job_name_t KeyMap::name_of( const std::string& command ) const {
		job_name_t name;

		for( const GameOptionsModel::key_command_t& row : m_model.key_commands( ) ) {
			if( command != row.m_command )
				continue;

			name.m_label = row.m_label;
			name.m_short = short_name( name.m_label );
			name.m_kind  = kind_of( row.m_group );

			return name;
		}

		name.m_label = command;
		name.m_short = command;

		return name;
	}

	job_name_t KeyMap::name_of( const key_job_t& job ) const {
		// an action made here for one command goes by that.
		const custom_actions::action_t* const action = action_of( job );
		const std::string* const              single = action ? single_command( *action ) : nullptr;

		if( single ) {
			const job_name_t name = name_of( *single );

			// unless the player gave it a name of its own.
			if( named_after( action->m_name, name.m_label ) )
				return name;
		}

		job_name_t name = name_of( job.m_command );
		name.m_label    = job.m_what;
		name.m_short    = short_name( name.m_label );

		if( action && does_nothing( *action ) ) {
			name.m_label = nothing_name;
			name.m_short = nothing_name;
			name.m_kind  = job_kind_t::game;
		}

		return name;
	}

	// -- a key --

	const bound_key_t* KeyMap::key( std::int32_t code ) const noexcept {
		for( const bound_key_t& key : m_model.keys( ) ) {
			if( key.m_code == code )
				return &key;
		}

		return nullptr;
	}

	std::vector< std::size_t > KeyMap::running( const bound_key_t& key, map_place_t place ) const {
		// the actions that have the key here, counted by their place in the entry.
		std::vector< custom_actions::key_claim_t > claims;

		for( std::size_t index = 0; index < key.m_jobs.size( ); ++index ) {
			const key_job_t& job = key.m_jobs[ index ];
			if( job.m_own_key && place_in( job.m_place, place ) )
				claims.push_back( { static_cast< std::uint32_t >( index ), &job.m_place, job.m_runs_too } );
		}

		const custom_actions::key_ruling_t ruling = custom_actions::rule_claims( claims );
		std::vector< std::size_t >         jobs{ ruling.m_actions.begin( ), ruling.m_actions.end( ) };
		if( ruling.m_stays_off )
			return jobs;

		// nothing takes it: the bind's jobs, a bound action only in its own place.
		for( std::size_t index = 0; index < key.m_jobs.size( ); ++index ) {
			const key_job_t& job  = key.m_jobs[ index ];
			const bool       bind = !job.m_own_key && job.m_source != key_source_t::remap;

			if( bind && ( job.m_place.empty( ) || place_in( job.m_place, place ) ) )
				jobs.push_back( index );
		}

		return jobs;
	}

	std::size_t KeyMap::game_actions( const bound_key_t& key, map_place_t place ) const {
		std::size_t count{ };

		for( const std::size_t index : running( key, place ) ) {
			const key_job_t&                      job    = key.m_jobs[ index ];
			const custom_actions::action_t* const action = action_of( job );

			if( !action ) {
				count += run_mode::action_command( job.m_command ) ? 1 : 0;
				continue;
			}

			// the game actions among its steps.
			for( const custom_actions::step_t& step : action->m_steps ) {
				const bool runs = step.m_kind == custom_actions::step_kind_t::game_action;
				count += runs && run_mode::action_command( step.m_row ) ? 1 : 0;
			}
		}

		return count;
	}

	bool KeyMap::several_actions( std::int32_t code, map_place_t place ) const {
		const bound_key_t* const bound = key( code );
		if( !bound )
			return false;

		for( std::size_t index = 0; index < map_place_count; ++index ) {
			const auto tab   = static_cast< map_place_t >( index );
			const bool shown = place == map_place_t::everywhere || tab == place;

			// practice is no run.
			if( shown && tab != map_place_t::practice && game_actions( *bound, tab ) > 1 )
				return true;
		}

		return false;
	}

	key_face_t KeyMap::face( std::int32_t code, map_place_t place ) const {
		key_face_t               face;
		const bound_key_t* const bound = key( code );
		if( !bound )
			return face;

		const std::vector< std::size_t > jobs = running( *bound, place );

		// the jobs that are for some places only, and the first of them.
		std::size_t      elsewhere{ };
		const key_job_t* placed{ };

		for( const key_job_t& job : bound->m_jobs ) {
			if( job.m_source == key_source_t::remap || job.m_place.empty( ) )
				continue;

			++elsewhere;
			placed     = placed ? placed : &job;
			face.m_lit = face.m_lit || place_in( job.m_place, place );
		}

		// what it does here, or what it does in the only places it has.
		const bool       everywhere = place == map_place_t::everywhere;
		const key_job_t* shown      = everywhere ? placed : nullptr;

		if( !jobs.empty( ) )
			shown = &bound->m_jobs[ jobs[ 0 ] ];

		if( shown ) {
			const job_name_t name = name_of( *shown );
			face.m_job            = name.m_short;
			face.m_kind           = name.m_kind;
		}

		// its tag: what one press does at once, else what it does in other places.
		if( jobs.size( ) > 1 ) {
			face.m_tag     = std::to_string( jobs.size( ) );
			face.m_warning = true;
		}
		else if( everywhere && elsewhere > 0 ) {
			face.m_tag = jobs.empty( ) && elsewhere == 1 ? place_tag( placed->m_place )
			                                             : "+" + std::to_string( elsewhere );
		}

		return face;
	}

	std::size_t KeyMap::differing( map_place_t place ) const {
		if( place == map_place_t::everywhere )
			return 0;

		std::size_t count{ };

		for( const bound_key_t& key : m_model.keys( ) ) {
			if( face( key.m_code, place ).m_lit )
				++count;
		}

		return count;
	}

	// -- everything a key can do --

	std::vector< std::int32_t > KeyMap::keys_doing( const std::string& command, map_place_t place ) const {
		std::vector< std::int32_t > keys;

		for( const bound_key_t& key : m_model.keys( ) ) {
			for( const key_job_t& job : key.m_jobs ) {
				const custom_actions::action_t* const action = action_of( job );
				const std::string* const              single = action ? single_command( *action ) : nullptr;

				const bool does  = job.m_command == command || ( single && *single == command );
				const bool remap = job.m_source == key_source_t::remap;

				// a place shows what is only there, everywhere shows them all.
				const bool here = place == map_place_t::everywhere || job.m_place.empty( ) ||
				                  place_in( job.m_place, place );

				if( does && !remap && here ) {
					keys.push_back( key.m_code );
					break;
				}
			}
		}

		return keys;
	}

	namespace {
		// is it one of those the filter shows?
		bool passes( const map_action_t& action, map_filter_t filter ) noexcept {
			switch( filter ) {
			case map_filter_t::all:
				return true;
			case map_filter_t::no_key:
				return action.m_keys.empty( );
			case map_filter_t::used_twice:
				return action.m_keys.size( ) > 1;
			}

			return false;
		}

		// by its name, or by the whole name of a key it is on.
		bool found_by( const map_action_t& action, const char* query ) {
			if( contains_without_case( action.m_name.m_label.c_str( ), query ) ||
			    contains_without_case( action.m_description, query ) )
				return true;

			for( const std::int32_t code : action.m_keys ) {
				const char* const name = settings::key_display_name( code );
				if( name && equal_without_case( name, query ) )
					return true;
			}

			return false;
		}
	}

	std::vector< map_action_t > KeyMap::actions( map_place_t place, map_filter_t filter, const char* query ) const {
		std::vector< map_action_t > actions;

		for( const GameOptionsModel::key_command_t& row : m_model.key_commands( ) ) {

			// an action made here for one command shows as that command.
			std::uint32_t id{ };
			if( m_model.custom_actions( ) && custom_actions::parse_action_bind( row.m_command, id ) ) {
				const custom_actions::action_t* const action = m_model.custom_actions( )->find( id );

				if( !action || does_nothing( *action ) || name_of( action_job( *action ) ).m_kind != job_kind_t::own )
					continue;
			}

			map_action_t found;
			found.m_command = row.m_command;
			found.m_name    = name_of( found.m_command );
			found.m_keys    = keys_doing( found.m_command, place );

			found.m_description = row.m_description;

			if( passes( found, filter ) && found_by( found, query ) )
				actions.push_back( std::move( found ) );
		}

		return actions;
	}
}
