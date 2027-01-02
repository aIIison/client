#include "custom_actions.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "demos/demo_stamps.h"
#include "find_or_add.h"
#include "files.h"
#include "game_options/game_options_screen.h"
#include "game_options/old_keys.h"
#include "json.h"
#include "settings/feature_settings.h"
#include "settings/held_values.h"
#include "settings/open_settings.h"
#include "settings/settings_keys.h"
#include "step_rows.h"
#include "text.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <iterator>
#include <utility>

// the custom actions: their file, their edits, and what a key press does with one.
namespace p2sr::custom_actions {
	using game_options::GameOptionsScreen;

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
			if( code == sdk::KEY_NONE || code == sdk::KEY_ESCAPE )
				return false;

			return action.size( ) > 1 && action[ 0 ] == '+';
		}

		// "-duck" for "+duck".
		std::string release_of( const std::string& command ) {
			return "-" + command.substr( 1 );
		}

		// who asks the console for a step's command: its action, or the client while none runs.
		command_asker_t asker_of( std::uint32_t action ) noexcept {
			if( action == 0 )
				return { command_origin_t::client };

			return { command_origin_t::action, static_cast< std::int32_t >( action ) };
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

				// a command or a switch from before may have another name now. one set off stays: what off does changed.
				const bool sets = step.m_kind == step_kind_t::setting && step.m_value != "0";
				if( sets || step.m_kind == step_kind_t::game_action || step.m_kind == step_kind_t::option )
					step.m_row = game_options::current_command( step.m_row );
				else if( step.m_kind == step_kind_t::key_remap )
					step.m_value = game_options::current_command( step.m_value );

				if( known && !step.m_row.empty( ) && step_fits( action, step ) )
					action.m_steps.push_back( step );
			}
		}

		// an item's texts under a name; none when it has no such list.
		std::vector< std::string > read_texts( const json::value_t& item, const char* name ) {
			std::vector< std::string > texts;
			const json::value_t*       list = json::member( item, name );

			if( !list || list->m_type != json::type_t::array )
				return texts;

			for( const json::value_t& each : list->m_items ) {
				if( each.m_type == json::type_t::string && !each.m_text.empty( ) )
					texts.push_back( each.m_text );
			}

			return texts;
		}

		// the keys an action has for itself, by the engine's names for them.
		void read_keys( const json::value_t& item, action_t& action ) {
			for( const std::string& name : read_texts( item, "keys" ) ) {
				const std::int32_t code = settings::key_named( name.c_str( ) );
				if( code != sdk::KEY_NONE && ownable( code ) )
					action.m_keys.push_back( code );
			}
		}

		void write_texts( json::Writer& out, const char* name, const std::vector< std::string >& texts ) {
			if( texts.empty( ) )
				return;

			out.key( name );
			out.begin_array( );
			for( const std::string& text : texts )
				out.string( text );

			out.end_array( );
		}

		// where an action works, and the keys it has only there.
		void write_place( json::Writer& out, const action_t& action ) {
			std::vector< std::string > keys;
			for( const std::int32_t code : action.m_keys )
				keys.push_back( settings::engine_key_name( code ) );

			out.member( "only_in", settings::condition_words( action.m_place.m_where ) );
			write_texts( out, "maps", action.m_place.m_maps );
			write_texts( out, "keys", keys );

			if( action.m_runs_too )
				out.member( "runs_too", true );
		}

		// one action of the file; false when it can't be read.
		bool read_action( const json::value_t& item, action_t& action ) {
			const std::int64_t id = json::integer( item, "id" );
			if( id <= 0 || id > 0xFFFFFFFF || !parse_mode( json::text( item, "mode" ), action.m_mode ) )
				return false;

			action.m_id   = static_cast< std::uint32_t >( id );
			action.m_name = kept_name( json::text( item, "name" ).c_str( ) );
			read_steps( item, action );

			// where it works, and its keys there.
			action.m_place.m_where = settings::parse_condition( json::text( item, "only_in" ).c_str( ) );
			action.m_place.m_maps  = read_texts( item, "maps" );
			action.m_runs_too      = json::boolean( item, "runs_too" );
			read_keys( item, action );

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

	bool operator==( const action_t& left, const action_t& right ) noexcept {
		const auto same_step = []( const step_t& one, const step_t& other ) {
			return one.m_kind == other.m_kind && one.m_row == other.m_row && one.m_value == other.m_value;
		};

		const bool named  = left.m_id == right.m_id && left.m_name == right.m_name && left.m_mode == right.m_mode;
		const bool placed = left.m_place.m_where == right.m_place.m_where &&
		                    left.m_place.m_maps == right.m_place.m_maps;
		const bool keyed = left.m_keys == right.m_keys && left.m_runs_too == right.m_runs_too;

		return named && placed && keyed &&
		       std::equal( left.m_steps.begin( ), left.m_steps.end( ), right.m_steps.begin( ), right.m_steps.end( ),
		                   same_step );
	}

	// -- the file --

	std::string actions_text( const std::vector< action_t >& actions ) {
		json::Writer out;
		out.begin_object( );
		out.member( "version", static_cast< std::int64_t >( CustomActions::file_version ) );
		out.key( "actions" );
		out.begin_array( );

		for( const action_t& action : actions ) {
			out.begin_object( );
			out.member( "id", static_cast< std::int64_t >( action.m_id ) );
			out.member( "name", action.m_name );
			out.member( "mode", mode_word( action.m_mode ) );
			write_place( out, action );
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

	CustomActions::CustomActions( ) : SelfAdding{ "custom_actions", stage_t::settings } {
	}

	CustomActions::~CustomActions( ) {
		remove( );
	}

	void CustomActions::install( ) {
		// the setting that held the list before.
		setting_info_t old{ };
		old.m_name        = list_setting;
		old.m_owner       = "client";
		old.m_section     = "Custom actions";
		old.m_label       = "Custom actions";
		old.m_description = "Where the actions were kept before custom_actions.json.";
		old.m_type        = setting_type_t::text;

		const setting_id_t setting = find_or_add( config( ), old );

		if( setting == invalid_setting ) {
			fail( "the config refused their setting" );
			return;
		}

		read( setting );

		// a number's two values, once chosen, wait for their key on Keys & mouse.
		get< settings::OpenSettings >( ).screen( ).set_value_capture(
		    component_callback< &GameOptionsScreen::capture_setting_bind >, &client( ) );
	}

	void CustomActions::read( setting_id_t old_list ) {
		// without a folder the list lives in memory only.
		const std::string& folder = client( ).user_data( );
		m_path                    = folder.empty( ) ? std::string{ } : folder + "/" + file_name;

		std::string      text;
		const own_file_t found = m_path.empty( ) ? own_file_t::missing : read_own_file( m_path, text );
		if( found == own_file_t::locked )
			m_read_only = true;
		else if( found == own_file_t::read ) {
			json::value_t root;
			const bool    parsed = json::parse( text.data( ), text.size( ), root );
			m_read_only          = parsed && json::integer( root, "version" ) > file_version;

			// a broken one is kept for the player; the next edit starts a new one.
			if( !parse_actions( text.c_str( ), m_actions ) )
				move_aside( m_path );
		}
		else if( parse_actions( config( ).text( old_list ), m_actions ) && !m_actions.empty( ) ) {
			// once: the list the setting held moves to the file, then the setting goes.
			if( !m_path.empty( ) && !write_file_durable( m_path, actions_text( m_actions ) ) )
				return;
		}

		if( !m_path.empty( ) && !m_read_only && config( ).text( old_list )[ 0 ] )
			config( ).reset( old_list );

		follow_filter( );
		find_ready( );
	}

	void CustomActions::remove( ) {
		// a change that didn't get into the file has its last chance now.
		if( m_unsaved )
			write( );

		m_path.clear( );
		m_read_only = false;
		m_unsaved   = false;
		m_actions.clear( );
		m_ready.clear( );
		m_held_keys.clear( );
		m_remaps.clear( );
		m_active.clear( );
		set_filter( false );
	}

	bool CustomActions::changed( ) {
		follow_filter( );
		find_ready( );
		write( );

		return true;
	}

	void CustomActions::write( ) {
		if( !m_path.empty( ) && !m_read_only )
			m_unsaved = !write_file_durable( m_path, actions_text( m_actions ) );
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
			action->m_mode  = copy.m_mode;
			action->m_place = copy.m_place;
			action->m_steps = copy.m_steps;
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

		action->m_place.m_where = condition & settings::only_in::every;
		return changed( );
	}

	bool CustomActions::set_maps( std::uint32_t id, const std::vector< std::string >& maps ) {
		action_t* action = action_of( id );
		if( !action )
			return false;

		action->m_place.m_maps = maps;
		return changed( );
	}

	bool CustomActions::add_key( std::uint32_t id, std::int32_t code ) {
		action_t* action = action_of( id );
		if( !action || !ownable( code ) )
			return false;

		// one it has already.
		std::vector< std::int32_t >& keys = action->m_keys;
		if( std::find( keys.begin( ), keys.end( ), code ) != keys.end( ) )
			return true;

		keys.push_back( code );
		return changed( );
	}

	bool CustomActions::remove_key( std::uint32_t id, std::int32_t code ) {
		action_t* action = action_of( id );
		if( !action )
			return false;

		const auto found = std::find( action->m_keys.begin( ), action->m_keys.end( ), code );
		if( found == action->m_keys.end( ) )
			return false;

		action->m_keys.erase( found );
		return changed( );
	}

	bool CustomActions::set_runs_too( std::uint32_t id, bool runs_too ) {
		action_t* action = action_of( id );
		if( !action )
			return false;

		action->m_runs_too = runs_too;
		return changed( );
	}

	bool CustomActions::put( std::size_t index, const action_t& action ) {
		restore( action.m_id );

		if( action_t* const now = action_of( action.m_id ) ) {
			*now = action;
			return changed( );
		}

		if( m_actions.size( ) >= max_actions )
			return false;

		const auto at = static_cast< std::ptrdiff_t >( std::min( index, m_actions.size( ) ) );
		m_actions.insert( m_actions.begin( ) + at, action );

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

	// -- its steps --

	bool CustomActions::read_step( const step_t& step, std::string& value ) {
		return custom_actions::read_step( config( ), get< GameOptionsScreen >( ).model( ), step, value );
	}

	bool CustomActions::write_step( const step_t& step, const char* value ) {
		const CommandWatch::SourceScope from{ game( ).command_watch( ), asker_of( m_running ) };

		return custom_actions::write_step( config( ), get< settings::OpenSettings >( ).screen( ).model( ),
		                                   get< GameOptionsScreen >( ).model( ), step, value );
	}

	bool CustomActions::run_step_command( const char* command ) {
		const CommandWatch::SourceScope from{ game( ).command_watch( ), asker_of( m_running ) };

		return game( ).run_command( command );
	}

	void CustomActions::run_command( std::uint32_t id, const char* command ) {
		const std::uint32_t before = std::exchange( m_running, id );
		run_step_command( command );
		m_running = before;
	}

	// -- a key press --

	bool CustomActions::holds( const action_t& action ) const {
		return works_here( action.m_place, get< settings::FeatureSettings >( ).here( ) );
	}

	// each step through its row's own way in; keep: it goes back later.
	CustomActions::active_t CustomActions::apply( const action_t& action, bool keep, std::int32_t key ) {
		active_t active;
		active.m_id = action.m_id;
		m_running   = action.m_id;

		for( std::size_t index = 0; index < action.m_steps.size( ); ++index ) {
			const step_t& step = action.m_steps[ index ];

			if( step.m_kind == step_kind_t::game_action ) {
				const bool  held    = step.m_row[ 0 ] == '+';
				std::string command = step.m_row;

				// a "+" command has its key's code after it, as the engine sends a bind's.
				if( held && key != sdk::KEY_NONE )
					command += " " + std::to_string( key );

				const bool sent = run_step_command( command.c_str( ) );

				// only a "+" command has something to let go of.
				if( sent && held )
					active.m_game_action = command;

				if( !sent )
					active.m_refused |= 1u << index;

				continue;
			}

			if( step.m_kind == step_kind_t::key_remap ) {
				m_remaps.add( action.m_id, settings::key_named( step.m_row.c_str( ) ), step.m_value );
				follow_filter( );
				active.m_remapped = true;
				continue;
			}

			if( !set_value( step, action.m_id, keep ) )
				active.m_refused |= 1u << index;
		}

		m_running = 0;

		return active;
	}

	// a row that refused (locked, practice_only in Run mode) holds nothing: false.
	bool CustomActions::set_value( const step_t& step, std::uint32_t id, bool keep ) {
		std::string before;

		if( !keep || !read_step( step, before ) )
			return write_step( step, step.m_value.c_str( ) );

		// the player's own value is kept while the action has it.
		const settings::held_kind_t kind   = step.m_kind == step_kind_t::option ? settings::held_kind_t::option
		                                                                        : settings::held_kind_t::row;
		settings::HeldValues&       values = get< settings::HeldValues >( );
		std::string                 sent;

		const settings::HeldValues::change_t change = values.begin( id, kind, step.m_row.c_str( ) );

		const bool set = write_step( step, step.m_value.c_str( ) );

		if( set )
			sent_text( config( ), get< GameOptionsScreen >( ).model( ), step, sent );

		values.end( change, sent );

		return set;
	}

	void CustomActions::restore( std::uint32_t id, const trigger_t& trigger ) {
		active_t* active = find_active( id );
		if( !active )
			return;

		m_running = id;

		get< settings::HeldValues >( ).release( id );

		if( active->m_remapped ) {
			m_remaps.remove( id );
			follow_filter( );
		}

		if( !active->m_game_action.empty( ) )
			run_command( id, release_of( active->m_game_action ).c_str( ) );

		m_running = 0;

		const std::uint32_t refused = active->m_refused;
		m_active.erase( std::remove_if( m_active.begin( ), m_active.end( ),
		                                [ id ]( const active_t& each ) { return each.m_id == id; } ),
		                m_active.end( ) );

		if( const action_t* const action = find( id ) )
			tell( *action, action->m_mode == mode_t::press ? pressed_t::released : pressed_t::restored, trigger, refused );
	}

	void CustomActions::tell( const action_t& action, pressed_t result, const trigger_t& trigger,
	                          std::uint32_t refused ) {
		run_t run;
		run.m_action  = &action;
		run.m_result  = result;
		run.m_trigger = trigger;

		// what each row is at now.
		if( result != pressed_t::elsewhere ) {
			for( std::size_t index = 0; index < action.m_steps.size( ); ++index ) {
				const step_t&         step = action.m_steps[ index ];
				run_t::step_result_t& done = run.m_steps.emplace_back( );

				done.m_refused = ( refused >> index & 1u ) != 0;

				if( step.m_kind == step_kind_t::setting )
					sent_text( config( ), get< GameOptionsScreen >( ).model( ), step, done.m_now );
			}
		}

		get< demos::DemoStamps >( ).action_ran( action.m_id, run_text( run ) );
	}

	pressed_t CustomActions::press( std::uint32_t id, bool pressed, std::int32_t key ) {
		const action_t* action = find( id );
		if( !action )
			return pressed_t::unknown;

		const bool      on   = active( id );
		const bool      once = action->m_mode == mode_t::press;
		const trigger_t trigger{ true, key };

		// a toggle ends at its next press, the others as the key comes up. that works wherever the player
		// is, so a key let go of where the condition doesn't hold still ends it.
		const bool ends = on && pressed == ( action->m_mode == mode_t::toggle );
		if( ends ) {
			restore( id, trigger );
			return once ? pressed_t::released : pressed_t::restored;
		}

		// a release with nothing to end, or a second key on an action that is held.
		if( !pressed || ( on && !once ) )
			return pressed_t::nothing;

		if( !holds( *action ) ) {
			tell( *action, pressed_t::elsewhere, trigger, 0 );
			return pressed_t::elsewhere;
		}

		// a press's steps stay; only its game action and its remaps end with the key.
		restore( id, trigger );
		const active_t started = apply( *action, !once, key );
		if( !once || !started.m_game_action.empty( ) || started.m_remapped )
			m_active.push_back( started );

		tell( *action, pressed_t::applied, trigger, started.m_refused );

		return pressed_t::applied;
	}
}
