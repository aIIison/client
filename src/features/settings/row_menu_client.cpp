#include "open_settings.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "feature_settings.h"
#include "game_options/game_options_screen.h"
#include "setting_binds.h"
#include "settings_keys.h"
#include "settings_screen.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// each row's menu on Settings: its values by place and its binds.
namespace p2sr::settings {
	namespace {
		// the binds of one kind a setting has now: their commands, and the names of their keys.
		struct row_binds_t {
			std::vector< std::string > m_commands;
			std::string                m_keys;
		};

		// whether part of a key's bind is setting's, of this kind. command gets it as it was made.
		bool binds_row( const std::string& part, bind_kind_t kind, const char* setting,
		                std::string& command ) {
			bind_kind_t found{ };
			std::string name;

			// is it a setting's bind, of this kind?
			if( !parse_setting_bind( part.c_str( ), found, name ) || found != kind )
				return false;

			// is it this setting's? a number's bind holds its two values too.
			value_pair_t pair{ };
			std::string  bound = name;

			if( number_bind( kind ) ) {
				if( !parse_value_pair( name, pair ) )
					return false;

				bound = pair.m_name;
			}

			if( bound != setting )
				return false;

			command = setting_bind( kind, name.c_str( ) );
			return true;
		}

		void add_row_bind( row_binds_t& binds, const std::string& command, std::int32_t code ) {
			// one command at most, or for a number's binds one a pair.
			const auto known = std::find( binds.m_commands.begin( ), binds.m_commands.end( ), command );

			if( known == binds.m_commands.end( ) )
				binds.m_commands.push_back( command );

			// "F5, F6" for the keys.
			const char* key = key_display_name( code );

			if( !binds.m_keys.empty( ) )
				binds.m_keys += ", ";

			binds.m_keys += key ? key : "?";
		}

		row_binds_t row_binds( const EngineBridge& engine, bind_kind_t kind, const char* setting ) {
			constexpr auto code_count = static_cast< std::int32_t >( game_options::bind_code_count );

			row_binds_t binds;
			std::string command;

			// a key's bind can hold several commands.
			for( std::int32_t code = 1; code < code_count; ++code ) {
				for( const std::string& part : bind_parts( engine.key_binding( code ) ) ) {
					if( binds_row( part, kind, setting, command ) )
						add_row_bind( binds, command, code );
				}
			}

			return binds;
		}
	}

	void OpenSettings::connect_rows( ) {
		SettingsScreen&  settings = screen( );
		FeatureSettings& rows     = get< FeatureSettings >( );

		// the Session settings panel's rows keep their values apart, never saved.
		settings.set_session( rows.session( ) );

		settings.set_row_state( member_callback< &FeatureSettings::row_state >, &rows );
		settings.set_heading_state( member_callback< &FeatureSettings::heading_state >, &rows );
		settings.set_elsewhere( component_callback< &OpenSettings::open_elsewhere >, &client( ) );
		settings.set_in_map( component_callback< &OpenSettings::in_map >, &client( ) );

		// the place editor, where a row's values by place are edited.
		PlaceEditor::source_t places{ };

		places.m_context    = &client( );
		places.m_places     = component_callback< &FeatureSettings::places >;
		places.m_set_places = component_callback< &FeatureSettings::set_places >;

		settings.places( ).set_source( places );

		// the menu lists those values and the row's binds.
		RowMenu::source_t menu{ };

		menu.m_context    = &client( );
		menu.m_offers     = component_callback< &OpenSettings::row_offers >;
		menu.m_place      = component_callback< &OpenSettings::list_place >;
		menu.m_edit_place = component_callback< &OpenSettings::edit_place >;
		menu.m_favourite  = component_callback< &OpenSettings::screen, &SettingsScreen::turn_favourite >;
		menu.m_bind       = component_callback< &OpenSettings::bind_row >;
		menu.m_bound      = component_callback< &OpenSettings::bound_keys >;
		menu.m_unbind     = component_callback< &OpenSettings::unbind_row >;

		settings.set_row_menu( member_callback< &FeatureSettings::row_menu >, &rows, menu );
	}

	std::uint32_t OpenSettings::row_offers( setting_id_t row ) {
		return screen( ).model( ).offers( row );
	}

	bool OpenSettings::list_place( setting_id_t row, std::size_t index, char* label, std::size_t size ) {
		// a game option's are those of the setting the client keeps it in.
		const setting_id_t               setting = screen( ).model( ).place_setting( row );
		const std::vector< exception_t > places  = get< FeatureSettings >( ).places( setting );
		const setting_info_t&            info    = *config( ).info( setting );

		return place_item( places, info, index, label, size );
	}

	void OpenSettings::edit_place( setting_id_t row, std::int32_t index ) {
		screen( ).places( ).open( screen( ).model( ).place_setting( row ), index );
	}

	// the Keys & mouse page opens for the bind's key.
	void OpenSettings::bind_row( setting_id_t setting, bind_kind_t kind ) {
		// a number's bind asks for its two values first.
		if( number_bind( kind ) ) {
			screen( ).edit_values( setting, kind );
			return;
		}

		const std::string name = screen( ).model( ).row_name( setting );
		if( name.empty( ) )
			return;

		const std::string command = setting_bind( kind, name.c_str( ) );
		get< game_options::GameOptionsScreen >( ).capture_setting_bind( command.c_str( ) );
	}

	bool OpenSettings::bound_keys( setting_id_t setting, bind_kind_t kind, char* keys, std::size_t size ) {
		const std::string name = screen( ).model( ).row_name( setting );
		if( name.empty( ) )
			return false;

		// does any key have it?
		const row_binds_t binds = row_binds( game( ), kind, name.c_str( ) );

		if( binds.m_keys.empty( ) )
			return false;

		copy_text( keys, size, binds.m_keys );
		return true;
	}

	// takes a bind the row's menu made off its keys.
	bool OpenSettings::unbind_row( setting_id_t setting, bind_kind_t kind ) {
		const std::string name = screen( ).model( ).row_name( setting );
		if( name.empty( ) )
			return false;

		game_options::GameOptionsScreen& options = get< game_options::GameOptionsScreen >( );
		const row_binds_t                binds   = row_binds( game( ), kind, name.c_str( ) );
		bool                             any_cleared{ };

		for( const std::string& command : binds.m_commands ) {
			const bool cleared = options.clear_setting_bind( command.c_str( ) );
			any_cleared        = any_cleared || cleared;
		}

		return any_cleared;
	}
}
