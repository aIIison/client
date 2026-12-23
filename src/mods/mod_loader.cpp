#include "mod_loader.h"

#include "client_ids.h"
#include "demos/plugin_data_host.h"
#include "files.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_hud.h"
#include "os.h"
#include "sha256.h"
#include "text.h"
#include "run/timer.h"
#include "version.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>

namespace p2sr::mods {
	namespace {
		namespace fs = std::filesystem;

		constexpr std::size_t max_listeners_per_event{ 16 };
		constexpr std::size_t max_store_key{ 64 };
		constexpr std::size_t max_store_value{ 4096 };
	}

	// one mod folder that got as far as a manifest.
	struct ModLoader::instance_t {
		// what p2sr_mod_t* points at: the struct, then the way back.
		struct slot_t {
			p2sr_mod_t  m_mod;
			instance_t* m_instance;
		};

		struct listener_t {
			p2sr_event_fn_t m_function;
			void*           m_context;
		};

		struct setting_listener_t {
			p2sr_setting_fn_t m_function;
			void*             m_context;
		};

		struct cvar_t {
			std::string m_name;  // with the mod id
			std::string m_text;  // the last value read, kept for the returned pointer
		};

		// a published value; deque storage keeps the bound addresses stable.
		struct value_t {
			std::string         m_name;
			p2sr_value_type_t   m_type;
			bool                m_toggle;
			std::int32_t        m_integer;
			float               m_decimal;
			std::vector< char > m_text;
		};

		struct command_t {
			std::string       m_name;  // with the mod id
			p2sr_command_fn_t m_callback;
			void*             m_context;
			instance_t*       m_owner;
		};

		struct ui_event_t {
			p2sr_ui_event_fn_t m_handler;
			void*              m_context;
		};

		ModLoader*     m_loader{ };
		slot_t         m_slot{ };
		mod_manifest_t m_manifest;
		mod_status_t   m_status{ };
		std::string    m_folder;
		std::string    m_data_folder;
		std::string    m_library_path;  // a native mod's library
		void*          m_library{ };
		bool           m_initialised{ };

		// its demo data callback (1.2).
		p2sr_demo_data_fn_t m_demo_callback{ };
		void*               m_demo_context{ };

		std::array< std::array< listener_t, max_listeners_per_event >, P2SR_EVENT_COUNT > m_listeners{ };
		std::vector< setting_listener_t >                                                 m_setting_listeners;
		std::vector< setting_id_t >                                                       m_settings;
		std::deque< command_t >                                                           m_commands;
		std::vector< cvar_t >                                                             m_cvars;
		std::deque< value_t >                                                             m_values;
		std::deque< ui_event_t >                                                          m_ui_events;
		std::vector< std::string >                                                        m_screens;
		std::vector< std::string >                                                        m_hud;
		std::vector< std::string >                                                        m_stylesheets;
		ui_model_t                                                                        m_model{ invalid_model };
		std::string m_setting_text;  // keeps setting_text's pointer valid

		bool has_listener( p2sr_event_t event ) const noexcept {
			for( const listener_t& listener : m_listeners[ static_cast< std::size_t >( event ) ] ) {
				if( listener.m_function )
					return true;
			}

			return false;
		}

		std::string prefixed( const char* name ) const {
			return m_manifest.m_id + "_" + name;
		}

		void log( const char* level, const char* text ) const {
			const mod_services_t& services = m_loader->m_services;
			if( !services.m_log )
				return;

			const std::string line = "[p2sr:" + m_manifest.m_id + "] " + level + ( text ? text : "" );
			services.m_log( services.m_log_context, line.c_str( ) );
		}

		// the model {{ <mod id>.<name> }} binds to, made on first use.
		bool model( ) {
			Ui* ui = m_loader->m_services.m_ui;
			if( !ui )
				return false;
			if( m_model == invalid_model )
				m_model = ui->create_model( m_manifest.m_id.c_str( ) );

			return m_model != invalid_model;
		}
	};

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

		// --- logging ---

		static void P2SR_CALL log( p2sr_mod_t* mod, p2sr_log_level_t level, const char* text ) {
			if( instance_t* instance = of( mod ) )
				instance->log( level == P2SR_LOG_ERROR     ? "error: "
				               : level == P2SR_LOG_WARNING ? "warning: "
				                                           : "",
				               text );
		}

		// --- events and state ---

		static p2sr_bool_t P2SR_CALL add_listener( p2sr_mod_t* mod, p2sr_event_t event, p2sr_event_fn_t listener,
		                                           void* context ) {
			instance_t* instance = of( mod );
			if( !instance || !listener || event < 0 || event >= P2SR_EVENT_COUNT )
				return P2SR_FALSE;

			auto& table = instance->m_listeners[ static_cast< std::size_t >( event ) ];
			for( const instance_t::listener_t& existing : table ) {
				if( existing.m_function == listener && existing.m_context == context )
					return P2SR_FALSE;
			}

			for( instance_t::listener_t& slot : table ) {
				if( !slot.m_function ) {
					slot = { listener, context };
					loader( instance ).update_listeners( );

					return P2SR_TRUE;
				}
			}

			return P2SR_FALSE;
		}

		static void P2SR_CALL remove_listener( p2sr_mod_t* mod, p2sr_event_t event, p2sr_event_fn_t listener,
		                                       void* context ) {
			instance_t* instance = of( mod );
			if( !instance || event < 0 || event >= P2SR_EVENT_COUNT )
				return;

			for( instance_t::listener_t& slot : instance->m_listeners[ static_cast< std::size_t >( event ) ] ) {
				if( slot.m_function == listener && slot.m_context == context )
					slot = { };
			}

			loader( instance ).update_listeners( );
		}

		static p2sr_bool_t P2SR_CALL event_available( p2sr_mod_t* mod, p2sr_event_t event ) {
			instance_t* instance = of( mod );
			if( !instance || event < 0 || event >= P2SR_EVENT_COUNT || !services( instance ).m_events )
				return P2SR_FALSE;

			return services( instance ).m_events->available( static_cast< event_t >( event ) ) ? P2SR_TRUE : P2SR_FALSE;
		}

		static const p2sr_game_state_t* P2SR_CALL game_state( p2sr_mod_t* mod ) {
			instance_t* instance = of( mod );
			return instance ? &loader( instance ).m_state : nullptr;
		}

		static p2sr_run_mode_t P2SR_CALL run_mode( p2sr_mod_t* mod ) {
			instance_t* instance = of( mod );
			return instance && loader( instance ).m_mode == run_mode_t::practice ? P2SR_RUN_MODE_PRACTICE
			                                                                     : P2SR_RUN_MODE_RUN;
		}

		// --- console ---

		static void P2SR_CALL run_command( void* context, std::int32_t count, const char* const* arguments ) {
			auto* command = static_cast< instance_t::command_t* >( context );
			if( !loader( command->m_owner ).allowed( *command->m_owner ) ) {
				command->m_owner->log( "", "this mod is off in Run mode" );
				return;
			}

			command->m_callback( command->m_context, count, arguments );
		}

		static p2sr_bool_t P2SR_CALL add_command( p2sr_mod_t* mod, const p2sr_command_info_t* info ) {
			instance_t* instance = of( mod );
			if( !instance || !info || !info->m_callback || !valid_identifier( info->m_name, 1, 48 ) ||
			    !services( instance ).m_console )
				return P2SR_FALSE;

			instance->m_commands.push_back(
			    { instance->prefixed( info->m_name ), info->m_callback, info->m_context, instance } );
			instance_t::command_t& command = instance->m_commands.back( );
			if( !services( instance )
			         .m_console->add_command( command.m_name.c_str( ), info->m_help ? info->m_help : "", &run_command,
			                                  &command ) ) {
				instance->m_commands.pop_back( );
				return P2SR_FALSE;
			}

			return P2SR_TRUE;
		}

		static p2sr_cvar_t P2SR_CALL add_cvar( p2sr_mod_t* mod, const p2sr_cvar_info_t* info ) {
			instance_t* instance = of( mod );
			if( !instance || !info || !valid_identifier( info->m_name, 1, 48 ) || !services( instance ).m_console )
				return 0;

			const std::string name = instance->prefixed( info->m_name );
			if( !services( instance )
			         .m_console->add_cvar( name.c_str( ), info->m_help ? info->m_help : "",
			                               info->m_default ? info->m_default : "" ) )
				return 0;

			instance->m_cvars.push_back( { name, {} } );
			return static_cast< p2sr_cvar_t >( instance->m_cvars.size( ) );
		}

		static instance_t::cvar_t* cvar( instance_t* instance, p2sr_cvar_t handle ) {
			if( !instance || handle == 0 || handle > instance->m_cvars.size( ) || !services( instance ).m_console )
				return nullptr;

			instance_t::cvar_t& found = instance->m_cvars[ handle - 1 ];
			const char*         text  = services( instance ).m_console->cvar_text( found.m_name.c_str( ) );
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
			instance_t* instance = of( mod );
			if( !cvar( instance, handle ) || !value )
				return P2SR_FALSE;

			return services( instance )
			               .m_console->set_cvar_text( instance->m_cvars[ handle - 1 ].m_name.c_str( ), value )
			           ? P2SR_TRUE
			           : P2SR_FALSE;
		}

		// --- settings ---

		static setting_id_t owned_setting( instance_t* instance, p2sr_setting_t setting ) {
			if( !instance || !services( instance ).m_config )
				return invalid_setting;

			return std::find( instance->m_settings.begin( ), instance->m_settings.end( ), setting ) !=
			               instance->m_settings.end( )
			           ? setting
			           : invalid_setting;
		}

		static p2sr_setting_t P2SR_CALL add_setting( p2sr_mod_t* mod, const p2sr_setting_info_t* info ) {
			instance_t* instance = of( mod );
			if( !instance || !info || !valid_identifier( info->m_name, 1, 48 ) || !info->m_description ||
			    !info->m_description[ 0 ] || !services( instance ).m_config || info->m_type < 0 ||
			    info->m_type > P2SR_SETTING_KEY )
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
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );

			return id != invalid_setting && services( instance ).m_config->toggle( id ) ? P2SR_TRUE : P2SR_FALSE;
		}

		static std::int32_t P2SR_CALL setting_integer( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );

			return id != invalid_setting ? services( instance ).m_config->integer( id ) : 0;
		}

		static float P2SR_CALL setting_decimal( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );

			return id != invalid_setting ? services( instance ).m_config->decimal( id ) : 0.0f;
		}

		static std::int32_t P2SR_CALL setting_key( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );

			return id != invalid_setting ? services( instance ).m_config->key( id ) : 0;
		}

		static const char* P2SR_CALL setting_text( p2sr_mod_t* mod, p2sr_setting_t setting ) {
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );
			if( id == invalid_setting )
				return "";

			instance->m_setting_text = services( instance ).m_config->text( id );
			return instance->m_setting_text.c_str( );
		}

		static p2sr_bool_t P2SR_CALL set_setting_toggle( p2sr_mod_t* mod, p2sr_setting_t setting, p2sr_bool_t value ) {
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );

			return id != invalid_setting && services( instance ).m_config->set_toggle( id, value != P2SR_FALSE )
			           ? P2SR_TRUE
			           : P2SR_FALSE;
		}

		static p2sr_bool_t P2SR_CALL set_setting_integer( p2sr_mod_t* mod, p2sr_setting_t setting,
		                                                  std::int32_t value ) {
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );

			return id != invalid_setting && services( instance ).m_config->set_integer( id, value ) ? P2SR_TRUE
			                                                                                        : P2SR_FALSE;
		}

		static p2sr_bool_t P2SR_CALL set_setting_decimal( p2sr_mod_t* mod, p2sr_setting_t setting, float value ) {
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );

			return id != invalid_setting && services( instance ).m_config->set_decimal( id, value ) ? P2SR_TRUE
			                                                                                        : P2SR_FALSE;
		}

		static p2sr_bool_t P2SR_CALL set_setting_key( p2sr_mod_t* mod, p2sr_setting_t setting, std::int32_t value ) {
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );

			return id != invalid_setting && services( instance ).m_config->set_key( id, value ) ? P2SR_TRUE
			                                                                                    : P2SR_FALSE;
		}

		static p2sr_bool_t P2SR_CALL set_setting_text( p2sr_mod_t* mod, p2sr_setting_t setting, const char* value ) {
			instance_t*        instance = of( mod );
			const setting_id_t id       = owned_setting( instance, setting );

			return id != invalid_setting && value && services( instance ).m_config->set_text( id, value ) ? P2SR_TRUE
			                                                                                              : P2SR_FALSE;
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

			auto& listeners = instance->m_setting_listeners;
			listeners.erase( std::remove_if( listeners.begin( ), listeners.end( ),
			                                 [ & ]( const instance_t::setting_listener_t& existing ) {
				                                 return existing.m_function == listener &&
				                                        existing.m_context == context;
			                                 } ),
			                 listeners.end( ) );
		}

		// --- UI ---

		static bool local_id( const char* id ) noexcept {
			return valid_identifier( id, 1, 32 );
		}

		static bool relative_document( const char* path ) {
			const std::string text = path ? path : "";
			return !text.empty( ) && text[ 0 ] != '/' && text.find( '\\' ) == std::string::npos &&
			       text.find( ".." ) == std::string::npos && ( text.size( ) < 2 || text[ 1 ] != ':' );
		}

		static p2sr_bool_t P2SR_CALL add_screen( p2sr_mod_t* mod, const p2sr_screen_info_t* info ) {
			instance_t* instance = of( mod );
			if( !instance || !info || !local_id( info->m_id ) || !relative_document( info->m_document ) )
				return P2SR_FALSE;

			const std::string id = instance->prefixed( info->m_id );
			if( client_id( id ) )
				return P2SR_FALSE;
			if( std::find( instance->m_screens.begin( ), instance->m_screens.end( ), id ) !=
			    instance->m_screens.end( ) )
				return P2SR_FALSE;
			if( Ui* ui = services( instance ).m_ui;
			    ui && !ui->add_screen( id.c_str( ), ( instance->m_folder + "/" + info->m_document ).c_str( ) ) )
				return P2SR_FALSE;

			instance->m_screens.push_back( id );
			return P2SR_TRUE;
		}

		static p2sr_bool_t P2SR_CALL open_screen( p2sr_mod_t* mod, const char* id ) {
			instance_t* instance = of( mod );
			if( !instance || !id )
				return P2SR_FALSE;

			const std::string full = instance->prefixed( id );
			if( std::find( instance->m_screens.begin( ), instance->m_screens.end( ), full ) ==
			    instance->m_screens.end( ) )
				return P2SR_FALSE;

			Ui* ui = services( instance ).m_ui;
			return !ui || ui->open( full.c_str( ) ) || ui->showing( full.c_str( ) ) ? P2SR_TRUE : P2SR_FALSE;
		}

		static void P2SR_CALL close_screen( p2sr_mod_t* mod, const char* id ) {
			instance_t* instance = of( mod );
			if( instance && id && services( instance ).m_ui )
				services( instance ).m_ui->close( instance->prefixed( id ).c_str( ) );
		}

		static p2sr_bool_t P2SR_CALL add_hud_element( p2sr_mod_t* mod, const p2sr_hud_element_info_t* info ) {
			instance_t* instance = of( mod );
			if( !instance || !info || !local_id( info->m_id ) || !relative_document( info->m_document ) )
				return P2SR_FALSE;

			const std::string id = instance->prefixed( info->m_id );
			if( std::find( instance->m_hud.begin( ), instance->m_hud.end( ), id ) != instance->m_hud.end( ) )
				return P2SR_FALSE;

			const std::string document = instance->m_folder + "/" + info->m_document;
			hud::HudRegistry* registry = services( instance ).m_hud;
			Ui*               ui       = services( instance ).m_ui;

			// the registry refuses an id longer than its settings allow; such
			// an element still shows, without settings of its own. the HUD
			// editor's picker lists it under the mod's name.
			hud::hud_element_t element{ id, document, info->m_label ? info->m_label : id, info->m_x, info->m_y, true };
			element.m_source = instance->m_manifest.m_name.empty( ) ? instance->m_manifest.m_id
			                                                        : instance->m_manifest.m_name;
			if( !registry || !registry->add( element ) ) {
				if( ui && !ui->add_hud_element( id.c_str( ), document.c_str( ) ) )
					return P2SR_FALSE;
				if( ui )
					ui->set_hud_element_position( id.c_str( ), info->m_x, info->m_y );
			}

			instance->m_hud.push_back( id );
			return P2SR_TRUE;
		}

		// out of the registry if it is there, else out of the UI.
		static void drop_hud_element( instance_t* instance, const std::string& id ) {
			hud::HudRegistry* registry = services( instance ).m_hud;
			if( registry && registry->remove_element( id.c_str( ) ) )
				return;
			if( Ui* ui = services( instance ).m_ui )
				ui->remove_hud_element( id.c_str( ) );
		}

		static void P2SR_CALL remove_hud_element( p2sr_mod_t* mod, const char* id ) {
			instance_t* instance = of( mod );
			if( !instance || !id )
				return;

			const std::string full = instance->prefixed( id );
			auto&             hud  = instance->m_hud;
			if( std::find( hud.begin( ), hud.end( ), full ) == hud.end( ) )
				return;

			hud.erase( std::remove( hud.begin( ), hud.end( ), full ), hud.end( ) );
			drop_hud_element( instance, full );
		}

		static p2sr_bool_t P2SR_CALL set_hud_element_visible( p2sr_mod_t* mod, const char* id, p2sr_bool_t visible ) {
			instance_t* instance = of( mod );
			if( !instance || !id )
				return P2SR_FALSE;

			const std::string full = instance->prefixed( id );
			if( std::find( instance->m_hud.begin( ), instance->m_hud.end( ), full ) == instance->m_hud.end( ) )
				return P2SR_FALSE;

			Ui* ui = services( instance ).m_ui;
			return !ui || ui->set_hud_element_visible( full.c_str( ), visible != P2SR_FALSE ) ? P2SR_TRUE : P2SR_FALSE;
		}

		static p2sr_value_t P2SR_CALL add_value( p2sr_mod_t* mod, const char* name, p2sr_value_type_t type,
		                                         std::uint32_t text_capacity ) {
			instance_t* instance = of( mod );
			if( !instance || !valid_identifier( name, 1, 48 ) || type < P2SR_VALUE_TOGGLE || type > P2SR_VALUE_TEXT ||
			    ( type == P2SR_VALUE_TEXT && text_capacity == 0 ) )
				return 0;

			for( const instance_t::value_t& existing : instance->m_values ) {
				if( existing.m_name == name )
					return 0;
			}

			instance->m_values.push_back(
			    { name, type, false, 0, 0.0f,
			      std::vector< char >( type == P2SR_VALUE_TEXT ? text_capacity : 0, '\0' ) } );
			instance_t::value_t& value = instance->m_values.back( );
			if( Ui* ui = services( instance ).m_ui ) {
				bool bound = instance->model( );
				switch( type ) {
				case P2SR_VALUE_TOGGLE:
					bound = bound && ui->bind_toggle( instance->m_model, name, &value.m_toggle );
					break;

				case P2SR_VALUE_INTEGER:
					bound = bound && ui->bind_integer( instance->m_model, name, &value.m_integer );
					break;

				case P2SR_VALUE_DECIMAL:
					bound = bound && ui->bind_decimal( instance->m_model, name, &value.m_decimal );
					break;

				default:
					bound = bound &&
					        ui->bind_text( instance->m_model, name, value.m_text.data( ), value.m_text.size( ) );
					break;
				}

				if( !bound ) {
					instance->m_values.pop_back( );
					return 0;
				}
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

		static void run_ui_event( void* context, const char* const* arguments, std::size_t count ) {
			const auto* event = static_cast< const instance_t::ui_event_t* >( context );
			event->m_handler( event->m_context, static_cast< std::int32_t >( count ), arguments );
		}

		static p2sr_bool_t P2SR_CALL add_ui_event( p2sr_mod_t* mod, const char* name, p2sr_ui_event_fn_t handler,
		                                           void* context ) {
			instance_t* instance = of( mod );
			if( !instance || !handler || !valid_identifier( name, 1, 48 ) )
				return P2SR_FALSE;

			instance->m_ui_events.push_back( { handler, context } );
			if( Ui* ui = services( instance ).m_ui ) {
				if( !instance->model( ) ||
				    !ui->bind_event( instance->m_model, name, &run_ui_event, &instance->m_ui_events.back( ) ) ) {
					instance->m_ui_events.pop_back( );
					return P2SR_FALSE;
				}
			}

			return P2SR_TRUE;
		}

		static void P2SR_CALL toast( p2sr_mod_t* mod, const char* text, p2sr_toast_t kind ) {
			instance_t* instance = of( mod );
			if( instance && text && services( instance ).m_ui )
				services( instance )
				    .m_ui->toast( text, kind >= P2SR_TOAST_INFO && kind <= P2SR_TOAST_ERROR
				                            ? static_cast< toast_t >( kind )
				                            : toast_t::info );
		}

		// --- storage ---

		static p2sr_bool_t P2SR_CALL store_set( p2sr_mod_t* mod, const char* key, const char* value ) {
			instance_t* instance = of( mod );
			if( !instance || !key || !key[ 0 ] || std::strlen( key ) > max_store_key ||
			    ( value && std::strlen( value ) > max_store_value ) || !services( instance ).m_store ||
			    !services( instance ).m_store->opened( ) )
				return P2SR_FALSE;

			services( instance ).m_store->mod_set( instance->m_manifest.m_id.c_str( ), key, value );
			return P2SR_TRUE;
		}

		static std::int32_t P2SR_CALL store_get( p2sr_mod_t* mod, const char* key, char* buffer,
		                                         std::uint32_t capacity ) {
			instance_t* instance = of( mod );
			std::string value;
			if( !instance || !key || !services( instance ).m_store ||
			    !services( instance ).m_store->mod_get( instance->m_manifest.m_id.c_str( ), key, value ) ) {
				if( buffer && capacity > 0 )
					buffer[ 0 ] = '\0';

				return -1;
			}

			copy_text( buffer, capacity, value );
			return static_cast< std::int32_t >( value.size( ) );
		}

		// --- timers ---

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

		// --- demo data (1.2) ---

		static p2sr_bool_t P2SR_CALL register_demo_data( p2sr_mod_t* mod, const char* name,
		                                                 std::uint8_t format_version ) {
			instance_t*            instance = of( mod );
			demos::PluginDataHost* host     = instance ? services( instance ).m_demo_data : nullptr;
			if( !host || instance->m_library_path.empty( ) )
				return P2SR_FALSE;
			if( !host->register_name( instance->m_library_path.c_str( ), name, format_version ) ) {
				instance->log( "warning: ", ( "demo data name " + std::string( name ? name : "" ) +
				                              " refused: invalid, reserved or taken" )
				                                .c_str( ) );
				return P2SR_FALSE;
			}

			return P2SR_TRUE;
		}

		static p2sr_bool_t P2SR_CALL write_demo_data( p2sr_mod_t* mod, const void* data, std::uint32_t size ) {
			instance_t*            instance = of( mod );
			demos::PluginDataHost* host     = instance ? services( instance ).m_demo_data : nullptr;

			// a practice-only mod in Run mode is off: it writes nothing.
			if( !host || size > P2SR_DEMO_DATA_MAX || !instance->m_loader->allowed( *instance ) )
				return P2SR_FALSE;

			return host->write( instance->m_library_path.c_str( ), data, size ) ? P2SR_TRUE : P2SR_FALSE;
		}

		static void P2SR_CALL set_demo_data_callback( p2sr_mod_t* mod, p2sr_demo_data_fn_t callback, void* context ) {
			if( instance_t* instance = of( mod ) ) {
				instance->m_demo_callback = callback;
				instance->m_demo_context  = callback ? context : nullptr;
			}
		}

		static p2sr_bool_t P2SR_CALL demo_recording( p2sr_mod_t* mod ) {
			instance_t*            instance = of( mod );
			demos::PluginDataHost* host     = instance ? services( instance ).m_demo_data : nullptr;

			return host && host->recording( ) ? P2SR_TRUE : P2SR_FALSE;
		}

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

	namespace {
		const p2sr_api_t g_api = api_access_t::table( );

		// the client's snapshot as the mod API's mirror; plain copies.
		void mirror_player( const player_state_t& from, p2sr_player_state_t& to ) noexcept {
			to.m_position     = { from.m_position.m_x, from.m_position.m_y, from.m_position.m_z };
			to.m_velocity     = { from.m_velocity.m_x, from.m_velocity.m_y, from.m_velocity.m_z };
			to.m_angles       = { from.m_angles.m_x, from.m_angles.m_y, from.m_angles.m_z };
			to.m_buttons      = from.m_buttons;
			to.m_forward_move = from.m_forward_move;
			to.m_side_move    = from.m_side_move;
			to.m_grounded     = from.m_grounded ? 1 : 0;
			to.m_ducked       = from.m_ducked ? 1 : 0;
			to.m_known        = from.m_known ? 1 : 0;
			to.m_reserved     = 0;
		}

		void mirror_state( const game_state_t& from, p2sr_game_state_t& to ) noexcept {
			to.m_size = sizeof( to );
			static_assert( sizeof( to.m_map ) == sizeof( from.m_map ), "the map names have the same limit" );
			std::memcpy( to.m_map, from.m_map, sizeof( to.m_map ) );
			to.m_tick              = from.m_tick;
			to.m_interval_per_tick = from.m_interval_per_tick;
			to.m_loading           = from.m_loading ? 1 : 0;
			to.m_paused            = from.m_paused ? 1 : 0;
			to.m_challenge_mode    = from.m_challenge_mode ? 1 : 0;
			to.m_demo_recording    = from.m_demo_recording ? 1 : 0;
			to.m_demo_playback     = from.m_demo_playback ? 1 : 0;
			to.m_server_visible    = from.m_server_visible ? 1 : 0;
			to.m_coop_role         = static_cast< std::uint8_t >( from.m_coop_role );
			to.m_splitscreen       = from.m_splitscreen ? 1 : 0;
			mirror_player( from.m_player, to.m_player );
			mirror_player( from.m_partner, to.m_partner );
		}

		// each event as the mod API's struct.
		p2sr_map_loaded_event_t convert( const map_loaded_event_t& event ) {
			return { sizeof( p2sr_map_loaded_event_t ), event.m_map };
		}
		p2sr_level_start_event_t convert( const level_start_event_t& event ) {
			return { sizeof( p2sr_level_start_event_t ), event.m_map, event.m_tick };
		}
		p2sr_level_end_event_t convert( const level_end_event_t& event ) {
			return { sizeof( p2sr_level_end_event_t ), event.m_map, event.m_tick };
		}
		p2sr_cm_timer_start_event_t convert( const cm_timer_start_event_t& event ) {
			return { sizeof( p2sr_cm_timer_start_event_t ), event.m_tick };
		}
		p2sr_cm_timer_stop_event_t convert( const cm_timer_stop_event_t& event ) {
			return { sizeof( p2sr_cm_timer_stop_event_t ), event.m_tick, event.m_ticks,
			         event.m_finished ? P2SR_TRUE : P2SR_FALSE };
		}
		p2sr_player_spawn_event_t convert( const player_spawn_event_t& event ) {
			return { sizeof( p2sr_player_spawn_event_t ), event.m_player, event.m_tick };
		}
		p2sr_restart_event_t convert( const restart_event_t& event ) {
			return { sizeof( p2sr_restart_event_t ), event.m_map, event.m_tick };
		}
		p2sr_demo_start_event_t convert( const demo_start_event_t& event ) {
			return { sizeof( p2sr_demo_start_event_t ), event.m_name, event.m_tick };
		}
		p2sr_demo_stop_event_t convert( const demo_stop_event_t& event ) {
			return { sizeof( p2sr_demo_stop_event_t ), event.m_name, event.m_ticks };
		}
		p2sr_mode_changed_event_t convert( const mode_changed_event_t& event ) {
			return { sizeof( p2sr_mode_changed_event_t ),
			         event.m_mode == run_mode_t::practice ? P2SR_RUN_MODE_PRACTICE : P2SR_RUN_MODE_RUN,
			         event.m_previous == run_mode_t::practice ? P2SR_RUN_MODE_PRACTICE : P2SR_RUN_MODE_RUN };
		}
		p2sr_entity_input_event_t convert( const entity_input_event_t& event ) {
			return { sizeof( p2sr_entity_input_event_t ),
			         event.m_target_name,
			         event.m_class_name,
			         event.m_input_name,
			         event.m_parameter,
			         event.m_tick };
		}
		p2sr_portal_placed_event_t convert( const portal_placed_event_t& event ) {
			return { sizeof( p2sr_portal_placed_event_t ),
			         event.m_player,
			         event.m_portal,
			         { event.m_position.m_x, event.m_position.m_y, event.m_position.m_z },
			         event.m_tick };
		}
		p2sr_cm_flags_event_t convert( const cm_flags_event_t& event ) {
			return { sizeof( p2sr_cm_flags_event_t ), event.m_player, event.m_tick };
		}
		p2sr_timer_t convert( timer_kind_t timer ) {
			return timer == timer_kind_t::fullgame ? P2SR_TIMER_FULLGAME : P2SR_TIMER_CHALLENGE_MODE;
		}
		p2sr_timer_start_event_t convert( const timer_start_event_t& event ) {
			return { sizeof( p2sr_timer_start_event_t ), convert( event.m_timer ), event.m_map, event.m_category,
			         event.m_tick };
		}
		p2sr_timer_split_event_t convert( const timer_split_event_t& event ) {
			return { sizeof( p2sr_timer_split_event_t ),
			         convert( event.m_timer ),
			         event.m_name,
			         event.m_index,
			         event.m_ticks,
			         event.m_segment,
			         event.m_trigger ? P2SR_TRUE : P2SR_FALSE };
		}
		p2sr_timer_reset_event_t convert( const timer_reset_event_t& event ) {
			return { sizeof( p2sr_timer_reset_event_t ), convert( event.m_timer ), event.m_ticks };
		}
		p2sr_timer_finish_event_t convert( const timer_finish_event_t& event ) {
			return { sizeof( p2sr_timer_finish_event_t ), convert( event.m_timer ), event.m_ticks,
			         event.m_interval_per_tick, event.m_seconds };
		}
	}

	ModLoader::ModLoader( )  = default;
	ModLoader::~ModLoader( ) = default;

	const p2sr_api_t& ModLoader::api( ) const noexcept {
		return g_api;
	}

	bool ModLoader::allowed( const instance_t& instance ) const noexcept {
		return instance.m_initialised &&
		       ( instance.m_manifest.m_run_status == mod_run_status_t::allowed || m_mode == run_mode_t::practice );
	}

	void ModLoader::deliver( p2sr_event_t event, const void* payload ) const {
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			if( !allowed( *instance ) )
				continue;

			for( const instance_t::listener_t& listener :
			     instance->m_listeners[ static_cast< std::size_t >( event ) ] ) {
				if( listener.m_function )
					listener.m_function( listener.m_context, event, payload );
			}
		}
	}

	template < typename event_payload_t >
	void ModLoader::on_event( void* context, const event_payload_t& event ) {
		auto* loader = static_cast< ModLoader* >( context );
		if constexpr( std::is_same_v< event_payload_t, mode_changed_event_t > )
			loader->m_mode = event.m_mode;

		const auto converted = convert( event );
		loader->deliver( static_cast< p2sr_event_t >( event_payload_t::type ), &converted );
	}

	// only registered while some loaded mod listens to frames.
	void ModLoader::on_frame( void* context, const frame_event_t& event ) {
		auto* loader = static_cast< ModLoader* >( context );
		mirror_state( *event.m_state, loader->m_state );
		const p2sr_frame_event_t converted{ sizeof( p2sr_frame_event_t ), event.m_frame_time, event.m_frame,
		                                    &loader->m_state, 0 };
		loader->deliver( P2SR_EVENT_FRAME, &converted );
	}

	void ModLoader::on_setting( void* context, setting_id_t setting ) {
		auto* loader = static_cast< ModLoader* >( context );
		for( const std::unique_ptr< instance_t >& instance : loader->m_mods ) {
			if( std::find( instance->m_settings.begin( ), instance->m_settings.end( ), setting ) ==
			    instance->m_settings.end( ) )
				continue;

			// copied: a listener may remove itself.
			const std::vector< instance_t::setting_listener_t > listeners = instance->m_setting_listeners;
			for( const instance_t::setting_listener_t& listener : listeners )
				listener.m_function( listener.m_context, setting );
		}
	}

	// the frame and entity-input events cost the game something on every
	// frame or entity input, so the loader listens to them only while a
	// loaded mod does.
	void ModLoader::update_listeners( ) {
		bool frame = false, input = false;
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			frame = frame || instance->has_listener( P2SR_EVENT_FRAME );
			input = input || instance->has_listener( P2SR_EVENT_ENTITY_INPUT );
		}

		Events& events = *m_services.m_events;
		if( frame != m_listening_frame ) {
			if( frame )
				frame = events.add_listener< frame_event_t >( &on_frame, this );
			else
				events.remove_listener< frame_event_t >( &on_frame, this );

			m_listening_frame = frame;
		}

		if( input != m_listening_input ) {
			if( input )
				input = events.add_listener< entity_input_event_t >( &on_event< entity_input_event_t >, this );
			else
				events.remove_listener< entity_input_event_t >( &on_event< entity_input_event_t >, this );

			m_listening_input = input;
		}
	}

	std::unique_ptr< ModLoader::instance_t >& ModLoader::add_instance( ) {
		m_mods.push_back( std::make_unique< instance_t >( ) );
		m_mods.back( )->m_loader          = this;
		m_mods.back( )->m_slot.m_instance = m_mods.back( ).get( );

		return m_mods.back( );
	}

	// the folders in <root>/mods, in name order.
	static std::vector< std::string > mod_folders( const char* root ) {
		std::vector< std::string > names;
		std::error_code            error;
		const fs::path             mods = fs::u8path( std::string( root ? root : "" ) + "/mods" );

		if( root && fs::is_directory( mods, error ) ) {
			for( const fs::directory_entry& entry : fs::directory_iterator( mods, error ) ) {
				if( entry.is_directory( error ) )
					names.push_back( entry.path( ).filename( ).u8string( ) );
			}
		}

		std::sort( names.begin( ), names.end( ) );
		return names;
	}

	bool ModLoader::start( const mod_services_t& services ) {
		if( !services.m_events )
			return false;

		stop( );
		m_services     = services;
		m_mode         = services.m_mode;
		m_state        = { };
		m_state.m_size = sizeof( m_state );

		if( services.m_state )
			mirror_state( *services.m_state, m_state );

		Events& events = *services.m_events;
		events.add_listener< map_loaded_event_t >( &on_event< map_loaded_event_t >, this );
		events.add_listener< level_start_event_t >( &on_event< level_start_event_t >, this );
		events.add_listener< level_end_event_t >( &on_event< level_end_event_t >, this );
		events.add_listener< cm_timer_start_event_t >( &on_event< cm_timer_start_event_t >, this );
		events.add_listener< cm_timer_stop_event_t >( &on_event< cm_timer_stop_event_t >, this );
		events.add_listener< player_spawn_event_t >( &on_event< player_spawn_event_t >, this );
		events.add_listener< restart_event_t >( &on_event< restart_event_t >, this );
		events.add_listener< demo_start_event_t >( &on_event< demo_start_event_t >, this );
		events.add_listener< demo_stop_event_t >( &on_event< demo_stop_event_t >, this );
		events.add_listener< mode_changed_event_t >( &on_event< mode_changed_event_t >, this );
		events.add_listener< portal_placed_event_t >( &on_event< portal_placed_event_t >, this );
		events.add_listener< cm_flags_event_t >( &on_event< cm_flags_event_t >, this );
		events.add_listener< timer_start_event_t >( &on_event< timer_start_event_t >, this );
		events.add_listener< timer_split_event_t >( &on_event< timer_split_event_t >, this );
		events.add_listener< timer_reset_event_t >( &on_event< timer_reset_event_t >, this );
		events.add_listener< timer_finish_event_t >( &on_event< timer_finish_event_t >, this );

		if( services.m_config )
			services.m_config->add_listener( &on_setting, this );
		if( services.m_demo_data )
			services.m_demo_data->set_start_listener( &on_demo_data_start, this );

		m_started = true;

		// every folder in <client>/mods, then in <user data>/mods, each in name order.
		m_client_mods = mod_folders( services.m_client_folder );
		for( const std::string& folder : m_client_mods )
			load( services.m_client_folder, folder, true );

		for( const std::string& folder : mod_folders( services.m_user_data ) )
			load( services.m_user_data, folder, false );

		return true;
	}

	void ModLoader::load( const std::string& root, const std::string& folder_name, bool client_folder ) {
		mod_status_t status{ };
		status.m_id               = folder_name;
		status.m_enabled_at_start = true;
		status.m_first_party      = client_folder;

		const std::string folder = root + "/mods/" + folder_name;
		mod_manifest_t    manifest;

		std::optional< refusal_t > refusal = read_manifest( root, folder_name, client_folder, manifest, status );
		const std::string library = manifest.native( ) ? folder + "/" + native_library( manifest ) : std::string( );
		if( !refusal )
			refusal = check_start( manifest, folder, library, status );
		if( refusal ) {
			refuse( status, *refusal );
			return;
		}

		instance_t& instance   = *add_instance( );
		instance.m_manifest    = manifest;
		instance.m_folder      = folder;
		instance.m_data_folder = std::string( m_services.m_user_data ) + "/mod_data/" + manifest.m_id;
		instance.m_status      = status;
		std::error_code create_error;
		fs::create_directories( fs::u8path( instance.m_data_folder ), create_error );

		p2sr_mod_t& mod   = instance.m_slot.m_mod;
		mod.m_size        = sizeof( p2sr_mod_t );
		mod.m_id          = instance.m_manifest.m_id.c_str( );
		mod.m_folder      = instance.m_folder.c_str( );
		mod.m_data_folder = instance.m_data_folder.c_str( );

		add_declared( instance );
		if( manifest.native( ) ) {
			if( const std::string reason = start_library( instance, library ); !reason.empty( ) ) {
				// drop what it registered; init failing means no shutdown call.
				mod.m_shutdown = nullptr;
				unload( instance );
				status = instance.m_status;
				m_mods.pop_back( );
				refuse( status, { reason } );
				update_listeners( );

				return;
			}
		}

		add_hud_elements( instance );

		instance.m_initialised     = true;
		instance.m_status.m_loaded = true;
		update_listeners( );

		// a demo recording now lists the library from here on.
		if( manifest.native( ) && m_services.m_demo_data )
			m_services.m_demo_data->libraries_changed( );

		instance.log( "", ( "loaded " + manifest.m_version ).c_str( ) );
	}

	void ModLoader::refuse( mod_status_t status, const refusal_t& refusal ) {
		( refusal.m_error ? status.m_error : status.m_off ) = refusal.m_reason;
		m_failed.push_back( status );
		if( m_services.m_log ) {
			const std::string line = "[p2sr] mod " + status.m_id + " not loaded: " + refusal.m_reason;
			m_services.m_log( m_services.m_log_context, line.c_str( ) );
		}
	}

	std::optional< ModLoader::refusal_t > ModLoader::read_manifest(
	    const std::string& root, const std::string& folder_name, bool client_folder, mod_manifest_t& manifest,
	    mod_status_t& status ) const {
		const std::string folder = root + "/mods/" + folder_name;
		std::string       text;
		std::string       error;

		if( !read_file( folder + "/mod.json", text ) )
			return refusal_t{ "no mod.json" };
		if( !parse_manifest( text.data( ), text.size( ), manifest, error ) )
			return refusal_t{ error };

		status.m_name          = manifest.m_name;
		status.m_version       = manifest.m_version;
		status.m_author        = manifest.m_author;
		status.m_description   = manifest.m_description;
		status.m_native        = manifest.native( );
		status.m_practice_only = manifest.m_run_status == mod_run_status_t::practice_only;

		if( manifest.m_id != folder_name )
			return refusal_t{ "the folder must be named after the mod id (" + manifest.m_id + ")" };
		if( client_id( manifest.m_id ) )
			return refusal_t{ "the id \"" + manifest.m_id + "\" is reserved for the client's own screens and data" };

		// a first-party mod keeps its id: the user's copy is refused, never loaded twice.
		if( !client_folder &&
		    std::find( m_client_mods.begin( ), m_client_mods.end( ), manifest.m_id ) != m_client_mods.end( ) )
			return refusal_t{ "a mod with the id \"" + manifest.m_id +
			                  "\" ships with the client; this copy stays off (remove it from " + root + "/mods)" };

		return std::nullopt;
	}

	std::optional< ModLoader::refusal_t > ModLoader::check_start(
	    const mod_manifest_t& manifest, const std::string& folder, const std::string& library, mod_status_t& status ) {
		// the Mods screen's switch; read once, so a change waits for the next start.
		if( m_services.m_config ) {
			status.m_switch           = add_switch( *m_services.m_config, manifest.m_id, manifest.m_name );
			status.m_enabled_at_start = status.m_switch == invalid_setting ||
			                            m_services.m_config->toggle( status.m_switch );
		}

		const std::uint32_t wanted = ( manifest.m_api_major << 16 ) | manifest.m_api_minor;
		if( !P2SR_API_COMPATIBLE( P2SR_API_VERSION, wanted ) )
			return refusal_t{ "made for mod API " + std::to_string( manifest.m_api_major ) + "." +
			                  std::to_string( manifest.m_api_minor ) + "; this client offers " +
			                  std::to_string( P2SR_API_VERSION_MAJOR ) + "." +
			                  std::to_string( P2SR_API_VERSION_MINOR ) };
		if( !supports_platform( manifest ) )
			return refusal_t{ std::string( "not made for " ) + current_platform( ) };

		// a native mod is first-party only when its library hashes to the
		// build's entry for it, wherever it sits: the one hash it gets,
		// taken before the switch so a switched-off one still shows as built in.
		if( manifest.native( ) ) {
			const first_party_mod_t* list = m_services.m_first_party_mods ? m_services.m_first_party_mods
			                                                              : build_first_party_mods( );
			file_sha256( library, status.m_sha256 );
			status.m_first_party = !status.m_sha256.empty( ) && first_party( list, manifest.m_id, status.m_sha256 );
		}

		if( m_services.m_safe_mode )
			return refusal_t{ "safe mode (-p2sr_safe) loads no mods", false };
		if( !status.m_enabled_at_start )
			return refusal_t{ "switched off on the Mods page", false };

		std::error_code missing;
		if( manifest.native( ) && !fs::exists( fs::u8path( library ), missing ) )
			return refusal_t{ "the library " + native_library( manifest ) + " is missing" };

		for( const std::vector< std::string >* files : { &manifest.m_stylesheets, &manifest.m_fonts } ) {
			for( const std::string& file : *files ) {
				if( !fs::exists( fs::u8path( folder + "/" + file ), missing ) )
					return refusal_t{ "the file " + file + " is missing" };
			}
		}

		// a first-party mod's writable folder is in the user data too.
		if( !m_services.m_user_data )
			return refusal_t{ "no user data folder for its mod_data folder" };

		return std::nullopt;
	}

	void ModLoader::add_declared( instance_t& instance ) {
		// what the manifest declares is there for content and native mods alike.
		const mod_manifest_t& manifest = instance.m_manifest;
		for( const mod_document_t& screen : manifest.m_screens ) {
			const p2sr_screen_info_t info{ sizeof( p2sr_screen_info_t ), screen.m_id.c_str( ),
			                               screen.m_document.c_str( ), screen.m_title.c_str( ) };
			api_access_t::add_screen( &instance.m_slot.m_mod, &info );
		}

		if( Ui* ui = m_services.m_ui ) {
			for( const std::string& stylesheet : manifest.m_stylesheets ) {
				const std::string id = instance.prefixed( std::to_string( instance.m_stylesheets.size( ) ).c_str( ) );
				if( ui->add_stylesheet( id.c_str( ), ( instance.m_folder + "/" + stylesheet ).c_str( ) ) )
					instance.m_stylesheets.push_back( id );
			}

			// RmlUi can't drop a font face, so a font stays until the game closes.
			for( const std::string& font : manifest.m_fonts )
				ui->add_font( ( instance.m_folder + "/" + font ).c_str( ) );
		}
	}

	std::string ModLoader::start_library( instance_t& instance, const std::string& library_path ) {
		p2sr_mod_t& mod = instance.m_slot.m_mod;

		instance.m_library_path = library_path;
		instance.m_library      = os::load_library( library_path.c_str( ) );
		const auto  init        = instance.m_library ? reinterpret_cast< p2sr_mod_init_fn_t >(
                                                   os::library_symbol( instance.m_library, P2SR_MOD_INIT_NAME ) )
		                                             : nullptr;
		std::string reason      = !instance.m_library ? "the library couldn't be loaded"
		                          : !init             ? "the library has no " P2SR_MOD_INIT_NAME
		                                              : "";

		// listeners added during init already count as the mod's own.
		instance.m_initialised = true;
		if( reason.empty( ) && init( &g_api, &mod ) == P2SR_FALSE )
			reason = P2SR_MOD_INIT_NAME " refused to load (see the log)";
		if( reason.empty( ) && !P2SR_API_COMPATIBLE( P2SR_API_VERSION, mod.m_api_version ) )
			reason = "the library was built against another mod API version";

		return reason;
	}

	// a HUD element's document loads when it is added, and binds to the
	// mod's data model only if that exists by then. A native mod's init is
	// where its values (and so the model) are made, so the declared
	// elements come after it, not before.
	void ModLoader::add_hud_elements( instance_t& instance ) {
		for( const mod_document_t& element : instance.m_manifest.m_hud_elements ) {
			const p2sr_hud_element_info_t info{
			    sizeof( p2sr_hud_element_info_t ), element.m_id.c_str( ), element.m_document.c_str( ),
			    element.m_title.c_str( ),          element.m_x,           element.m_y };
			api_access_t::add_hud_element( &instance.m_slot.m_mod, &info );
		}
	}

	void ModLoader::unload( instance_t& instance ) {
		if( instance.m_initialised && instance.m_slot.m_mod.m_shutdown )
			instance.m_slot.m_mod.m_shutdown( &instance.m_slot.m_mod );

		instance.m_initialised = false;
		instance.m_status.m_status_text.clear( );

		for( auto& table : instance.m_listeners )
			table.fill( { } );

		instance.m_setting_listeners.clear( );
		if( ModConsole* console = m_services.m_console ) {
			for( const instance_t::command_t& command : instance.m_commands )
				console->remove_command( command.m_name.c_str( ) );

			for( const instance_t::cvar_t& cvar : instance.m_cvars )
				console->remove_cvar( cvar.m_name.c_str( ) );
		}

		instance.m_commands.clear( );
		instance.m_cvars.clear( );

		for( const std::string& element : instance.m_hud )
			api_access_t::drop_hud_element( &instance, element );

		if( Ui* ui = m_services.m_ui ) {
			// taken away, not just closed: a reload adds them again.
			for( const std::string& screen : instance.m_screens )
				ui->remove_screen( screen.c_str( ) );

			for( const std::string& stylesheet : instance.m_stylesheets )
				ui->remove_stylesheet( stylesheet.c_str( ) );

			if( instance.m_model != invalid_model )
				ui->destroy_model( instance.m_model );
		}

		instance.m_screens.clear( );
		instance.m_hud.clear( );
		instance.m_stylesheets.clear( );
		instance.m_model = invalid_model;
		instance.m_ui_events.clear( );
		instance.m_values.clear( );

		// the Config keeps the settings (it has no removal); they stay saved.
		instance.m_demo_callback = nullptr;
		instance.m_demo_context  = nullptr;
		if( instance.m_library ) {
			os::free_library( instance.m_library );
			instance.m_library = nullptr;
			if( m_services.m_demo_data )
				m_services.m_demo_data->libraries_changed( );
		}
	}

	void ModLoader::stop( ) {
		for( auto it = m_mods.rbegin( ); it != m_mods.rend( ); ++it )
			unload( **it );

		m_mods.clear( );
		m_failed.clear( );
		m_client_mods.clear( );

		if( m_started ) {
			m_services.m_events->remove_listeners( this );
			if( m_services.m_config )
				m_services.m_config->remove_listener( &on_setting, this );
			if( m_services.m_demo_data )
				m_services.m_demo_data->set_start_listener( nullptr, nullptr );
		}

		m_listening_frame = false;
		m_listening_input = false;
		m_started         = false;
	}

	std::vector< mod_status_t > ModLoader::status( ) const {
		std::vector< mod_status_t > all = m_failed;
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			mod_status_t status = instance->m_status;
			status.m_active     = allowed( *instance );
			all.push_back( status );
		}

		for( mod_status_t& status : all ) {
			const Config* config = m_services.m_config;
			status.m_enabled     = status.m_switch == invalid_setting || !config ? status.m_enabled_at_start
			                                                                     : config->toggle( status.m_switch );
		}

		std::sort( all.begin( ), all.end( ),
		           []( const mod_status_t& left, const mod_status_t& right ) { return left.m_id < right.m_id; } );
		return all;
	}

	bool ModLoader::unverified_loaded( ) const noexcept {
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			// a first-party mod's library is the one the build shipped.
			if( instance->m_status.m_loaded && instance->m_manifest.native( ) && !instance->m_status.m_first_party )
				return true;
		}

		return false;
	}

	// a demo file takes data: each mod that asked writes its own start.
	void ModLoader::on_demo_data_start( void* context ) {
		auto* loader = static_cast< ModLoader* >( context );
		for( const std::unique_ptr< instance_t >& instance : loader->m_mods ) {
			if( instance->m_initialised && instance->m_demo_callback && loader->allowed( *instance ) )
				instance->m_demo_callback( instance->m_demo_context );
		}
	}

	std::vector< native_mod_t > ModLoader::native_mods( ) const {
		std::vector< native_mod_t > native;
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			const mod_status_t& status = instance->m_status;
			if( status.m_loaded && status.m_native )
				native.push_back( { status.m_id, instance->m_library_path, status.m_sha256, status.m_first_party } );
		}

		return native;
	}

	bool ModLoader::value_text( const char* mod, const char* name, std::string& text ) const {
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			if( !mod || !name || instance->m_manifest.m_id != mod )
				continue;

			for( const instance_t::value_t& value : instance->m_values ) {
				if( value.m_name != name )
					continue;

				switch( value.m_type ) {
				case P2SR_VALUE_TOGGLE:
					text = value.m_toggle ? "1" : "0";
					break;

				case P2SR_VALUE_INTEGER:
					text = std::to_string( value.m_integer );
					break;

				case P2SR_VALUE_DECIMAL:
					text = std::to_string( value.m_decimal );
					break;

				default:
					text = value.m_text.data( );
					break;
				}

				return true;
			}
		}

		return false;
	}

	void ModLoader::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		const std::vector< mod_status_t > all = status( );
		std::size_t                       loaded{ };

		for( const mod_status_t& mod : all )
			loaded += mod.m_loaded ? 1 : 0;

		char line[ 512 ];
		std::snprintf( line, sizeof( line ), "[p2sr]   mods: %u found, %u loaded%s%s",
		               static_cast< unsigned >( all.size( ) ), static_cast< unsigned >( loaded ),
		               m_services.m_safe_mode ? ", safe mode" : "",
		               unverified_loaded( ) ? ", unverified mods loaded" : "" );
		print( context, line );

		for( const mod_status_t& mod : all ) {
			const mod_state_t state  = mod_state( mod );
			const std::string reason = state == mod_state_t::failed ? mod.m_error
			                           : state == mod_state_t::off  ? mod.m_off
			                                                        : std::string( );
			const std::string detail = !reason.empty( )               ? reason
			                           : state == mod_state_t::loaded ? mod.m_status_text
			                                                          : std::string( );
			std::snprintf( line, sizeof( line ), "[p2sr]     %-24s %-8s %-8s %s%s%s%s%s", mod.m_id.c_str( ),
			               mod.m_version.empty( ) ? "-" : mod.m_version.c_str( ), mod.m_native ? "native" : "content",
			               mod_state_name( state ), mod.m_native && !mod.m_first_party ? " (unverified)" : "",
			               detail.empty( ) ? "" : ": ", detail.c_str( ),
			               switch_pending( mod )
			                   ? ( mod.m_enabled ? " (on from the next start)" : " (off from the next start)" )
			                   : "" );
			print( context, line );
		}
	}

	bool first_party( const first_party_mod_t* list, const std::string& id, const std::string& sha256 ) noexcept {
		for( ; list && list->m_id; ++list ) {
			if( id == list->m_id && sha256 == list->m_sha256 )
				return true;
		}

		return false;
	}

	mod_state_t mod_state( const mod_status_t& status ) noexcept {
		if( status.m_loaded )
			return status.m_active ? mod_state_t::loaded : mod_state_t::off_in_run;

		return status.m_error.empty( ) ? mod_state_t::off : mod_state_t::failed;
	}

	const char* mod_state_name( mod_state_t state ) noexcept {
		switch( state ) {
		case mod_state_t::loaded:
			return "loaded";

		case mod_state_t::off_in_run:
			return "off in Run mode";

		case mod_state_t::off:
			return "off";

		default:
			return "error";
		}
	}

	bool switch_pending( const mod_status_t& status ) noexcept {
		return status.m_switch != invalid_setting && status.m_enabled != status.m_enabled_at_start;
	}

	setting_id_t add_switch( Config& config, const std::string& id, const std::string& name ) {
		const std::string  setting  = "mods." + id;
		const setting_id_t existing = config.find( setting.c_str( ) );
		if( existing != invalid_setting )
			return existing;

		return config.add( { keep_text( setting ), "client", "Mods", keep_text( name.empty( ) ? id : name ),
		                     "Loads this mod when the client starts.", setting_type_t::toggle, 1.0, 0.0, 0.0,
		                     nullptr } );
	}
}
