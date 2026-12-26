// the mod API's functions (sdk/p2sr_mod.h), over the client's own services.
#include "client_ids.h"
#include "demos/plugin_data_host.h"
#include "fullgame/fullgame.h"
#include "mod_instance.h"
#include "run/timer.h"
#include "text.h"
#include "version.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace p2sr::mods {
	namespace {
		constexpr std::size_t max_store_key{ 64 };
		constexpr std::size_t max_store_value{ 4096 };
	}

	// the API's static functions reach the loader's private parts through this.
	struct api_access_t {
		using instance_t = ModLoader::instance_t;

		static instance_t* of( p2sr_mod_t* mod ) noexcept {
			return mod ? reinterpret_cast< instance_t::slot_t* >( mod )->m_instance : nullptr;
		}

		static const mod_services_t& services( instance_t* instance ) noexcept {
			return instance->m_loader->m_services;
		}

		static ModLoader& loader( instance_t* instance ) noexcept {
			return *instance->m_loader;
		}

		// -- what several of them need --

		static p2sr_bool_t answer( bool yes ) noexcept {
			return yes ? P2SR_TRUE : P2SR_FALSE;
		}

		static bool valid_name( const char* name ) noexcept {
			return valid_identifier( name, 1, 48 );
		}

		static bool known_event( p2sr_event_t event ) noexcept {
			return event >= 0 && event < P2SR_EVENT_COUNT;
		}

		static bool listed( const std::vector< std::string >& ids, const std::string& id ) {
			return std::find( ids.begin( ), ids.end( ), id ) != ids.end( );
		}

		// -- logging --

		static void P2SR_CALL log( p2sr_mod_t* mod, p2sr_log_level_t level, const char* text ) {
			const char* prefix = "";
			if( level == P2SR_LOG_ERROR )
				prefix = "error: ";
			else if( level == P2SR_LOG_WARNING )
				prefix = "warning: ";

			if( instance_t* instance = of( mod ) )
				instance->log( prefix, text );
		}

		// -- events and state --

		static p2sr_bool_t P2SR_CALL add_listener( p2sr_mod_t* mod, p2sr_event_t event, p2sr_event_fn_t listener,
		                                           void* context ) {
			instance_t* instance = of( mod );
			if( !instance || !listener || !known_event( event ) )
				return P2SR_FALSE;

			auto& table = instance->m_listeners[ static_cast< std::size_t >( event ) ];
			for( const instance_t::listener_t& existing : table ) {
				if( existing.m_function == listener && existing.m_context == context )
					return P2SR_FALSE;
			}

			// the first free place.
			for( instance_t::listener_t& slot : table ) {
				if( slot.m_function )
					continue;

				slot = { listener, context };
				loader( instance ).update_listeners( );

				return P2SR_TRUE;
			}

			return P2SR_FALSE;
		}

		static void P2SR_CALL remove_listener( p2sr_mod_t* mod, p2sr_event_t event, p2sr_event_fn_t listener,
		                                       void* context ) {
			instance_t* instance = of( mod );
			if( !instance || !known_event( event ) )
				return;

			for( instance_t::listener_t& slot : instance->m_listeners[ static_cast< std::size_t >( event ) ] ) {
				if( slot.m_function == listener && slot.m_context == context )
					slot = { };
			}

			loader( instance ).update_listeners( );
		}

		static p2sr_bool_t P2SR_CALL event_available( p2sr_mod_t* mod, p2sr_event_t event ) {
			instance_t*   instance = of( mod );
			const Events* events   = instance ? services( instance ).m_events : nullptr;
			return answer( events && known_event( event ) && events->available( static_cast< event_t >( event ) ) );
		}

		static const p2sr_game_state_t* P2SR_CALL game_state( p2sr_mod_t* mod ) {
			instance_t* instance = of( mod );
			return instance ? &loader( instance ).m_state : nullptr;
		}

		static p2sr_run_mode_t P2SR_CALL run_mode( p2sr_mod_t* mod ) {
			instance_t* instance = of( mod );
			const bool  practice = instance && loader( instance ).m_mode == run_mode_t::practice;
			return practice ? P2SR_RUN_MODE_PRACTICE : P2SR_RUN_MODE_RUN;
		}

		// -- console --

		static void P2SR_CALL run_command( void* context, std::int32_t count, const char* const* arguments ) {
			const instance_t::command_t& command = *static_cast< instance_t::command_t* >( context );
			instance_t&                  owner   = *command.m_owner;
			if( !owner.m_loader->allowed( owner ) ) {
				owner.log( "", "this mod is off in Run mode" );
				return;
			}

			command.m_callback( command.m_context, count, arguments );
		}

		static p2sr_bool_t P2SR_CALL add_command( p2sr_mod_t* mod, const p2sr_command_info_t* info ) {
			instance_t* instance = of( mod );
			ModConsole* console  = instance ? services( instance ).m_console : nullptr;
			if( !console || !info )
				return P2SR_FALSE;

			if( !info->m_callback || !valid_name( info->m_name ) )
				return P2SR_FALSE;

			// the console keeps a pointer to it, so it is stored before it is added.
			instance_t::command_t added{ };
			added.m_name     = instance->prefixed( info->m_name );
			added.m_callback = info->m_callback;
			added.m_context  = info->m_context;
			added.m_owner    = instance;
			instance->m_commands.push_back( std::move( added ) );

			instance_t::command_t& command = instance->m_commands.back( );
			const char*            help    = info->m_help ? info->m_help : "";
			if( console->add_command( command.m_name.c_str( ), help, &run_command, &command ) )
				return P2SR_TRUE;

			instance->m_commands.pop_back( );
			return P2SR_FALSE;
		}

		static p2sr_cvar_t P2SR_CALL add_cvar( p2sr_mod_t* mod, const p2sr_cvar_info_t* info ) {
			instance_t* instance = of( mod );
			ModConsole* console  = instance ? services( instance ).m_console : nullptr;
			if( !console || !info || !valid_name( info->m_name ) )
				return 0;

			const std::string name  = instance->prefixed( info->m_name );
			const char*       help  = info->m_help ? info->m_help : "";
			const char*       value = info->m_default ? info->m_default : "";
			if( !console->add_cvar( name.c_str( ), help, value ) )
				return 0;

			instance->m_cvars.push_back( { name, {} } );
			return static_cast< p2sr_cvar_t >( instance->m_cvars.size( ) );
		}

		// a mod's cvar with its value read now; null for a handle it doesn't have.
		static instance_t::cvar_t* cvar( instance_t* instance, p2sr_cvar_t handle ) {
			ModConsole* console = instance ? services( instance ).m_console : nullptr;
			if( !console || handle == 0 || handle > instance->m_cvars.size( ) )
				return nullptr;

			instance_t::cvar_t& found = instance->m_cvars[ handle - 1 ];
			const char*         text  = console->cvar_text( found.m_name.c_str( ) );
			found.m_text              = text ? text : "";

			return &found;
		}

		static std::int32_t P2SR_CALL cvar_integer( p2sr_mod_t* mod, p2sr_cvar_t handle ) {
			const instance_t::cvar_t* found = cvar( of( mod ), handle );
			return found ? static_cast< std::int32_t >( std::strtol( found->m_text.c_str( ), nullptr, 10 ) ) : 0;
		}

		static float P2SR_CALL cvar_decimal( p2sr_mod_t* mod, p2sr_cvar_t handle ) {
			const instance_t::cvar_t* found = cvar( of( mod ), handle );
			return found ? std::strtof( found->m_text.c_str( ), nullptr ) : 0.0f;
		}

		static const char* P2SR_CALL cvar_text( p2sr_mod_t* mod, p2sr_cvar_t handle ) {
			const instance_t::cvar_t* found = cvar( of( mod ), handle );
			return found ? found->m_text.c_str( ) : "";
		}

		static p2sr_bool_t P2SR_CALL set_cvar_text( p2sr_mod_t* mod, p2sr_cvar_t handle, const char* value ) {
			instance_t*               instance = of( mod );
			const instance_t::cvar_t* found    = cvar( instance, handle );
			if( !found || !value )
				return P2SR_FALSE;

			return answer( services( instance ).m_console->set_cvar_text( found->m_name.c_str( ), value ) );
		}

		// -- settings --

		// the config, when the setting is the mod's own; null otherwise.
		static Config* config_of( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			instance_t* instance = of( mod );
			if( !instance )
				return nullptr;

			const std::vector< setting_id_t >& own   = instance->m_settings;
			const bool                         owned = std::find( own.begin( ), own.end( ), setting ) != own.end( );
			return owned ? services( instance ).m_config : nullptr;
		}

		static p2sr_setting_t P2SR_CALL add_setting( p2sr_mod_t* mod, const p2sr_setting_info_t* info ) {
			instance_t* instance = of( mod );
			if( !instance || !info )
				return P2SR_INVALID_SETTING;

			if( !services( instance ).m_config || !valid_name( info->m_name ) )
				return P2SR_INVALID_SETTING;

			if( !info->m_description || !info->m_description[ 0 ] )
				return P2SR_INVALID_SETTING;

			if( info->m_type < 0 || info->m_type > P2SR_SETTING_KEY )
				return P2SR_INVALID_SETTING;

			// grouped under the mod's id in the settings screen.
			setting_info_t setting{ };
			setting.m_name         = keep_text( instance->prefixed( info->m_name ) );
			setting.m_owner        = keep_text( instance->m_manifest.m_id );
			setting.m_section      = info->m_section ? keep_text( info->m_section ) : nullptr;
			setting.m_label        = keep_text( info->m_label && info->m_label[ 0 ] ? info->m_label : info->m_name );
			setting.m_description  = keep_text( info->m_description );
			setting.m_type         = static_cast< setting_type_t >( info->m_type );
			setting.m_default      = info->m_default;
			setting.m_minimum      = info->m_minimum;
			setting.m_maximum      = info->m_maximum;
			setting.m_default_text = info->m_default_text ? keep_text( info->m_default_text ) : nullptr;

			const setting_id_t id = services( instance ).m_config->add( setting );
			if( id == invalid_setting )
				return P2SR_INVALID_SETTING;

			instance->m_settings.push_back( id );
			return id;
		}

		static p2sr_bool_t P2SR_CALL setting_toggle( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			const Config* config = config_of( mod, setting );
			return answer( config && config->toggle( setting ) );
		}

		static std::int32_t P2SR_CALL setting_integer( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			const Config* config = config_of( mod, setting );
			return config ? config->integer( setting ) : 0;
		}

		static float P2SR_CALL setting_decimal( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			const Config* config = config_of( mod, setting );
			return config ? config->decimal( setting ) : 0.0f;
		}

		static std::int32_t P2SR_CALL setting_key( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			const Config* config = config_of( mod, setting );
			return config ? config->key( setting ) : 0;
		}

		static const char* P2SR_CALL setting_text( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			const Config* config = config_of( mod, setting );
			if( !config )
				return "";

			std::string& kept = of( mod )->m_setting_text;
			kept              = config->text( setting );

			return kept.c_str( );
		}

		static p2sr_bool_t P2SR_CALL set_setting_toggle( p2sr_mod_t* mod, p2sr_setting_t setting, p2sr_bool_t value ) {
			Config* config = config_of( mod, setting );
			return answer( config && config->set_toggle( setting, value != P2SR_FALSE ) );
		}

		static p2sr_bool_t P2SR_CALL set_setting_integer( p2sr_mod_t* mod, p2sr_setting_t setting,
		                                                  std::int32_t value ) {
			Config* config = config_of( mod, setting );
			return answer( config && config->set_integer( setting, value ) );
		}

		static p2sr_bool_t P2SR_CALL set_setting_decimal( p2sr_mod_t* mod, p2sr_setting_t setting, float value ) {
			Config* config = config_of( mod, setting );
			return answer( config && config->set_decimal( setting, value ) );
		}

		static p2sr_bool_t P2SR_CALL set_setting_key( p2sr_mod_t* mod, p2sr_setting_t setting, std::int32_t value ) {
			Config* config = config_of( mod, setting );
			return answer( config && config->set_key( setting, value ) );
		}

		static p2sr_bool_t P2SR_CALL set_setting_text( p2sr_mod_t* mod, p2sr_setting_t setting, const char* value ) {
			Config* config = config_of( mod, setting );
			return answer( config && value && config->set_text( setting, value ) );
		}

		static p2sr_bool_t P2SR_CALL add_setting_listener( p2sr_mod_t* mod, p2sr_setting_fn_t listener,
		                                                   void* context ) {
			instance_t* instance = of( mod );
			if( !instance || !listener )
				return P2SR_FALSE;

			for( const instance_t::setting_listener_t& existing : instance->m_setting_listeners ) {
				if( existing.m_function == listener && existing.m_context == context )
					return P2SR_FALSE;
			}

			instance->m_setting_listeners.push_back( { listener, context } );
			return P2SR_TRUE;
		}

		static void P2SR_CALL remove_setting_listener( p2sr_mod_t* mod, p2sr_setting_fn_t listener, void* context ) {
			instance_t* instance = of( mod );
			if( !instance )
				return;

			const auto same = [ & ]( const instance_t::setting_listener_t& existing ) {
				return existing.m_function == listener && existing.m_context == context;
			};
			auto& listeners = instance->m_setting_listeners;
			listeners.erase( std::remove_if( listeners.begin( ), listeners.end( ), same ), listeners.end( ) );
		}

		// -- the UI --

		static bool local_id( const char* id ) noexcept {
			return valid_identifier( id, 1, 32 );
		}

		// a document inside the mod's folder.
		static bool relative_document( const char* path ) {
			const std::string text = path ? path : "";
			if( text.empty( ) || text[ 0 ] == '/' )
				return false;

			// a drive letter.
			if( text.size( ) >= 2 && text[ 1 ] == ':' )
				return false;

			return text.find( '\\' ) == std::string::npos && text.find( ".." ) == std::string::npos;
		}

		static p2sr_bool_t P2SR_CALL add_screen( p2sr_mod_t* mod, const p2sr_screen_info_t* info ) {
			instance_t* instance = of( mod );
			if( !instance || !info )
				return P2SR_FALSE;

			if( !local_id( info->m_id ) || !relative_document( info->m_document ) )
				return P2SR_FALSE;

			const std::string id = instance->prefixed( info->m_id );
			if( client_id( id ) || listed( instance->m_screens, id ) )
				return P2SR_FALSE;

			const std::string document = instance->m_folder + "/" + info->m_document;
			Ui*               ui       = services( instance ).m_ui;
			if( ui && !ui->add_screen( id.c_str( ), document.c_str( ) ) )
				return P2SR_FALSE;

			instance->m_screens.push_back( id );
			return P2SR_TRUE;
		}

		static p2sr_bool_t P2SR_CALL open_screen( p2sr_mod_t* mod, const char* id ) {
			instance_t* instance = of( mod );
			if( !instance || !id )
				return P2SR_FALSE;

			const std::string full = instance->prefixed( id );
			if( !listed( instance->m_screens, full ) )
				return P2SR_FALSE;

			Ui* ui = services( instance ).m_ui;
			return answer( !ui || ui->open( full.c_str( ) ) || ui->showing( full.c_str( ) ) );
		}

		static void P2SR_CALL close_screen( p2sr_mod_t* mod, const char* id ) {
			instance_t* instance = of( mod );
			if( instance && id && services( instance ).m_ui )
				services( instance ).m_ui->close( instance->prefixed( id ).c_str( ) );
		}

		static p2sr_bool_t P2SR_CALL add_hud_element( p2sr_mod_t* mod, const p2sr_hud_element_info_t* info ) {
			instance_t* instance = of( mod );
			if( !instance || !info )
				return P2SR_FALSE;

			if( !local_id( info->m_id ) || !relative_document( info->m_document ) )
				return P2SR_FALSE;

			const std::string id = instance->prefixed( info->m_id );
			if( listed( instance->m_hud, id ) )
				return P2SR_FALSE;

			const std::string  document = instance->m_folder + "/" + info->m_document;
			const std::string& mod_name = instance->m_manifest.m_name;
			hud::HudRegistry*  registry = services( instance ).m_hud;
			Ui*                ui       = services( instance ).m_ui;

			// the HUD editor's picker lists it under the mod's name.
			hud::hud_element_t element{ id, document, info->m_label ? info->m_label : id, info->m_x, info->m_y, true };
			element.m_source = mod_name.empty( ) ? instance->m_manifest.m_id : mod_name;

			// the registry refuses an id longer than its settings allow; such an element still shows, without
			// settings of its own.
			const bool registered = registry && registry->add( element );
			if( !registered && ui ) {
				if( !ui->add_hud_element( id.c_str( ), document.c_str( ) ) )
					return P2SR_FALSE;

				ui->set_hud_element_position( id.c_str( ), info->m_x, info->m_y );
			}

			instance->m_hud.push_back( id );
			return P2SR_TRUE;
		}

		static void P2SR_CALL remove_hud_element( p2sr_mod_t* mod, const char* id ) {
			instance_t* instance = of( mod );
			if( !instance || !id )
				return;

			const std::string full = instance->prefixed( id );
			auto&             hud  = instance->m_hud;
			if( !listed( hud, full ) )
				return;

			hud.erase( std::remove( hud.begin( ), hud.end( ), full ), hud.end( ) );
			loader( instance ).drop_hud_element( full );
		}

		static p2sr_bool_t P2SR_CALL set_hud_element_visible( p2sr_mod_t* mod, const char* id, p2sr_bool_t visible ) {
			instance_t* instance = of( mod );
			if( !instance || !id )
				return P2SR_FALSE;

			const std::string full = instance->prefixed( id );
			if( !listed( instance->m_hud, full ) )
				return P2SR_FALSE;

			Ui* ui = services( instance ).m_ui;
			return answer( !ui || ui->set_hud_element_visible( full.c_str( ), visible != P2SR_FALSE ) );
		}

		// -- the values its documents show --

		// the value as {{ <mod id>.<name> }}.
		static bool bind_value( instance_t* instance, instance_t::value_t& value ) {
			if( !instance->model( ) )
				return false;

			Ui&              ui    = *services( instance ).m_ui;
			const ui_model_t model = instance->m_model;
			const char*      name  = value.m_name.c_str( );
			switch( value.m_type ) {
			case P2SR_VALUE_TOGGLE:
				return ui.bind_toggle( model, name, &value.m_toggle );

			case P2SR_VALUE_INTEGER:
				return ui.bind_integer( model, name, &value.m_integer );

			case P2SR_VALUE_DECIMAL:
				return ui.bind_decimal( model, name, &value.m_decimal );

			default:
				return ui.bind_text( model, name, value.m_text.data( ), value.m_text.size( ) );
			}
		}

		static p2sr_value_t P2SR_CALL add_value( p2sr_mod_t* mod, const char* name, p2sr_value_type_t type,
		                                         std::uint32_t text_capacity ) {
			instance_t* instance = of( mod );
			const bool  text     = type == P2SR_VALUE_TEXT;
			if( !instance || !valid_name( name ) )
				return 0;

			if( text && text_capacity == 0 )
				return 0;

			if( type < P2SR_VALUE_TOGGLE || type > P2SR_VALUE_TEXT )
				return 0;

			for( const instance_t::value_t& existing : instance->m_values ) {
				if( existing.m_name == name )
					return 0;
			}

			// bound where it stays: the document reads it there.
			instance_t::value_t added{ };
			added.m_name = name;
			added.m_type = type;
			added.m_text.assign( text ? text_capacity : 0, '\0' );
			instance->m_values.push_back( std::move( added ) );
			if( services( instance ).m_ui && !bind_value( instance, instance->m_values.back( ) ) ) {
				instance->m_values.pop_back( );
				return 0;
			}

			return static_cast< p2sr_value_t >( instance->m_values.size( ) );
		}

		static instance_t::value_t* value( instance_t* instance, p2sr_value_t handle, p2sr_value_type_t type ) {
			if( !instance || handle == 0 || handle > instance->m_values.size( ) )
				return nullptr;

			instance_t::value_t& found = instance->m_values[ handle - 1 ];
			return found.m_type == type ? &found : nullptr;
		}

		static void changed( instance_t* instance, const instance_t::value_t& value ) {
			if( Ui* ui = services( instance ).m_ui; ui && instance->m_model != invalid_model )
				ui->dirty( instance->m_model, value.m_name.c_str( ) );
		}

		static p2sr_bool_t P2SR_CALL set_value_toggle( p2sr_mod_t* mod, p2sr_value_t handle, p2sr_bool_t toggle ) {
			instance_t*          instance = of( mod );
			instance_t::value_t* found    = value( instance, handle, P2SR_VALUE_TOGGLE );
			if( !found )
				return P2SR_FALSE;

			found->m_toggle = toggle != P2SR_FALSE;
			changed( instance, *found );

			return P2SR_TRUE;
		}

		static p2sr_bool_t P2SR_CALL set_value_integer( p2sr_mod_t* mod, p2sr_value_t handle, std::int32_t integer ) {
			instance_t*          instance = of( mod );
			instance_t::value_t* found    = value( instance, handle, P2SR_VALUE_INTEGER );
			if( !found )
				return P2SR_FALSE;

			found->m_integer = integer;
			changed( instance, *found );

			return P2SR_TRUE;
		}

		static p2sr_bool_t P2SR_CALL set_value_decimal( p2sr_mod_t* mod, p2sr_value_t handle, float decimal ) {
			instance_t*          instance = of( mod );
			instance_t::value_t* found    = value( instance, handle, P2SR_VALUE_DECIMAL );
			if( !found )
				return P2SR_FALSE;

			found->m_decimal = decimal;
			changed( instance, *found );

			return P2SR_TRUE;
		}

		static p2sr_bool_t P2SR_CALL set_value_text( p2sr_mod_t* mod, p2sr_value_t handle, const char* text ) {
			instance_t*          instance = of( mod );
			instance_t::value_t* found    = value( instance, handle, P2SR_VALUE_TEXT );
			if( !found )
				return P2SR_FALSE;

			copy_text( found->m_text.data( ), found->m_text.size( ), text );
			changed( instance, *found );

			return P2SR_TRUE;
		}

		// -- events, notices --

		static void run_ui_event( void* context, const char* const* arguments, std::size_t count ) {
			const auto* event = static_cast< const instance_t::ui_event_t* >( context );
			event->m_handler( event->m_context, static_cast< std::int32_t >( count ), arguments );
		}

		static p2sr_bool_t P2SR_CALL add_ui_event( p2sr_mod_t* mod, const char* name, p2sr_ui_event_fn_t handler,
		                                           void* context ) {
			instance_t* instance = of( mod );
			if( !instance || !handler || !valid_name( name ) )
				return P2SR_FALSE;

			instance->m_ui_events.push_back( { handler, context } );
			Ui*   ui    = services( instance ).m_ui;
			void* event = &instance->m_ui_events.back( );
			if( !ui || ( instance->model( ) && ui->bind_event( instance->m_model, name, &run_ui_event, event ) ) )
				return P2SR_TRUE;

			instance->m_ui_events.pop_back( );
			return P2SR_FALSE;
		}

		static void P2SR_CALL toast( p2sr_mod_t* mod, const char* text, p2sr_toast_t kind ) {
			instance_t* instance = of( mod );
			Ui*         ui       = instance ? services( instance ).m_ui : nullptr;
			if( !ui || !text )
				return;

			const bool known = kind >= P2SR_TOAST_INFO && kind <= P2SR_TOAST_ERROR;
			ui->toast( text, known ? static_cast< toast_t >( kind ) : toast_t::info );
		}

		// -- storage --

		static p2sr_bool_t P2SR_CALL store_set( p2sr_mod_t* mod, const char* key, const char* value ) {
			instance_t* instance = of( mod );
			Store*      store    = instance ? services( instance ).m_store : nullptr;
			if( !store || !key || !key[ 0 ] )
				return P2SR_FALSE;

			if( std::strlen( key ) > max_store_key || ( value && std::strlen( value ) > max_store_value ) )
				return P2SR_FALSE;

			if( !store->opened( ) )
				return P2SR_FALSE;

			store->mod_set( instance->m_manifest.m_id.c_str( ), key, value );
			return P2SR_TRUE;
		}

		static std::int32_t P2SR_CALL store_get( p2sr_mod_t* mod, const char* key, char* buffer,
		                                         std::uint32_t capacity ) {
			instance_t* instance = of( mod );
			Store*      store    = instance ? services( instance ).m_store : nullptr;
			std::string value;
			if( !store || !key || !store->mod_get( instance->m_manifest.m_id.c_str( ), key, value ) ) {
				if( buffer && capacity > 0 )
					buffer[ 0 ] = '\0';

				return -1;
			}

			copy_text( buffer, capacity, value );
			return static_cast< std::int32_t >( value.size( ) );
		}

		// -- the timers and its status --

		static std::int32_t P2SR_CALL timer_ticks( p2sr_mod_t* mod, p2sr_timer_t timer ) {
			instance_t* instance = of( mod );
			if( !instance )
				return 0;

			const mod_services_t& sources = services( instance );
			if( timer == P2SR_TIMER_CHALLENGE_MODE && sources.m_cm_timer )
				return sources.m_cm_timer->ticks( );

			if( timer == P2SR_TIMER_FULLGAME && sources.m_fullgame_timer )
				return sources.m_fullgame_timer->ticks( );

			return 0;
		}

		static void P2SR_CALL set_status( p2sr_mod_t* mod, const char* text ) {
			if( instance_t* instance = of( mod ) )
				instance->m_status.m_status_text = text ? text : "";
		}

		// -- demo data (1.2) --

		static demos::PluginDataHost* demo_host( instance_t* instance ) noexcept {
			return instance ? services( instance ).m_demo_data : nullptr;
		}

		static p2sr_bool_t P2SR_CALL register_demo_data( p2sr_mod_t* mod, const char* name,
		                                                 std::uint8_t format_version ) {
			instance_t*            instance = of( mod );
			demos::PluginDataHost* host     = demo_host( instance );
			if( !host || instance->m_library_path.empty( ) )
				return P2SR_FALSE;

			if( host->register_name( instance->m_library_path.c_str( ), name, format_version ) )
				return P2SR_TRUE;

			const std::string shown = name ? name : "";
			instance->log( "warning: ",
			               ( "demo data name " + shown + " refused: invalid, reserved or taken" ).c_str( ) );

			return P2SR_FALSE;
		}

		static p2sr_bool_t P2SR_CALL write_demo_data( p2sr_mod_t* mod, const void* data, std::uint32_t size ) {
			instance_t*            instance = of( mod );
			demos::PluginDataHost* host     = demo_host( instance );

			// a practice-only mod in Run mode is off: it writes nothing.
			if( !host || size > P2SR_DEMO_DATA_MAX || !instance->m_loader->allowed( *instance ) )
				return P2SR_FALSE;

			return answer( host->write( instance->m_library_path.c_str( ), data, size ) );
		}

		static void P2SR_CALL set_demo_data_callback( p2sr_mod_t* mod, p2sr_demo_data_fn_t callback, void* context ) {
			instance_t* instance = of( mod );
			if( !instance )
				return;

			instance->m_demo_callback = callback;
			instance->m_demo_context  = callback ? context : nullptr;
		}

		static p2sr_bool_t P2SR_CALL demo_recording( p2sr_mod_t* mod ) {
			const demos::PluginDataHost* host = demo_host( of( mod ) );
			return answer( host && host->recording( ) );
		}

		// -- the table --

		static p2sr_api_t table( ) {
			p2sr_api_t api{ };
			api.m_size                  = sizeof( api );
			api.m_version               = P2SR_API_VERSION;
			api.m_client_version        = version( );
			api.log                     = &log;
			api.add_listener            = &add_listener;
			api.remove_listener         = &remove_listener;
			api.event_available         = &event_available;
			api.game_state              = &game_state;
			api.run_mode                = &run_mode;
			api.add_command             = &add_command;
			api.add_cvar                = &add_cvar;
			api.cvar_integer            = &cvar_integer;
			api.cvar_decimal            = &cvar_decimal;
			api.cvar_text               = &cvar_text;
			api.set_cvar_text           = &set_cvar_text;
			api.add_setting             = &add_setting;
			api.setting_toggle          = &setting_toggle;
			api.setting_integer         = &setting_integer;
			api.setting_decimal         = &setting_decimal;
			api.setting_key             = &setting_key;
			api.setting_text            = &setting_text;
			api.set_setting_toggle      = &set_setting_toggle;
			api.set_setting_integer     = &set_setting_integer;
			api.set_setting_decimal     = &set_setting_decimal;
			api.set_setting_key         = &set_setting_key;
			api.set_setting_text        = &set_setting_text;
			api.add_setting_listener    = &add_setting_listener;
			api.remove_setting_listener = &remove_setting_listener;
			api.add_screen              = &add_screen;
			api.open_screen             = &open_screen;
			api.close_screen            = &close_screen;
			api.add_hud_element         = &add_hud_element;
			api.remove_hud_element      = &remove_hud_element;
			api.set_hud_element_visible = &set_hud_element_visible;
			api.add_value               = &add_value;
			api.set_value_toggle        = &set_value_toggle;
			api.set_value_integer       = &set_value_integer;
			api.set_value_decimal       = &set_value_decimal;
			api.set_value_text          = &set_value_text;
			api.add_ui_event            = &add_ui_event;
			api.toast                   = &toast;
			api.store_set               = &store_set;
			api.store_get               = &store_get;
			api.timer_ticks             = &timer_ticks;
			api.set_status              = &set_status;
			api.register_demo_data      = &register_demo_data;
			api.write_demo_data         = &write_demo_data;
			api.set_demo_data_callback  = &set_demo_data_callback;
			api.demo_recording          = &demo_recording;

			return api;
		}
	};

	const p2sr_api_t& ModLoader::api( ) const noexcept {
		static const p2sr_api_t table = api_access_t::table( );
		return table;
	}
}
