// the rows a custom action's step can set, and setting them.
#include "step_rows.h"

#include "elements/number_steps.h"
#include "settings/row_steps.h"
#include "settings/setting_binds.h"
#include "settings/settings_layout.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace p2sr::custom_actions {
	namespace {
		std::size_t offered_count( const setting_info_t& info ) noexcept {
			std::size_t count = 0;
			while( count < info.m_choice_count && info.m_choices[ count ].m_id )
				++count;

			return count;
		}

		// "HUD & crosshair · Crosshair".
		std::string place_of( std::size_t page, const char* section ) {
			return std::string{ settings::layout_pages[ page ].m_label } + " \xC2\xB7 " + section;
		}

		// a Settings row's place; a mod's is its name.
		std::string setting_where( const setting_info_t& info ) {
			if( std::strcmp( info.m_owner, "client" ) != 0 )
				return place_of( settings::mods_page, info.m_owner );

			return place_of( settings::shown_page( info ), settings::section_label( settings::shown_section( info ) ) );
		}

		// the row's saved value, as a step holds it.
		std::string saved_text( const Config& config, setting_id_t setting, const setting_info_t& info ) {
			switch( info.m_type ) {
			case setting_type_t::toggle:
				return config.saved( setting ) != 0.0 ? "1" : "0";

			case setting_type_t::integer:
			case setting_type_t::decimal:
				return settings::value_text( config.saved( setting ) );

			case setting_type_t::choice:
				return config.text( setting );

			default:
				return { };
			}
		}

		// a Settings row a player sets with a switch, a number or a list;
		// false for any other.
		bool setting_row( const Config& config, setting_id_t setting, const setting_info_t& info, step_row_t& row ) {
			row.m_kind        = step_kind_t::setting;
			row.m_row         = info.m_name;
			row.m_label       = info.m_label;
			row.m_where       = setting_where( info );
			row.m_description = info.m_description ? info.m_description : "";
			row.m_value       = saved_text( config, setting, info );

			// the control its value has; a type without one can't be a step.
			switch( info.m_type ) {
			case setting_type_t::toggle:
				row.m_value_kind = value_kind_t::toggle;
				break;

			case setting_type_t::integer:
			case setting_type_t::decimal:
				row.m_value_kind = value_kind_t::number;
				row.m_whole      = info.m_type == setting_type_t::integer;
				row.m_minimum    = info.m_minimum;
				row.m_maximum    = info.m_maximum;
				row.m_steps      = settings::row_steps( info.m_name );
				break;

			case setting_type_t::choice:
				row.m_value_kind = value_kind_t::choice;
				for( std::size_t index = 0; index < offered_count( info ); ++index )
					row.m_choices.push_back( { info.m_choices[ index ].m_id, info.m_choices[ index ].m_label } );

				if( row.m_choices.empty( ) )
					return false;

				break;

			default:
				return false;
			}

			return true;
		}

		// a game option's switch or number; false for a list, whose entries a step can't name.
		bool option_row( const game_options::GameOptionsModel& options, std::size_t option, const char* name,
		                 step_row_t& row ) {
			const settings::layout_section_t* section{ };
			if( !settings::find_layout_row( name, &section ) )
				return false;

			settings::row_t shown{ };
			options.fill_row( option, shown );
			row.m_kind        = step_kind_t::option;
			row.m_row         = name;
			row.m_label       = shown.m_label;
			row.m_where       = place_of( section->m_page, section->m_label );
			row.m_description = shown.m_description;

			if( shown.m_type == static_cast< std::int32_t >( setting_type_t::toggle ) ) {
				row.m_value_kind = value_kind_t::toggle;
				row.m_value      = shown.m_on ? "1" : "0";
				return true;
			}

			settings::value_row_t value{ };
			if( !options.value_row( option, value ) )
				return false;

			row.m_value_kind = value_kind_t::number;
			row.m_whole      = value.m_whole;
			row.m_minimum    = value.m_minimum;
			row.m_maximum    = value.m_maximum;
			row.m_steps      = settings::row_steps( name );
			row.m_unit       = value.m_percent ? "%" : "";
			row.m_value      = settings::value_text( value.m_value );

			return true;
		}

		// a key row of the game's own + actions; the client's commands (Slow walk's +p2sr_hold) aren't one.
		bool action_row( const game_options::option_row_t& shown, const char* name, step_row_t& row ) {
			if( !name || name[ 0 ] != '+' || std::strncmp( name, "+p2sr_", 6 ) == 0 )
				return false;

			row.m_kind        = step_kind_t::game_action;
			row.m_value_kind  = value_kind_t::game_action;
			row.m_row         = name;
			row.m_label       = shown.m_label;
			row.m_where       = place_of( settings::controls_page, "Game action" );
			row.m_description = shown.m_description;

			return true;
		}

		// the setting a step sets; invalid_setting for a step of another kind.
		setting_id_t setting_of( const Config& config, const step_t& step ) noexcept {
			return step.m_kind == step_kind_t::setting ? config.find( step.m_row.c_str( ) ) : invalid_setting;
		}
	}

	std::vector< step_row_t > step_rows( const Config& config, const game_options::GameOptionsModel& options ) {
		std::vector< step_row_t > rows;

		// a key that does another action comes first.
		step_row_t remap;
		remap.m_kind       = step_kind_t::key_remap;
		remap.m_value_kind = value_kind_t::key_remap;
		remap.m_label      = "Key does\xE2\x80\xA6";
		remap.m_where      = "A key runs a game action instead of its own while this action is on";
		rows.push_back( remap );

		// Settings' rows a player sets with a switch, a number or a list.
		const std::size_t option_count = game_options::GameOptionsModel::option_count( );
		for( setting_id_t setting = 0; setting < config.count( ); ++setting ) {
			const setting_info_t* info = config.info( setting );
			if( !info || !settings::SettingsModel::listed( *info ) )
				continue;

			// a game option's own setting shows as that option.
			if( options.find( info->m_name ) < option_count )
				continue;

			if( step_row_t row; setting_row( config, setting, *info, row ) )
				rows.push_back( row );
		}

		// the game options' switches and numbers.
		for( std::size_t option = 0; option < option_count; ++option ) {
			const char* name = options.name_of( option );
			std::size_t found{ };
			if( !name || !options.find_row( name, found ) )
				continue;

			if( step_row_t row; option_row( options, option, name, row ) )
				rows.push_back( row );
		}

		// the game's actions, from the key rows.
		for( std::size_t index = 0; index < *options.row_count( ); ++index ) {
			const game_options::option_row_t& shown  = options.rows( )[ index ];
			const auto                        option = static_cast< std::size_t >( shown.m_id );
			if( shown.m_heading || shown.m_id < 0 || option >= option_count )
				continue;

			if( step_row_t row; action_row( shown, options.name_of( option ), row ) )
				rows.push_back( row );
		}

		return rows;
	}

	const step_row_t* find_row( const std::vector< step_row_t >& rows, step_kind_t kind,
	                            const std::string& row ) noexcept {
		for( const step_row_t& each : rows ) {
			if( each.m_kind == kind && each.m_row == row )
				return &each;
		}

		return nullptr;
	}

	std::string value_label( const step_row_t& row, const std::string& value ) {
		switch( row.m_value_kind ) {
		case value_kind_t::toggle:
			return value == "1" ? "On" : "Off";

		case value_kind_t::number: {
			double number{ };
			return parse_decimal( value, number ) ? settings::value_text( number ) + row.m_unit : value;
		}

		case value_kind_t::choice:
			for( const row_choice_t& choice : row.m_choices ) {
				if( choice.m_id == value )
					return choice.m_label;
			}

			return value;

		case value_kind_t::game_action:
		case value_kind_t::key_remap:
			break;
		}

		return "Held";
	}

	std::string stepped_value( const step_row_t& row, const std::string& value, double steps ) {
		switch( row.m_value_kind ) {
		case value_kind_t::toggle:
			return value == "1" ? "0" : "1";

		case value_kind_t::number: {
			double number{ };
			if( !parse_decimal( value, number ) )
				number = row.m_minimum;

			const double finest = row.m_whole ? 1.0 : finest_decimal;
			const double next   = step_number( number, steps, row.m_steps, row.m_minimum, row.m_maximum, finest );
			return settings::value_text( row.m_whole ? std::round( next ) : next );
		}

		case value_kind_t::choice: {
			const std::size_t count = row.m_choices.size( );
			if( count == 0 )
				return value;

			std::size_t index = 0;
			while( index < count && row.m_choices[ index ].m_id != value )
				++index;

			// a value the list no longer has starts at the first choice.
			if( index == count )
				return row.m_choices[ 0 ].m_id;

			const std::size_t move = steps < 0.0 ? count - 1 : 1;
			return row.m_choices[ ( index + move ) % count ].m_id;
		}

		case value_kind_t::game_action:
		case value_kind_t::key_remap:
			break;
		}

		return value;
	}

	bool read_step( const Config& config, game_options::GameOptionsModel& options, const step_t& step,
	                std::string& value ) {
		if( step.m_kind == step_kind_t::option )
			return options.current_text( options.find( step.m_row.c_str( ) ), value );

		const setting_id_t    setting = setting_of( config, step );
		const setting_info_t* info    = config.info( setting );
		if( !info )
			return false;

		value = saved_text( config, setting, *info );
		return !value.empty( ) || info->m_type == setting_type_t::choice;
	}

	bool sent_text( const Config& config, game_options::GameOptionsModel& options, const step_t& step,
	                std::string& text ) {
		if( step.m_kind == step_kind_t::option )
			return options.sent_text( options.find( step.m_row.c_str( ) ), text );

		return read_step( config, options, step, text );
	}

	bool write_step( const Config& config, settings::SettingsModel& settings, game_options::GameOptionsModel& options,
	                 const step_t& step, const char* value ) {
		if( !value )
			return false;
		if( step.m_kind == step_kind_t::option )
			return options.set_value( options.find( step.m_row.c_str( ) ), value );

		const setting_id_t    setting = setting_of( config, step );
		const setting_info_t* info    = config.info( setting );
		if( !info )
			return false;

		// a switch is clicked only when it isn't there yet; a locked one refuses either way.
		if( info->m_type == setting_type_t::toggle ) {
			const bool on = std::strcmp( value, "1" ) == 0;
			if( on == ( config.saved( setting ) != 0.0 ) )
				return !settings.locked( setting );

			return settings.toggle( setting );
		}

		return settings.set_value( setting, value );
	}

	bool store_row( Config& config, const step_t& step, const char* value ) {
		// only a setting row can be stored.
		const setting_id_t    setting = step.m_kind == step_kind_t::setting ? config.find( step.m_row.c_str( ) )
		                                                                    : invalid_setting;
		const setting_info_t* info    = config.info( setting );
		double                number{ };

		if( !info || !value )
			return false;

		// text goes in as it is.
		if( info->m_type == setting_type_t::text || info->m_type == setting_type_t::choice )
			return config.set_text( setting, value );

		// everything else is a number, kept in the row's range.
		if( !parse_decimal( value, number ) )
			return false;

		number = std::clamp( number, info->m_minimum, info->m_maximum );

		switch( info->m_type ) {
		case setting_type_t::toggle:
			return config.set_toggle( setting, number != 0.0 );
		case setting_type_t::integer:
			return config.set_integer( setting, static_cast< std::int32_t >( std::lround( number ) ) );
		case setting_type_t::decimal:
			return config.set_decimal( setting, static_cast< float >( number ) );
		default:
			return false;
		}
	}
}
