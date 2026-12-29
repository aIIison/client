#pragma once

#include "mod_loader.h"

#include <array>
#include <deque>
#include <string>
#include <vector>

// a loaded mod as the loader and the mod API share it.
namespace p2sr::mods {
	inline constexpr std::size_t max_listeners_per_event{ 16 };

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

		// what it registered.
		std::vector< std::string > m_hud;
		std::vector< std::string > m_stylesheets;
		ui_model_t                 m_model{ invalid_model };
		std::string                m_setting_text;  // keeps setting_text's pointer valid

		bool listens_to( p2sr_event_t event ) const noexcept {
			for( const listener_t& listener : m_listeners[ static_cast< std::size_t >( event ) ] ) {
				if( listener.m_function )
					return true;
			}

			return false;
		}

		// a text it published; null without one.
		const char* text_value( const char* name ) const noexcept {
			for( const value_t& value : m_values ) {
				if( value.m_type == P2SR_VALUE_TEXT && value.m_name == name )
					return value.m_text.data( );
			}

			return nullptr;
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
}
