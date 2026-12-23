// the custom actions: their file, their edits, and what a key press does with one.
#include "custom_actions.h"

#include "callback.h"
#include "find_or_add.h"
#include "files.h"
#include "json.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <iterator>

namespace p2sr::custom_actions {
	// the modes and kinds as the file words them.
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

		// whether a step can remap this key to this action: a key the engine names (not Escape, which
		// leaves menus) and a game action's command.
		bool remappable( const std::string& key, const std::string& action ) noexcept {
			const std::int32_t code = settings::key_named( key.c_str( ) );
			if( code == settings::key_none || code == settings::key_escape )
				return false;

			return action.size( ) > 1 && action[ 0 ] == '+';
		}

		// "-duck" for "+duck".
		std::string release_of( const std::string& command ) {
			return "-" + command.substr( 1 );
		}

		// whether the action can take one more step, as its file holds it.
		bool step_fits( const action_t& action, const step_t& step ) noexcept {
			if( action.m_steps.size( ) >= CustomActions::max_steps )
				return false;
			if( step.m_kind == step_kind_t::game_action )
				return game_action_count( action ) == 0;

			return step.m_kind != step_kind_t::key_remap || remappable( step.m_row, step.m_value );
		}

		// an item's steps. a second game action can't have been saved; one that was is dropped.
		void read_steps( const json::value_t& item, action_t& action ) {
			const json::value_t* steps = json::member( item, "steps" );
			if( !steps || steps->m_type != json::type_t::array )
				return;

			for( const json::value_t& each : steps->m_items ) {
				step_t     step;
				const bool known = parse_kind( json::text( each, "kind" ), step.m_kind );
				step.m_row       = json::text( each, "row" );
				step.m_value     = json::text( each, "value" );

				if( known && !step.m_row.empty( ) && step_fits( action, step ) )
					action.m_steps.push_back( step );
			}
		}

		// one action of the file; false when it can't be read.
		bool read_action( const json::value_t& item, action_t& action ) {
			const std::int64_t id = json::integer( item, "id" );
			if( id <= 0 || id > 0xFFFFFFFF || !parse_mode( json::text( item, "mode" ), action.m_mode ) )
				return false;

			action.m_id        = static_cast< std::uint32_t >( id );
			action.m_name      = kept_name( json::text( item, "name" ).c_str( ) );
			action.m_condition = settings::parse_condition( json::text( item, "only_in" ).c_str( ) );
			read_steps( item, action );

			return !action.m_name.empty( );
		}

		bool id_taken( const std::vector< action_t >& actions, std::uint32_t id ) noexcept {
			return std::any_of( actions.begin( ), actions.end( ),
			                    [ id ]( const action_t& action ) { return action.m_id == id; } );
		}

		// why the action can't take the step; null when it can.
		const char* refusal_of( const action_t& action, const step_t& step ) noexcept {
			const bool remap = step.m_kind == step_kind_t::key_remap;
			if( step.m_kind == step_kind_t::game_action && game_action_count( action ) > 0 )
				return CustomActions::one_game_action;
			if( action.m_steps.size( ) >= CustomActions::max_steps )
				return CustomActions::full_steps;
			if( remap && !remappable( step.m_row, step.m_value ) )
				return CustomActions::no_such_key;
			if( !contains_step( action, step.m_kind, step.m_row ) )
				return nullptr;

			return remap ? CustomActions::same_key : CustomActions::same_row;
		}
	}

	// -- the binds and the words --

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

	bool contains_step( const action_t& action, step_kind_t kind, const std::string& row ) noexcept {
		return std::any_of( action.m_steps.begin( ), action.m_steps.end( ),
		                    [ & ]( const step_t& step ) { return step.m_kind == kind && step.m_row == row; } );
	}

	// -- the file --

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
			action_t action;
			if( !read_action( item, action ) || id_taken( actions, action.m_id ) )
				continue;
			if( actions.size( ) < CustomActions::max_actions )
				actions.push_back( action );
		}

		return true;
	}

	// -- installing --

	void CustomActions::set_targets( const targets_t& targets ) noexcept {
		m_targets = targets;

		KeyRemaps::sources_t remaps{ };
		remaps.m_run     = member_callback< &CustomActions::run_command >;
		remaps.m_active  = member_callback< &CustomActions::tell_remapping >;
		remaps.m_context = this;
		m_remaps.set_sources( remaps );
	}

	void CustomActions::run_command( const char* command ) const {
		if( m_targets.m_command )
			m_targets.m_command( m_targets.m_context, command );
	}

	void CustomActions::tell_remapping( bool active ) const {
		if( m_targets.m_remapping )
			m_targets.m_remapping( m_targets.m_context, active );
	}

	CustomActions::~CustomActions( ) {
		remove( );
	}

	bool CustomActions::install( Config& config, const std::string& folder ) {
		remove( );

		// the setting that held the list before.
		setting_info_t old{ };
		old.m_name        = list_setting;
		old.m_owner       = "client";
		old.m_section     = "Custom actions";
		old.m_label       = "Custom actions";
		old.m_description = "Where the actions were kept before custom_actions.json.";
		old.m_type        = setting_type_t::text;

		const setting_id_t setting = find_or_add( config, old );
		if( setting == invalid_setting )
			return false;

		// what an action that is on puts back.
		setting_info_t held = old;
		held.m_name         = held_setting;
		held.m_description  = "What the actions that are on put back.";
		held.m_store        = setting_store_t::state;

		m_config       = &config;
		m_held_setting = find_or_add( config, held );
		if( m_held_setting == invalid_setting )
			return false;

		m_path = folder.empty( ) ? std::string{ } : folder + "/" + file_name;
		std::string      text;
		const own_file_t found = m_path.empty( ) ? own_file_t::missing : read_own_file( m_path, text );
		if( found == own_file_t::locked ) {
			m_read_only = true;
		}
		else if( found == own_file_t::read ) {
			json::value_t root;
			const bool    parsed = json::parse( text.data( ), text.size( ), root );
			m_read_only          = parsed && json::integer( root, "version" ) > file_version;

			// a broken one is kept for the player; the next edit starts a new one.
			if( !parse_actions( text.c_str( ), m_actions ) )
				move_aside( m_path );
		}
		else if( parse_actions( config.text( setting ), m_actions ) && !m_actions.empty( ) ) {
			// once: the list the setting held moves to the file, then the setting goes.
			if( !m_path.empty( ) && !write_file_durable( m_path, actions_text( m_actions ) ) )
				return true;
		}

		if( !m_path.empty( ) && !m_read_only && config.text( setting )[ 0 ] )
			config.reset( setting );

		++m_serial;
		return true;
	}

	void CustomActions::remove( ) {
		m_path.clear( );
		m_config    = nullptr;
		m_read_only = false;
		m_actions.clear( );
		m_remaps.clear( );
		m_active.clear( );
	}

	bool CustomActions::changed( ) {
		++m_serial;
		if( !m_path.empty( ) && !m_read_only )
			write_file_durable( m_path, actions_text( m_actions ) );

		return true;
	}

	// -- the list --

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
		const std::string start = kept_name( base );
		std::string       name  = start;

		for( std::size_t number = 2; name_taken( name ); ++number )
			name = kept_name( ( start + " " + std::to_string( number ) ).c_str( ) );

		return name;
	}

	bool CustomActions::name_taken( const std::string& name ) const {
		return std::any_of( m_actions.begin( ), m_actions.end( ),
		                    [ &name ]( const action_t& action ) { return action.m_name == name; } );
	}

	// -- the edits --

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
		if( step.m_kind == step_kind_t::key_remap && remappable( step.m_row, step.m_value ) )
			step.m_row = settings::engine_key_name( settings::key_named( step.m_row.c_str( ) ) );
		if( !action || step.m_row.empty( ) )
			return false;

		if( const char* refused = refusal_of( *action, step ) ) {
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
		if( !action || index >= action->m_steps.size( ) || !value )
			return false;

		step_t& step = action->m_steps[ index ];
		if( step.m_kind == step_kind_t::game_action || step.m_kind == step_kind_t::key_remap )
			return false;

		restore( id );
		step.m_value = value;

		return changed( );
	}

	bool CustomActions::set_remap_key( std::uint32_t id, std::size_t index, std::int32_t code ) {
		action_t*   action = action_of( id );
		const char* key    = settings::engine_key_name( code );
		if( !action || index >= action->m_steps.size( ) || !key )
			return false;

		step_t& step = action->m_steps[ index ];
		if( step.m_kind != step_kind_t::key_remap || !remappable( key, step.m_value ) )
			return false;
		if( contains_step( *action, step_kind_t::key_remap, key ) )
			return false;

		restore( id );
		step.m_row = key;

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

	// -- a key press --

	bool CustomActions::holds( const action_t& action ) const {
		if( !m_targets.m_possible )
			return settings::condition_holds( action.m_condition, settings::only_in::every );

		return settings::condition_holds( action.m_condition, m_targets.m_possible( m_targets.m_context ) );
	}

	// each step through its row's own way in; keep: what to put back later. a row that refused (locked,
	// practice_only in Run mode) keeps nothing.
	CustomActions::active_t CustomActions::apply( const action_t& action, bool keep ) {
		active_t active;
		active.m_id = action.m_id;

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

			// its value from before, then the new one.
			std::string before;
			std::string cvar;
			const bool  known    = keep && m_targets.m_read && m_targets.m_read( m_targets.m_context, step, before );
			const bool  has_cvar = known && step.m_kind == step_kind_t::option && m_targets.m_cvar_text &&
			                      m_targets.m_cvar_text( m_targets.m_context, step.m_row.c_str( ), cvar );
			const bool set = m_targets.m_write && m_targets.m_write( m_targets.m_context, step, step.m_value.c_str( ) );
			if( set && known )
				active.m_saved.push_back( { step.m_kind, step.m_row, before } );
			if( set && has_cvar )
				active.m_cvars.push_back( { step.m_row, cvar } );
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
				m_targets.m_write( m_targets.m_context, *saved, saved->m_value.c_str( ) );
		}

		if( active->m_remapped )
			m_remaps.remove( id );
		if( !active->m_game_action.empty( ) )
			run_command( release_of( active->m_game_action ).c_str( ) );

		m_active.erase( std::remove_if( m_active.begin( ), m_active.end( ),
		                                [ id ]( const active_t& each ) { return each.m_id == id; } ),
		                m_active.end( ) );
		keep_held( );
	}

	// -- a game that ends with one on --

	// what is on now, as the held setting has it: an action each, whose steps are the values from before.
	void CustomActions::keep_held( ) {
		if( !m_config )
			return;

		std::vector< action_t > held;

		for( const active_t& active : m_active ) {
			if( active.m_saved.empty( ) )
				continue;

			action_t& action = held.emplace_back( );
			action.m_id      = active.m_id;
			action.m_name    = "held";
			action.m_steps   = active.m_saved;
		}

		m_config->set_text( m_held_setting, held.empty( ) ? "" : trim( actions_text( held ) ).c_str( ) );
	}

	void CustomActions::put_back_held( ) {
		std::vector< action_t > held;

		if( !m_config || !parse_actions( m_config->text( m_held_setting ), held ) )
			return;

		// the last one on goes back first.
		for( auto action = held.rbegin( ); action != held.rend( ); ++action )
			put_back( action->m_steps );

		m_config->set_text( m_held_setting, "" );
	}

	void CustomActions::end_all( ) {
		for( auto active = m_active.rbegin( ); active != m_active.rend( ); ++active )
			put_back( active->m_saved );

		m_active.clear( );
		m_remaps.clear( );
		keep_held( );
	}

	void CustomActions::put_back( const std::vector< step_t >& saved ) {
		for( auto step = saved.rbegin( ); step != saved.rend( ); ++step ) {
			if( step->m_kind == step_kind_t::setting ) {
				set_directly( *step );
				continue;
			}

			// the options take a value once they were read.
			std::string now;

			if( m_targets.m_read && m_targets.m_write && m_targets.m_read( m_targets.m_context, *step, now ) )
				m_targets.m_write( m_targets.m_context, *step, step->m_value.c_str( ) );
		}
	}

	// a row's setting without its lock: no map runs, and the value is the player's own.
	bool CustomActions::set_directly( const step_t& step ) {
		const setting_id_t    setting = m_config->find( step.m_row.c_str( ) );
		const setting_info_t* info    = m_config->info( setting );

		if( !info )
			return false;

		if( info->m_type == setting_type_t::choice )
			return m_config->set_text( setting, step.m_value.c_str( ) );

		double number{ };
		if( !parse_decimal( step.m_value, number ) )
			return false;

		switch( info->m_type ) {
		case setting_type_t::toggle:
			return m_config->set_toggle( setting, number != 0.0 );

		case setting_type_t::integer:
			return m_config->set_integer( setting, static_cast< std::int32_t >( number ) );

		case setting_type_t::decimal:
			return m_config->set_decimal( setting, static_cast< float >( number ) );

		default:
			return false;
		}
	}

	// shortcut: with a snap armed before the action came on, a cvar both hold gets the snap's value, until the
	// holders are kept in one list by age.
	void CustomActions::add_held( player_cvars_t& held ) const {
		for( auto active = m_active.rbegin( ); active != m_active.rend( ); ++active )
			held.insert( held.end( ), active->m_cvars.rbegin( ), active->m_cvars.rend( ) );
	}

	pressed_t CustomActions::press( std::uint32_t id, bool pressed ) {
		const action_t* action = find( id );
		if( !action )
			return pressed_t::unknown;

		const bool on   = active( id );
		const bool once = action->m_mode == mode_t::press;

		// a toggle ends at its next press, the others as the key comes up. that works wherever the player
		// is, so a key let go of where the condition doesn't hold still ends it.
		const bool ends = on && pressed == ( action->m_mode == mode_t::toggle );
		if( ends ) {
			restore( id );
			return once ? pressed_t::released : pressed_t::restored;
		}

		// a release with nothing to end, or a second key on an action that is held.
		if( !pressed || ( on && !once ) )
			return pressed_t::nothing;
		if( !holds( *action ) )
			return pressed_t::elsewhere;

		// a press's steps stay; only its game action and its remaps end with the key.
		restore( id );
		const active_t started = apply( *action, !once );
		if( !once || !started.m_game_action.empty( ) || started.m_remapped )
			m_active.push_back( started );

		keep_held( );

		return pressed_t::applied;
	}
}
