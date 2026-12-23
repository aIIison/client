#include "custom_actions.h"

#include "files.h"
#include "json.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <iterator>

namespace p2sr::custom_actions {
	namespace {
		struct mode_name_t {
			mode_t      m_mode;
			const char* m_word;
			const char* m_label;
		};

		constexpr mode_name_t mode_names[]{
		    { mode_t::press, "press", "Each press" },
		    { mode_t::toggle, "toggle", "Toggle" },
		    { mode_t::hold, "hold", "While held" },
		};

		constexpr const char* kind_words[]{ "setting", "option", "game_action", "key_remap" };

		bool parse_mode( const std::string& word, mode_t& mode ) noexcept {
			for( const mode_name_t& name : mode_names ) {
				if( word == name.m_word ) {
					mode = name.m_mode;
					return true;
				}
			}

			return false;
		}

		bool parse_kind( const std::string& word, step_kind_t& kind ) noexcept {
			for( std::size_t index = 0; index < std::size( kind_words ); ++index ) {
				if( word == kind_words[ index ] ) {
					kind = static_cast< step_kind_t >( index );
					return true;
				}
			}

			return false;
		}

		// a name as it is kept: trimmed, cut at a whole character.
		std::string kept_name( const char* name ) {
			const std::string trimmed = trim( name ? name : "" );
			char              cut[ CustomActions::max_name + 1 ];
			copy_text( cut, trimmed );
			return cut;
		}

		// whether a step is one a key remap can be: a key the engine names
		// (not Escape, which leaves menus) and a game action's command.
		bool remap_ok( const std::string& key, const std::string& action ) noexcept {
			const std::int32_t code = settings::key_named( key.c_str( ) );
			return code != settings::key_none && code != settings::key_escape && action.size( ) > 1 &&
			       action[ 0 ] == '+';
		}

		// "-duck" for "+duck".
		std::string release_of( const std::string& command ) {
			return "-" + command.substr( 1 );
		}
	}

	std::string action_bind( std::uint32_t id ) {
		return std::string{ press_command } + " " + std::to_string( id );
	}

	bool parse_action_bind( const char* part, std::uint32_t& id ) noexcept {
		const std::size_t length = std::strlen( press_command );
		if( !part || std::strncmp( part, press_command, length ) != 0 || part[ length ] != ' ' )
			return false;

		const char* const start = part + length + 1;
		const char* const end   = start + std::strlen( start );
		std::uint32_t     parsed{ };
		const auto        result = std::from_chars( start, end, parsed );
		if( result.ec != std::errc{ } || result.ptr != end || parsed == 0 )
			return false;

		id = parsed;
		return true;
	}

	const char* mode_word( mode_t mode ) noexcept {
		for( const mode_name_t& name : mode_names ) {
			if( name.m_mode == mode )
				return name.m_word;
		}

		return mode_names[ 0 ].m_word;
	}

	const char* mode_label( mode_t mode ) noexcept {
		for( const mode_name_t& name : mode_names ) {
			if( name.m_mode == mode )
				return name.m_label;
		}

		return mode_names[ 0 ].m_label;
	}

	std::size_t game_action_count( const action_t& action ) noexcept {
		return static_cast< std::size_t >(
		    std::count_if( action.m_steps.begin( ), action.m_steps.end( ),
		                   []( const step_t& step ) { return step.m_kind == step_kind_t::game_action; } ) );
	}

	std::string actions_text( const std::vector< action_t >& actions ) {
		json::writer_t out;
		out.begin_object( );
		out.member( "version", static_cast< std::int64_t >( CustomActions::file_version ) );
		out.key( "actions" );
		out.begin_array( );
		for( const action_t& action : actions ) {
			out.begin_object( );
			out.member( "id", static_cast< std::int64_t >( action.m_id ) );
			out.member( "name", action.m_name );
			out.member( "mode", mode_word( action.m_mode ) );
			out.member( "only_in", settings::condition_words( action.m_condition ) );
			out.key( "steps" );
			out.begin_array( );
			for( const step_t& step : action.m_steps ) {
				out.begin_object( );
				out.member( "kind", kind_words[ static_cast< std::size_t >( step.m_kind ) ] );
				out.member( "row", step.m_row );
				out.member( "value", step.m_value );
				out.end_object( );
			}
			out.end_array( );
			out.end_object( );
		}
		out.end_array( );
		out.end_object( );
		return out.str( ) + "\n";
	}

	bool parse_actions( const char* text, std::vector< action_t >& actions ) {
		actions.clear( );
		if( !text || !text[ 0 ] )
			return true;

		json::value_t root;
		if( !json::parse( text, std::strlen( text ), root ) )
			return false;

		// the file's { "version", "actions" }, or the bare array the setting held.
		const json::value_t* list = root.m_type == json::type_t::object ? json::member( root, "actions" ) : &root;
		if( !list || list->m_type != json::type_t::array )
			return false;

		for( const json::value_t& item : list->m_items ) {
			action_t           action;
			const std::int64_t id = json::integer( item, "id" );
			action.m_name         = kept_name( json::text( item, "name" ).c_str( ) );
			action.m_condition    = settings::parse_condition( json::text( item, "only_in" ).c_str( ) );
			const bool known      = std::none_of( actions.begin( ), actions.end( ), [ id ]( const action_t& other ) {
                return other.m_id == static_cast< std::uint32_t >( id );
            } );
			if( id <= 0 || id > 0xFFFFFFFF || !known || action.m_name.empty( ) ||
			    !parse_mode( json::text( item, "mode" ), action.m_mode ) ||
			    actions.size( ) >= CustomActions::max_actions )
				continue;

			action.m_id                = static_cast< std::uint32_t >( id );
			const json::value_t* steps = json::member( item, "steps" );
			for( std::size_t index = 0; steps && steps->m_type == json::type_t::array && index < steps->m_items.size( );
			     ++index ) {
				const json::value_t& each = steps->m_items[ index ];
				step_t               step;
				step.m_row   = json::text( each, "row" );
				step.m_value = json::text( each, "value" );
				// a second game action can't have been saved; one that was is dropped.
				if( parse_kind( json::text( each, "kind" ), step.m_kind ) && !step.m_row.empty( ) &&
				    action.m_steps.size( ) < CustomActions::max_steps &&
				    ( step.m_kind != step_kind_t::game_action || game_action_count( action ) == 0 ) &&
				    ( step.m_kind != step_kind_t::key_remap || remap_ok( step.m_row, step.m_value ) ) )
					action.m_steps.push_back( step );
			}
			actions.push_back( action );
		}

		return true;
	}

	void CustomActions::set_targets( const targets_t& targets ) noexcept {
		m_targets = targets;
		m_remaps.set_sources( { []( void* context, const char* command ) {
			                       const auto& self = *static_cast< CustomActions* >( context );
			                       if( self.m_targets.m_command )
				                       self.m_targets.m_command( self.m_targets.m_context, command );
		                       },
		                        []( void* context, bool active ) {
			                        const auto& self = *static_cast< CustomActions* >( context );
			                        if( self.m_targets.m_remapping )
				                        self.m_targets.m_remapping( self.m_targets.m_context, active );
		                        },
		                        this } );
	}

	CustomActions::~CustomActions( ) {
		remove( );
	}

	bool CustomActions::install( Config& config, const std::string& folder ) {
		remove( );
		setting_id_t setting = config.find( list_setting );
		if( setting == invalid_setting )
			setting = config.add( { list_setting, "client", "Custom actions", "Custom actions",
			                        "Where the actions were kept before custom_actions.json.", setting_type_t::text,
			                        0.0, 0.0, 0.0, nullptr } );
		if( setting == invalid_setting )
			return false;

		m_path = folder.empty( ) ? std::string{ } : folder + "/" + file_name;
		std::string text;
		if( !m_path.empty( ) && read_file( m_path, text ) ) {
			json::value_t root;
			m_newer = json::parse( text.data( ), text.size( ), root ) &&
			          json::integer( root, "version" ) > file_version;
			if( !parse_actions( text.c_str( ), m_actions ) )
				move_aside( m_path );  // kept for the player; the next edit starts a new one
		} else if( parse_actions( config.text( setting ), m_actions ) && !m_actions.empty( ) && !m_path.empty( ) ) {
			// once: the list the setting held moves to the file, then the setting goes.
			if( !write_file_durable( m_path, actions_text( m_actions ) ) )
				return true;
		}
		if( !m_path.empty( ) && config.text( setting )[ 0 ] )
			config.reset( setting );
		++m_serial;
		return true;
	}

	void CustomActions::remove( ) {
		m_path.clear( );
		m_newer = false;
		m_actions.clear( );
		m_remaps.clear( );
		m_active.clear( );
	}

	bool CustomActions::changed( ) {
		++m_serial;
		if( !m_path.empty( ) && !m_newer )
			write_file_durable( m_path, actions_text( m_actions ) );
		return true;
	}

	const action_t* CustomActions::find( std::uint32_t id ) const noexcept {
		for( const action_t& action : m_actions ) {
			if( action.m_id == id )
				return &action;
		}

		return nullptr;
	}

	action_t* CustomActions::action_of( std::uint32_t id ) noexcept {
		return const_cast< action_t* >( static_cast< const CustomActions* >( this )->find( id ) );
	}

	CustomActions::active_t* CustomActions::find_active( std::uint32_t id ) noexcept {
		for( active_t& active : m_active ) {
			if( active.m_id == id )
				return &active;
		}

		return nullptr;
	}

	bool CustomActions::active( std::uint32_t id ) const noexcept {
		return std::any_of( m_active.begin( ), m_active.end( ),
		                    [ id ]( const active_t& active ) { return active.m_id == id; } );
	}

	std::string CustomActions::free_name( const char* base ) const {
		const auto taken = [ this ]( const std::string& name ) {
			return std::any_of( m_actions.begin( ), m_actions.end( ),
			                    [ &name ]( const action_t& action ) { return action.m_name == name; } );
		};
		const std::string start = kept_name( base );
		std::string       name  = start;
		for( std::size_t number = 2; taken( name ); ++number )
			name = kept_name( ( start + " " + std::to_string( number ) ).c_str( ) );

		return name;
	}

	std::uint32_t CustomActions::add( const char* name ) {
		const std::string kept = kept_name( name );
		if( kept.empty( ) || m_actions.size( ) >= max_actions )
			return 0;

		std::uint32_t id = 1;
		for( const action_t& action : m_actions )
			id = std::max( id, action.m_id + 1 );
		action_t action;
		action.m_id   = id;
		action.m_name = kept;
		m_actions.push_back( action );
		changed( );
		return id;
	}

	std::uint32_t CustomActions::duplicate( std::uint32_t id ) {
		const action_t* source = find( id );
		if( !source )
			return 0;

		const action_t      copy  = *source;
		const std::uint32_t added = add( free_name( ( copy.m_name + " copy" ).c_str( ) ).c_str( ) );
		if( action_t* action = added ? action_of( added ) : nullptr ) {
			action->m_mode      = copy.m_mode;
			action->m_condition = copy.m_condition;
			action->m_steps     = copy.m_steps;
			changed( );
		}

		return added;
	}

	bool CustomActions::rename( std::uint32_t id, const char* name ) {
		action_t*         action = action_of( id );
		const std::string kept   = kept_name( name );
		if( !action || kept.empty( ) )
			return false;

		action->m_name = kept;
		return changed( );
	}

	bool CustomActions::erase( std::uint32_t id ) {
		if( !find( id ) )
			return false;

		restore( id );
		m_actions.erase( std::remove_if( m_actions.begin( ), m_actions.end( ),
		                                 [ id ]( const action_t& action ) { return action.m_id == id; } ),
		                 m_actions.end( ) );
		return changed( );
	}

	bool CustomActions::set_mode( std::uint32_t id, mode_t mode ) {
		action_t* action = action_of( id );
		if( !action || static_cast< std::int32_t >( mode ) < 0 || static_cast< std::int32_t >( mode ) >= mode_count )
			return false;

		restore( id );
		action->m_mode = mode;
		return changed( );
	}

	bool CustomActions::set_condition( std::uint32_t id, settings::condition_t condition ) {
		action_t* action = action_of( id );
		if( !action )
			return false;

		action->m_condition = condition & settings::only_in::every;
		return changed( );
	}

	bool CustomActions::add_step( std::uint32_t id, const step_t& given, const char** why ) {
		action_t* action = action_of( id );
		step_t    step   = given;
		// a key is kept by the engine's name for it, so it is the same key however it was typed.
		if( step.m_kind == step_kind_t::key_remap && remap_ok( step.m_row, step.m_value ) )
			step.m_row = settings::engine_key_name( settings::key_named( step.m_row.c_str( ) ) );
		if( !action || step.m_row.empty( ) )
			return false;

		const char* refused = nullptr;
		if( step.m_kind == step_kind_t::game_action && game_action_count( *action ) > 0 )
			refused = one_game_action;
		else if( action->m_steps.size( ) >= max_steps )
			refused = full_steps;
		else if( step.m_kind == step_kind_t::key_remap && !remap_ok( step.m_row, step.m_value ) )
			refused = no_such_key;
		else if( std::any_of( action->m_steps.begin( ), action->m_steps.end( ), [ &step ]( const step_t& other ) {
			         return other.m_kind == step.m_kind && other.m_row == step.m_row;
		         } ) )
			refused = step.m_kind == step_kind_t::key_remap ? same_key : same_row;
		if( refused ) {
			if( why )
				*why = refused;
			return false;
		}

		restore( id );
		action->m_steps.push_back( step );
		if( step.m_kind == step_kind_t::game_action )
			action->m_steps.back( ).m_value.clear( );
		return changed( );
	}

	bool CustomActions::set_step_value( std::uint32_t id, std::size_t index, const char* value ) {
		action_t* action = action_of( id );
		if( !action || index >= action->m_steps.size( ) || !value ||
		    action->m_steps[ index ].m_kind == step_kind_t::game_action ||
		    action->m_steps[ index ].m_kind == step_kind_t::key_remap )
			return false;

		restore( id );
		action->m_steps[ index ].m_value = value;
		return changed( );
	}

	bool CustomActions::set_remap_key( std::uint32_t id, std::size_t index, std::int32_t code ) {
		action_t*         action = action_of( id );
		const char* const key    = settings::engine_key_name( code );
		if( !action || index >= action->m_steps.size( ) || action->m_steps[ index ].m_kind != step_kind_t::key_remap ||
		    !key || !remap_ok( key, action->m_steps[ index ].m_value ) )
			return false;
		if( std::any_of( action->m_steps.begin( ), action->m_steps.end( ), [ key ]( const step_t& other ) {
			    return other.m_kind == step_kind_t::key_remap && other.m_row == key;
		    } ) )
			return false;

		restore( id );
		action->m_steps[ index ].m_row = key;
		return changed( );
	}

	bool CustomActions::remove_step( std::uint32_t id, std::size_t index ) {
		action_t* action = action_of( id );
		if( !action || index >= action->m_steps.size( ) )
			return false;

		restore( id );
		action->m_steps.erase( action->m_steps.begin( ) + static_cast< std::ptrdiff_t >( index ) );
		return changed( );
	}

	bool CustomActions::holds( const action_t& action ) const {
		const settings::condition_t possible = m_targets.m_possible ? m_targets.m_possible( m_targets.m_context )
		                                                            : settings::only_in::every;
		return settings::condition_holds( action.m_condition, possible );
	}

	// each step through its row's own way in; keep: what to put back later.
	// a row that refused (locked, practice_only in Run mode) keeps nothing.
	CustomActions::active_t CustomActions::apply( const action_t& action, bool keep ) {
		active_t active{ action.m_id, { }, {} };
		for( const step_t& step : action.m_steps ) {
			if( step.m_kind == step_kind_t::game_action ) {
				if( m_targets.m_command && m_targets.m_command( m_targets.m_context, step.m_row.c_str( ) ) )
					active.m_game_action = step.m_row;
				continue;
			}

			if( step.m_kind == step_kind_t::key_remap ) {
				m_remaps.add( action.m_id, settings::key_named( step.m_row.c_str( ) ), step.m_value );
				active.m_remapped = true;
				continue;
			}

			std::string before;
			const bool  known = keep && m_targets.m_read && m_targets.m_read( m_targets.m_context, step, before );
			if( m_targets.m_write && m_targets.m_write( m_targets.m_context, step, step.m_value.c_str( ) ) && known )
				active.m_saved.push_back( { { step.m_kind, step.m_row, before } } );
		}

		return active;
	}

	void CustomActions::restore( std::uint32_t id ) {
		active_t* active = find_active( id );
		if( !active )
			return;

		// the last step set goes back first, so two steps on one value end at the first's.
		for( auto saved = active->m_saved.rbegin( ); saved != active->m_saved.rend( ); ++saved ) {
			if( m_targets.m_write )
				m_targets.m_write( m_targets.m_context, saved->m_step, saved->m_step.m_value.c_str( ) );
		}
		if( active->m_remapped )
			m_remaps.remove( id );
		if( !active->m_game_action.empty( ) && m_targets.m_command )
			m_targets.m_command( m_targets.m_context, release_of( active->m_game_action ).c_str( ) );
		const std::uint32_t gone = active->m_id;
		m_active.erase( std::remove_if( m_active.begin( ), m_active.end( ),
		                                [ gone ]( const active_t& each ) { return each.m_id == gone; } ),
		                m_active.end( ) );
	}

	pressed_t CustomActions::press( std::uint32_t id, bool pressed ) {
		const action_t* action = find( id );
		if( !action )
			return pressed_t::unknown;

		const bool on = active( id );
		switch( action->m_mode ) {
		case mode_t::press: {
			// the steps stay; only a game action follows the key.
			if( !pressed ) {
				if( !on )
					return pressed_t::nothing;
				restore( id );
				return pressed_t::released;
			}
			if( !holds( *action ) )
				return pressed_t::elsewhere;
			restore( id );
			active_t active = apply( *action, false );
			if( !active.m_game_action.empty( ) || active.m_remapped )
				m_active.push_back( active );
			return pressed_t::applied;
		}

		case mode_t::toggle:
			if( !pressed )
				return pressed_t::nothing;
			if( on ) {
				restore( id );
				return pressed_t::restored;
			}
			break;

		case mode_t::hold:
			if( !pressed ) {
				if( !on )
					return pressed_t::nothing;
				restore( id );
				return pressed_t::restored;
			}
			// a second key on the same action while it is held.
			if( on )
				return pressed_t::nothing;
			break;
		}

		// a toggle or hold coming on; putting it back always works, so a
		// key let go of somewhere the condition doesn't hold still ends it.
		if( !holds( *action ) )
			return pressed_t::elsewhere;
		m_active.push_back( apply( *action, true ) );
		return pressed_t::applied;
	}
}
