#include "game_options_model.h"

#include "elements/number_steps.h"
#include "option_table.h"
#include "settings/row_steps.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>

namespace p2sr::game_options {
	namespace {
		// the resolutions offered when the display's can't be read; the
		// current one always joins them.
		constexpr os::display_size_t fallback_resolutions[]{
		    { 1280, 720 },  { 1280, 800 },  { 1366, 768 },  { 1440, 900 },  { 1600, 900 },
		    { 1680, 1050 }, { 1920, 1080 }, { 1920, 1200 }, { 2560, 1080 }, { 2560, 1440 },
		    { 2560, 1600 }, { 3440, 1440 }, { 3840, 2160 },
		};

		// what a key does with command added: after the rest, but a held
		// command ("+jump") goes last: the game runs a bind that starts with
		// one again when the key goes up, so the rest of it would run twice.
		std::string with_command( const std::string& previous, const char* command ) {
			if( previous.empty( ) )
				return command;
			if( previous[ 0 ] == '+' && command[ 0 ] != '+' )
				return std::string{ command } + "; " + previous;

			return previous + "; " + command;
		}

		// the usual aspect ratios, and how far a size may be from one (1366 x
		// 768 is 16:9, 3440 x 1440 and 2560 x 1080 are 21:9).
		struct aspect_t {
			const char* m_name;
			double      m_ratio;
		};
		constexpr aspect_t aspects[]{ { "4:3", 4.0 / 3.0 },     { "5:4", 5.0 / 4.0 },   { "3:2", 3.0 / 2.0 },
		                              { "16:10", 16.0 / 10.0 }, { "16:9", 16.0 / 9.0 }, { "21:9", 21.0 / 9.0 },
		                              { "32:9", 32.0 / 9.0 } };
		constexpr double   aspect_tolerance = 0.03;

		std::int32_t greatest_divisor( std::int32_t left, std::int32_t right ) noexcept {
			while( right != 0 ) {
				const std::int32_t rest = left % right;
				left                    = right;
				right                   = rest;
			}

			return left;
		}

		void set_bind( bind_table_t& binds, std::int32_t code, const char* command ) noexcept {
			auto& slot = binds.m_commands[ static_cast< std::size_t >( code ) ];
			copy_text( slot.data( ), slot.size( ), command );
		}
	}

	std::int32_t next_focus( const option_row_t* rows, std::size_t count, std::int32_t page, std::int32_t section,
	                         std::int32_t focus, std::int32_t move ) noexcept {
		// the shown rows' places: the first, the last, and the focused one's.
		std::size_t first = count;
		std::size_t last  = count;
		std::size_t at    = count;

		for( std::size_t index = 0; rows && index < count; ++index ) {
			const option_row_t& row = rows[ index ];
			if( row.m_heading || row.m_page != page || ( section >= 0 && row.m_section != section ) )
				continue;

			first = first == count ? index : first;
			last  = index;
			at    = row.m_id == focus ? index : at;
		}

		if( first == count )
			return -1;

		if( move == focus_first || move == focus_last )
			return rows[ move == focus_first ? first : last ].m_id;
		if( at == count )
			return rows[ move > 0 ? first : last ].m_id;

		// the next shown row that way; the focused one at an end.
		const std::size_t end  = move > 0 ? last : first;
		std::size_t       next = at;

		while( next != end ) {
			next                    = move > 0 ? next + 1 : next - 1;
			const option_row_t& row = rows[ next ];
			if( !row.m_heading && row.m_page == page && ( section < 0 || row.m_section == section ) )
				return row.m_id;
		}

		return focus;
	}

	const char* aspect_name( std::int32_t width, std::int32_t height ) noexcept {
		if( width <= 0 || height <= 0 )
			return nullptr;

		const double ratio = static_cast< double >( width ) / height;
		for( const aspect_t& aspect : aspects ) {
			if( std::fabs( ratio / aspect.m_ratio - 1.0 ) <= aspect_tolerance )
				return aspect.m_name;
		}

		return nullptr;
	}

	void resolution_label( char* buffer, std::size_t size, std::int32_t width, std::int32_t height ) noexcept {
		if( !buffer || size == 0 )
			return;

		// U+00D7, the multiplication sign, in UTF-8. a ratio that isn't a
		// usual one says something when its terms are small ("5:3");
		// 683:384 doesn't.
		const char*        aspect  = aspect_name( width, height );
		const std::int32_t divisor = width > 0 && height > 0 ? greatest_divisor( width, height ) : 1;
		if( aspect )
			std::snprintf( buffer, size, "%d \xC3\x97 %d (%s)", width, height, aspect );
		else if( width / divisor <= 32 && height / divisor <= 32 )
			std::snprintf( buffer, size, "%d \xC3\x97 %d (%d:%d)", width, height, width / divisor, height / divisor );
		else
			std::snprintf( buffer, size, "%d \xC3\x97 %d", width, height );
	}

	GameOptionsModel::GameOptionsModel( const sources_t& sources ) : m_sources( sources ) {
	}

	std::size_t GameOptionsModel::option_count( ) noexcept {
		return options_size;
	}

	std::size_t GameOptionsModel::option_at( std::size_t position ) const noexcept {
		if( position < options_size )
			return position;

		position -= options_size;
		if( position < m_setting_bind_count )
			return setting_bind_base + position;

		position -= m_setting_bind_count;
		return position < m_custom_action_count ? custom_action_base + position : no_option;
	}

	bool GameOptionsModel::key_option( std::size_t option ) const noexcept {
		return key_command( option ) != nullptr;
	}

	const char* GameOptionsModel::key_command( std::size_t option ) const noexcept {
		if( valid( option ) )
			return options[ option ].m_kind == option_kind_t::key ? options[ option ].m_variable : nullptr;

		if( option >= custom_action_base )
			return option - custom_action_base < m_custom_action_count
			           ? m_custom_actions[ option - custom_action_base ].m_command
			           : nullptr;

		return option >= setting_bind_base && option - setting_bind_base < m_setting_bind_count
		           ? m_setting_binds[ option - setting_bind_base ].m_command
		           : nullptr;
	}

	const char* GameOptionsModel::key_label_of( std::size_t option ) const noexcept {
		if( valid( option ) )
			return options[ option ].m_label;

		if( option >= custom_action_base )
			return option - custom_action_base < m_custom_action_count
			           ? m_custom_actions[ option - custom_action_base ].m_label
			           : "";

		return option >= setting_bind_base && option - setting_bind_base < m_setting_bind_count
		           ? m_setting_binds[ option - setting_bind_base ].m_label
		           : "";
	}

	std::size_t GameOptionsModel::add_setting_bind( const char* command ) {
		settings::bind_kind_t kind{ };
		std::string           setting;
		if( !settings::parse_setting_bind( command, kind, setting ) )
			return no_option;

		// the row as the game's binds would list it, then kept.
		const std::string text = settings::setting_bind( kind, setting.c_str( ) );
		const std::size_t own  = find( text.c_str( ) );
		if( valid( own ) )
			return own;

		std::size_t found{ };
		while( found < m_setting_bind_count && text != m_setting_binds[ found ].m_command )
			++found;

		if( found == m_setting_bind_count ) {
			if( m_setting_bind_count >= max_setting_binds )
				return no_option;

			m_setting_binds[ m_setting_bind_count++ ] = { };
			copy_text( m_setting_binds[ found ].m_command, text );
		}

		m_setting_binds[ found ].m_kept = true;
		read_setting_binds( );
		build( );

		return find( text.c_str( ) );
	}

	bool GameOptionsModel::value_row( std::size_t index, settings::value_row_t& row ) const {
		if( !valid( index ) || options[ index ].m_kind != option_kind_t::number || !m_values[ index ].m_present )
			return false;

		const option_t& option = options[ index ];
		const double    scale  = option.m_percent ? 100.0 : 1.0;
		row                    = { option.m_variable,
		                           option.m_label,
		                           option.m_minimum * scale,
		                           option.m_maximum * scale,
		                           m_values[ index ].m_value * scale,
		                           option.m_percent || option.m_decimals == 0,
		                           option.m_percent };

		return true;
	}

	bool GameOptionsModel::current_text( std::size_t index, std::string& text ) {
		read( );
		if( !valid( index ) || !m_values[ index ].m_present )
			return false;

		const option_t& option = options[ index ];
		const float     value  = m_values[ index ].m_value;

		switch( option.m_kind ) {
		case option_kind_t::number:
			// a percent as its row shows it, without the float's last digits.
			text = format_decimal( option.m_percent ? std::round( value * 10000.0f ) / 100.0f : value );
			return true;

		case option_kind_t::toggle:
			text = ( option.m_special == special_t::invert ? value < 0.0f : !same( value, 0.0f ) ) ? "1" : "0";
			return true;

		case option_kind_t::choice:
			if( option.m_special != special_t::none )
				return false;

			text = format_decimal( value );
			return true;

		case option_kind_t::key:
		case option_kind_t::bound:
			break;
		}

		return false;
	}

	bool GameOptionsModel::press_value( settings::bind_kind_t kind, const settings::value_pair_t& pair, bool pressed ) {
		// the value now: the page may never have been open.
		read( );
		settings::value_row_t row{ };
		double                value{ };
		const std::size_t     index = find( pair.m_name.c_str( ) );

		if( !value_row( index, row ) )
			return false;

		return !settings::press_value( kind, pair, row.m_value, pressed, value ) ||
		       set_value( index, settings::value_text( value ).c_str( ) );
	}

	void GameOptionsModel::relist( ) {
		// the setting binds' ids follow their order, which can change here.
		const std::string capturing = command_of( m_capturing );
		const std::string last      = command_of( m_last_option );
		read_setting_binds( );
		read_bound_keys( );
		list_again( m_capturing, capturing );
		list_again( m_last_option, last );
		build( );
	}

	std::string GameOptionsModel::command_of( std::size_t option ) const {
		const char* command = key_command( option );
		return command ? command : "";
	}

	// a setting bind's id after its place changed.
	void GameOptionsModel::list_again( std::size_t& option, const std::string& command ) const {
		if( option == no_option || option < setting_bind_base )
			return;

		const std::size_t found = find( command.c_str( ) );
		option                  = found < setting_bind_base ? no_option : found;
	}

	void GameOptionsModel::drop_kept( const char* command ) noexcept {
		for( std::size_t index = 0; index < m_setting_bind_count; ++index ) {
			if( std::strcmp( m_setting_binds[ index ].m_command, command ) == 0 )
				m_setting_binds[ index ].m_kept = false;
		}
	}

	void GameOptionsModel::read_setting_binds( ) {
		// the kept rows, then every setting bind on a key, once each.
		std::size_t count{ };
		for( std::size_t index = 0; index < m_setting_bind_count; ++index ) {
			if( m_setting_binds[ index ].m_kept )
				m_setting_binds[ count++ ] = m_setting_binds[ index ];
		}

		m_setting_bind_count = count;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			for( const std::string& part :
			     settings::bind_parts( m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( ) ) ) {
				settings::bind_kind_t kind{ };
				std::string           setting;
				if( m_setting_bind_count >= max_setting_binds ||
				    !settings::parse_setting_bind( part.c_str( ), kind, setting ) )
					continue;

				// a bind a key row of the page's own stands for (Slow walk) is
				// listed there.
				const std::string text  = settings::setting_bind( kind, setting.c_str( ) );
				bool              known = valid( find( text.c_str( ) ) );

				for( std::size_t index = 0; index < m_setting_bind_count && !known; ++index )
					known = text == m_setting_binds[ index ].m_command;

				if( known )
					continue;

				m_setting_binds[ m_setting_bind_count ] = { };
				copy_text( m_setting_binds[ m_setting_bind_count++ ].m_command, text );
			}
		}

		// each row named after its Settings row and what the key does.
		for( std::size_t index = 0; index < m_setting_bind_count; ++index ) {
			setting_bind_row_t&   row = m_setting_binds[ index ];
			settings::bind_kind_t kind{ };
			std::string           setting;
			settings::parse_setting_bind( row.m_command, kind, setting );
			settings::value_pair_t pair;
			const bool values = settings::number_bind( kind ) && settings::parse_value_pair( setting, pair );

			if( values )
				setting = pair.m_name;

			const std::size_t option      = find( setting.c_str( ) );
			const char*       label       = nullptr;
			const char*       description = nullptr;

			if( valid( option ) )
				label = options[ option ].m_label;
			else if( !m_sources.m_setting_text ||
			         !m_sources.m_setting_text( m_sources.m_context, setting.c_str( ), label, description ) || !label )
				label = setting.c_str( );

			std::string kind_label = values ? settings::values_label( kind, pair ) : settings::bind_kind_label( kind );
			kind_label[ 0 ]        = lowercase( kind_label[ 0 ] );
			std::snprintf( row.m_label, sizeof( row.m_label ), "%s: %s", label, kind_label.c_str( ) );
		}

		// by name, so the list doesn't move with the keys.
		std::sort( m_setting_binds.begin( ),
		           m_setting_binds.begin( ) + static_cast< std::ptrdiff_t >( m_setting_bind_count ),
		           []( const setting_bind_row_t& left, const setting_bind_row_t& right ) {
			           return std::strcmp( left.m_label, right.m_label ) < 0;
		           } );
	}

	void GameOptionsModel::read_custom_actions( ) {
		m_custom_action_count = 0;
		while( m_sources.m_custom_action && m_custom_action_count < max_custom_actions ) {
			custom_action_row_t& row = m_custom_actions[ m_custom_action_count ];
			row                      = { };
			if( !m_sources.m_custom_action( m_sources.m_context, m_custom_action_count, row.m_command,
			                                sizeof( row.m_command ), row.m_label, sizeof( row.m_label ) ) )
				break;

			++m_custom_action_count;
		}
	}

	void GameOptionsModel::read( ) {
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			value_t&        value  = m_values[ index ];
			value                  = { };

			if( option.m_kind == option_kind_t::key )
				value.m_present = true;
			else if( option.m_special == special_t::resolution || option.m_special == special_t::display )
				value.m_present = m_video_known;
			else if( m_sources.m_variable )
				value.m_present = m_sources.m_variable( m_sources.m_context, option.m_variable, value.m_value );
		}
	}

	void GameOptionsModel::read_binds( ) {
		m_binds = { };
		if( !m_sources.m_binding )
			return;

		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code )
			set_bind( m_binds, code, m_sources.m_binding( m_sources.m_context, code ) );

		read_setting_binds( );
		read_custom_actions( );
		read_bound_keys( );
	}

	void GameOptionsModel::read_bound_keys( ) {
		std::vector< key_remap_t > remaps;
		for( key_remap_t remap;
		     m_sources.m_key_remap && m_sources.m_key_remap( m_sources.m_context, remaps.size( ), remap ); remap = { } )
			remaps.push_back( std::move( remap ) );

		m_bound_keys = bound_keys( m_binds, remaps, &key_text, this );
		if( m_bound_keys.size( ) > max_bound_keys )
			m_bound_keys.resize( max_bound_keys );
	}

	// each command by its row's name on Controls, a setting bind with its section.
	bool GameOptionsModel::key_text( void* context, const std::string& command, key_text_t& named ) {
		const auto& model = *static_cast< const GameOptionsModel* >( context );
		for( std::size_t position = 0; model.option_at( position ) != no_option; ++position ) {
			const std::size_t option = model.option_at( position );
			if( model.key_option( option ) && command == model.key_command( option ) ) {
				named.m_label = model.key_label_of( option );
				named.m_own   = option < options_size;
				named.m_where = model.setting_section( command.c_str( ) );

				return true;
			}
		}

		return false;
	}

	std::string GameOptionsModel::setting_section( const char* command ) const {
		settings::bind_kind_t  kind{ };
		std::string            setting;
		settings::value_pair_t pair;

		if( !settings::parse_setting_bind( command, kind, setting ) )
			return { };
		if( settings::number_bind( kind ) && settings::parse_value_pair( setting, pair ) )
			setting = pair.m_name;

		// a game option's section on its page, else the Settings row's.
		const std::size_t option  = find( setting.c_str( ) );
		const char*       section = valid( option ) ? options[ option ].m_section
		                            : m_sources.m_setting_section
		                                ? m_sources.m_setting_section( m_sources.m_context, setting.c_str( ) )
		                                : nullptr;

		return section && section[ 0 ] ? section : "Settings";
	}

	const bound_key_t* GameOptionsModel::bound_key( std::size_t option ) const noexcept {
		return option >= key_base && option - key_base < m_bound_keys.size( ) ? &m_bound_keys[ option - key_base ]
		                                                                      : nullptr;
	}

	void GameOptionsModel::set_display_sizes( const os::display_size_t* sizes, std::size_t count ) noexcept {
		m_display_size_count = 0;
		for( std::size_t index = 0; sizes && index < count && m_display_size_count < m_display_sizes.size( ); ++index )
			m_display_sizes[ m_display_size_count++ ] = sizes[ index ];
	}

	void GameOptionsModel::refresh( ) {
		video_mode_t mode{ 0, 0, display_mode_t::unknown };
		m_video_known = m_sources.m_video_mode && m_sources.m_video_mode( m_sources.m_context, mode ) &&
		                mode.m_width > 0 && mode.m_height > 0;
		m_video = mode;

		if( mode.m_display != display_mode_t::unknown )
			m_display = mode.m_display;

		// the display's sizes, or the common ones, and the current size.
		const bool                display = m_display_size_count > 0;
		const os::display_size_t* sizes   = display ? m_display_sizes.data( ) : fallback_resolutions;
		const std::size_t         count   = display ? m_display_size_count : std::size( fallback_resolutions );
		m_resolution_count                = 0;

		for( std::size_t index = 0; index < count; ++index )
			os::add_display_size( m_resolutions.data( ), m_resolutions.size( ), m_resolution_count,
			                      sizes[ index ].m_width, sizes[ index ].m_height );

		if( m_video_known )
			os::add_display_size( m_resolutions.data( ), m_resolutions.size( ), m_resolution_count, m_video.m_width,
			                      m_video.m_height );

		read( );
		read_binds( );
		read_client_rows( );
		build( );
	}

	bool GameOptionsModel::remove_other( std::size_t option, std::size_t index ) {
		const std::vector< other_command_t > others = others_of( option );
		if( index >= others.size( ) )
			return false;

		const other_command_t& other   = others[ index ];
		const char*            current = m_binds.m_commands[ static_cast< std::size_t >( other.m_code ) ].data( );
		const bool done = bind( other.m_code, settings::bind_without( current, other.m_command.c_str( ) ).c_str( ) );
		relist( );

		return done;
	}

	const char* GameOptionsModel::name_of( std::size_t option ) const noexcept {
		if( const bound_key_t* key = bound_key( option ) )
			return settings::engine_key_name( key->m_code );
		if( option >= client_row_base && option - client_row_base < m_client_row_count )
			return m_client_rows[ option - client_row_base ].m_name;

		return valid( option ) ? options[ option ].m_variable : key_command( option );
	}

	std::size_t GameOptionsModel::find( const char* name ) const noexcept {
		for( std::size_t index = 0; name && index < options_size; ++index ) {
			if( options[ index ].m_variable[ 0 ] && std::strcmp( options[ index ].m_variable, name ) == 0 )
				return index;
		}

		for( std::size_t index = 0; name && index < m_setting_bind_count; ++index ) {
			if( std::strcmp( m_setting_binds[ index ].m_command, name ) == 0 )
				return setting_bind_base + index;
		}

		for( std::size_t index = 0; name && index < m_custom_action_count; ++index ) {
			if( std::strcmp( m_custom_actions[ index ].m_command, name ) == 0 )
				return custom_action_base + index;
		}

		return options_size;
	}

	bool GameOptionsModel::run( const char* command ) {
		return m_sources.m_command && m_sources.m_command( m_sources.m_context, command );
	}

	bool GameOptionsModel::apply( std::size_t index, float value ) {
		const option_t&   option = options[ index ];
		const std::string number = format_decimal( value );
		char              command[ 96 ];
		std::snprintf( command, sizeof( command ), "%s %s", option.m_variable, number.c_str( ) );

		if( !run( command ) )
			return false;

		// the stock video dialog writes its options to the game's video config.
		if( option.m_video_config )
			run( "mat_savechanges" );

		// the command runs later in the frame, so the row shows what was sent.
		m_values[ index ].m_value = value;
		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_context, option.m_variable, value );

		build( );
		return true;
	}

	bool GameOptionsModel::set_video_mode( std::int32_t width, std::int32_t height, display_mode_t display ) {
		if( !m_video_known || display == display_mode_t::unknown || width <= 0 || height <= 0 )
			return false;

		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "mat_setvideomode %d %d %d %d", width, height,
		               display == display_mode_t::fullscreen ? 0 : 1, display == display_mode_t::borderless ? 1 : 0 );
		if( !run( command ) )
			return false;

		run( "mat_savechanges" );
		m_video.m_width  = width;
		m_video.m_height = height;
		m_display        = display;
		build( );

		return true;
	}

	bool GameOptionsModel::toggle( std::size_t index ) {
		if( !valid( index ) || !m_values[ index ].m_present || options[ index ].m_kind != option_kind_t::toggle )
			return false;

		const float value = m_values[ index ].m_value;
		if( options[ index ].m_special == special_t::invert )
			return apply( index, -value );

		return apply( index, same( value, 0.0f ) ? 1.0f : 0.0f );
	}

	bool GameOptionsModel::step( std::size_t index, double steps ) {
		if( !valid( index ) || !m_values[ index ].m_present || steps == 0.0 )
			return false;

		const option_t& option = options[ index ];
		const float     value  = m_values[ index ].m_value;
		if( option.m_kind == option_kind_t::number ) {
			// stepped as the row shows it: a percent in whole percents.
			const double scale  = option.m_percent ? 100.0 : 1.0;
			const double finest = option.m_percent ? 1.0 : std::pow( 10.0, -option.m_decimals );
			const auto   next =
			    static_cast< float >( step_number( value * scale, steps, settings::row_steps( option.m_variable ),
			                                       option.m_minimum * scale, option.m_maximum * scale, finest ) /
			                          scale );

			// a step that rounds to the same float stays.
			return !same( next, value ) && apply( index, next );
		}

		if( option.m_kind != option_kind_t::choice )
			return false;

		// the previous or next entry, wrapping; from a value off the list
		// the first or the last.
		const std::size_t count = choice_count( index );
		if( count == 0 )
			return false;

		const std::size_t current = current_choice( index );
		const std::size_t next    = current >= count ? ( steps > 0.0 ? 0 : count - 1 )
		                            : steps > 0.0    ? ( current + 1 ) % count
		                                             : ( current + count - 1 ) % count;

		return choose( index, next );
	}

	std::size_t GameOptionsModel::choice_count( std::size_t index ) const noexcept {
		if( !valid( index ) || !m_values[ index ].m_present || options[ index ].m_kind != option_kind_t::choice )
			return 0;

		switch( options[ index ].m_special ) {
		case special_t::resolution:
			return m_display == display_mode_t::unknown ? 0 : m_resolution_count;

		case special_t::display:
			return std::size( display_choices );

		default:
			return options[ index ].m_choice_count;
		}
	}

	bool GameOptionsModel::choice_label( std::size_t index, std::size_t choice, char* buffer,
	                                     std::size_t size ) const noexcept {
		if( !buffer || size == 0 || choice >= choice_count( index ) )
			return false;

		if( options[ index ].m_special == special_t::resolution )
			resolution_label( buffer, size, m_resolutions[ choice ].m_width, m_resolutions[ choice ].m_height );
		else if( options[ index ].m_special == special_t::display )
			copy_text( buffer, size, display_choices[ choice ].m_label );
		else
			copy_text( buffer, size, options[ index ].m_choices[ choice ].m_label );

		return true;
	}

	std::size_t GameOptionsModel::current_choice( std::size_t index ) const noexcept {
		const std::size_t count = choice_count( index );
		if( count == 0 )
			return count;

		switch( options[ index ].m_special ) {
		case special_t::resolution:
			for( std::size_t choice = 0; choice < count; ++choice ) {
				if( m_resolutions[ choice ].m_width == m_video.m_width &&
				    m_resolutions[ choice ].m_height == m_video.m_height )
					return choice;
			}

			return count;

		case special_t::display:
			return m_display == display_mode_t::unknown ? count : static_cast< std::size_t >( m_display );

		default:
			return choice_of( options[ index ], m_values[ index ].m_value );
		}
	}

	bool GameOptionsModel::choose( std::size_t index, std::size_t choice ) {
		if( choice >= choice_count( index ) )
			return false;

		// a new video mode is on trial, from the mode before its first
		// change; going back to that one by hand ends the trial.
		const video_mode_t before{ m_video.m_width, m_video.m_height, m_display };
		video_mode_t       after = before;

		switch( options[ index ].m_special ) {
		case special_t::resolution:
			after.m_width  = m_resolutions[ choice ].m_width;
			after.m_height = m_resolutions[ choice ].m_height;
			break;

		case special_t::display:
			after.m_display = static_cast< display_mode_t >( choice );
			break;

		default:
			return apply( index, options[ index ].m_choices[ choice ].m_value );
		}

		if( !set_video_mode( after.m_width, after.m_height, after.m_display ) )
			return false;

		// a mode the engine couldn't name can't come back: no trial from it.
		if( !m_trial )
			m_trial_from = before;

		m_trial = m_trial_from.m_display != display_mode_t::unknown &&
		          ( after.m_width != m_trial_from.m_width || after.m_height != m_trial_from.m_height ||
		            after.m_display != m_trial_from.m_display );
		m_trial_serial += m_trial ? 1 : 0;

		return true;
	}

	bool GameOptionsModel::keep_video( ) noexcept {
		const bool trial = m_trial;
		m_trial          = false;

		return trial;
	}

	bool GameOptionsModel::revert_video( ) {
		if( !m_trial )
			return false;

		m_trial = false;
		return set_video_mode( m_trial_from.m_width, m_trial_from.m_height, m_trial_from.m_display );
	}

	bool GameOptionsModel::set_value( std::size_t index, const char* text ) {
		if( !valid( index ) || !m_values[ index ].m_present || !text )
			return false;

		const option_t& option = options[ index ];
		double          parsed{ };

		// a percent row may keep the '%' it shows.
		if( !parse_decimal( trim( text, " \t%" ), parsed ) )
			return false;

		float value = static_cast< float >( parsed );
		switch( option.m_kind ) {
		case option_kind_t::number:
			// a percent row is typed as a percent; a value past an end is
			// moved to it, as the client's own settings do.
			if( option.m_percent )
				value /= 100.0f;

			return apply( index, std::clamp( value, option.m_minimum, option.m_maximum ) );

		case option_kind_t::toggle:
			if( option.m_special == special_t::invert )
				return ( value != 0.0f ) == ( m_values[ index ].m_value < 0.0f ) ||
				       apply( index, -m_values[ index ].m_value );
			if( value != 0.0f && value != 1.0f )
				return false;

			return apply( index, value );

		case option_kind_t::choice:
			if( option.m_special != special_t::none || choice_of( option, value ) == option.m_choice_count )
				return false;

			return apply( index, value );

		case option_kind_t::key:
		case option_kind_t::bound:
			break;
		}

		return false;
	}

	bool GameOptionsModel::bind( std::int32_t code, const char* command ) {
		const char* name = settings::engine_key_name( code );
		if( !name || !command || std::strchr( command, '"' ) )
			return false;

		// a longer line would lose its end.
		char line[ max_bind_length ];
		if( std::strlen( command ) + std::strlen( name ) + 16 > sizeof( line ) )
			return false;
		if( command[ 0 ] )
			std::snprintf( line, sizeof( line ), "bind \"%s\" \"%s\"", name, command );
		else
			std::snprintf( line, sizeof( line ), "unbind \"%s\"", name );
		if( !run( line ) )
			return false;

		set_bind( m_binds, code, command );
		return true;
	}

	bool GameOptionsModel::begin_capture( std::size_t index ) {
		if( !key_option( index ) && !bound_key( index ) )
			return false;

		m_capturing = index;
		build( );

		return true;
	}

	void GameOptionsModel::cancel_capture( ) {
		if( m_capturing == no_option )
			return;

		m_capturing = no_option;
		build( );
	}

	bool GameOptionsModel::capture_key( std::int32_t code ) {
		if( !capturing( ) )
			return false;

		if( code == settings::key_escape ) {
			cancel_capture( );
			return false;
		}

		// keys the engine can't bind keep the capture waiting.
		if( code <= settings::key_none || code >= static_cast< std::int32_t >( bind_code_count ) ||
		    !settings::engine_key_name( code ) )
			return false;

		return add_key( code );
	}

	bool GameOptionsModel::add_key( std::int32_t code ) {
		if( bound_key( m_capturing ) ) {
			const std::size_t option = m_capturing;
			m_capturing              = no_option;

			return move_key( option, code );
		}

		const std::size_t index   = m_capturing;
		const char*       command = key_command( index );
		m_capturing               = no_option;
		m_last_note[ 0 ]          = '\0';
		m_last_option             = index;

		// a key the action has already: nothing to send.
		const std::string previous = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
		if( settings::bind_has( previous.c_str( ), command ) ) {
			build( );
			return true;
		}

		// added to what the key does already.
		const bool done = also_bind( code, command );
		if( !done )
			std::snprintf( m_last_note.data( ), m_last_note.size( ), "%s can't do any more", key_label( code ) );
		if( done )
			drop_kept( command );

		relist( );
		return done;
	}

	bool GameOptionsModel::remove_key( std::size_t index, std::int32_t code ) {
		if( !key_option( index ) || code <= settings::key_none ||
		    code >= static_cast< std::int32_t >( bind_code_count ) )
			return false;

		const char* command = key_command( index );
		const char* current = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
		if( !settings::bind_has( current, command ) )
			return false;

		if( m_last_option == index )
			m_last_note[ 0 ] = '\0';

		const bool done = bind( code, settings::bind_without( current, command ).c_str( ) );
		drop_kept( command );
		relist( );

		return done;
	}

	template < typename edit_t >
	bool GameOptionsModel::undoable( const char* text, edit_t edit ) {
		// what the edit changes, read off copies from before it.
		const auto values = m_values;
		const auto binds  = std::make_unique< bind_table_t >( m_binds );
		const bool done   = edit( );

		forget_undo( );
		for( std::size_t index = 0; index < options_size; ++index ) {
			if( values[ index ].m_present && m_values[ index ].m_present &&
			    !same( values[ index ].m_value, m_values[ index ].m_value ) )
				m_undo_values.push_back( { index, values[ index ].m_value, m_values[ index ].m_value } );
		}

		for( std::size_t code = 1; code < bind_code_count; ++code ) {
			const char* before = binds->m_commands[ code ].data( );
			const char* after  = m_binds.m_commands[ code ].data( );
			if( std::strcmp( before, after ) != 0 )
				m_undo_binds.push_back( { static_cast< std::int32_t >( code ), before, after } );
		}

		if( !m_undo_values.empty( ) || !m_undo_binds.empty( ) ) {
			copy_text( m_undo_text.data( ), m_undo_text.size( ), text );
			++m_undo_serial;
		}

		return done;
	}

	bool GameOptionsModel::undo( ) {
		if( !can_undo( ) )
			return false;

		// each change back, unless something else changed it since.
		const std::vector< value_change_t > values = std::move( m_undo_values );
		const std::vector< bind_change_t >  binds  = std::move( m_undo_binds );
		forget_undo( );
		bool done = true;

		for( const value_change_t& change : values ) {
			if( m_values[ change.m_option ].m_present && same( m_values[ change.m_option ].m_value, change.m_after ) )
				done = apply( change.m_option, change.m_before ) && done;
		}

		for( const bind_change_t& change : binds ) {
			if( change.m_after == m_binds.m_commands[ static_cast< std::size_t >( change.m_code ) ].data( ) )
				done = bind( change.m_code, change.m_before.c_str( ) ) && done;
		}

		relist( );
		return done;
	}

	void GameOptionsModel::forget_undo( ) noexcept {
		m_undo_values.clear( );
		m_undo_binds.clear( );
		m_undo_text[ 0 ] = '\0';
	}

	bool GameOptionsModel::clear_key( std::size_t index ) {
		if( bound_key( index ) )
			return clear_bound( index );

		// a Settings row's bind or a custom action waiting in Your keys for
		// another key: Clear only stops the wait.
		if( m_capturing == index && index >= setting_bind_base && !keys_of( key_command( index ) ).empty( ) ) {
			cancel_capture( );
			return true;
		}

		if( !key_option( index ) )
			return false;

		if( m_capturing == index )
			m_capturing = no_option;
		if( m_last_option == index )
			m_last_note[ 0 ] = '\0';

		const std::string command = key_command( index );
		const std::string text    = std::string{ "Cleared the keys of " } + key_label_of( index );

		return undoable( text.c_str( ), [ & ] { return unbind_command( command.c_str( ) ); } );
	}

	bool GameOptionsModel::unbind_command( const char* command ) {
		bool done = true;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const char* current = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
			if( settings::bind_has( current, command ) )
				done = bind( code, settings::bind_without( current, command ).c_str( ) ) && done;
		}

		drop_kept( command );
		relist( );

		return done;
	}

	bool GameOptionsModel::default_value( std::size_t index, float& value ) const noexcept {
		if( !valid( index ) || options[ index ].m_kind == option_kind_t::key )
			return false;

		for( const value_default_t& entry : value_defaults ) {
			if( std::strcmp( entry.m_variable, options[ index ].m_variable ) == 0 ) {
				value = entry.m_value;
				return true;
			}
		}

		return false;
	}

	bool GameOptionsModel::at_default( std::size_t index ) const noexcept {
		if( !valid( index ) )
			return false;

		const option_t& option = options[ index ];
		if( option.m_kind == option_kind_t::key ) {
			// exactly the game's keys: each key has the action when it is one of them.
			for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
				bool expected{ };
				for( const default_bind_t& bind : default_binds )
					expected = expected || ( std::strcmp( bind.m_command, option.m_variable ) == 0 &&
					                         settings::key_named( bind.m_key ) == code );

				if( expected != settings::bind_has( m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( ),
				                                    option.m_variable ) )
					return false;
			}

			return true;
		}

		float value{ };
		if( !m_values[ index ].m_present || !default_value( index, value ) )
			return false;

		return option.m_special == special_t::invert ? m_values[ index ].m_value >= 0.0f
		                                             : same( m_values[ index ].m_value, value );
	}

	bool GameOptionsModel::reset_value( std::size_t index ) {
		float value{ };
		if( !m_values[ index ].m_present || !default_value( index, value ) )
			return false;
		if( at_default( index ) )
			return true;

		// not inverted, at the same sensitivity.
		if( options[ index ].m_special == special_t::invert )
			value = std::fabs( m_values[ index ].m_value );

		return apply( index, value );
	}

	bool GameOptionsModel::reset_keys( std::size_t index ) {
		const char* command = options[ index ].m_variable;
		if( m_capturing == index )
			m_capturing = no_option;
		if( m_last_option == index )
			m_last_note[ 0 ] = '\0';

		// off every key, then on the game's, after what those do already.
		bool done = true;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const char* current = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
			if( settings::bind_has( current, command ) )
				done = bind( code, settings::bind_without( current, command ).c_str( ) ) && done;
		}

		for( const default_bind_t& bind : default_binds ) {
			if( std::strcmp( bind.m_command, command ) == 0 )
				done = also_bind( settings::key_named( bind.m_key ), command ) && done;
		}

		relist( );
		return done;
	}

	bool GameOptionsModel::move_key( std::size_t option, std::int32_t code ) {
		const bound_key_t* found = bound_key( option );
		if( !found )
			return false;

		const bound_key_t key = *found;
		m_last_note[ 0 ]      = '\0';
		m_last_option         = no_option;

		if( code == key.m_code ) {
			build( );
			return true;
		}

		// the bind's jobs join what the new key does, as one undoable edit;
		// a remap's key is its action's step.
		bool done = true;
		if( std::any_of( key.m_jobs.begin( ), key.m_jobs.end( ),
		                 []( const key_job_t& job ) { return job.m_source != key_source_t::remap; } ) ) {
			const std::string text = std::string{ key_label( key.m_code ) } + " moved to " + key_label( code );
			done                   = undoable( text.c_str( ), [ & ] { return move_binds( key, code ); } );
		}

		for( const key_job_t& job : key.m_jobs ) {
			if( job.m_source == key_source_t::remap )
				done = m_sources.m_remap_key &&
				       m_sources.m_remap_key( m_sources.m_context, job.m_action, job.m_step, code ) && done;
		}

		relist( );
		if( !done ) {
			std::snprintf( m_last_note.data( ), m_last_note.size( ), "%s can't do any more", key_label( code ) );
			m_last_option = option;
			build( );
		}

		return done;
	}

	bool GameOptionsModel::move_binds( const bound_key_t& key, std::int32_t code ) {
		bool moved = true;
		for( const key_job_t& job : key.m_jobs )
			moved = moved && ( job.m_source == key_source_t::remap || also_bind( code, job.m_command.c_str( ) ) );

		moved = moved && bind( key.m_code, "" );
		relist( );

		return moved;
	}

	bool GameOptionsModel::clear_bound( std::size_t option ) {
		const bound_key_t* found = bound_key( option );
		if( !found )
			return false;

		const bound_key_t key = *found;
		if( m_capturing == option )
			m_capturing = no_option;

		bool done = true;
		if( m_binds.m_commands[ static_cast< std::size_t >( key.m_code ) ][ 0 ] ) {
			const std::string text = std::string{ "Cleared " } + key_label( key.m_code );
			done                   = undoable( text.c_str( ), [ this, &key ] { return bind( key.m_code, "" ); } );
		}

		for( const key_job_t& job : key.m_jobs ) {
			if( job.m_source == key_source_t::remap )
				done = m_sources.m_remap_key &&
				       m_sources.m_remap_key( m_sources.m_context, job.m_action, job.m_step, settings::key_none ) &&
				       done;
		}

		relist( );
		return done;
	}

	bool GameOptionsModel::also_bind( std::int32_t code, const char* command ) {
		if( code <= settings::key_none || code >= static_cast< std::int32_t >( bind_code_count ) )
			return false;

		const std::string previous = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
		return settings::bind_has( previous.c_str( ), command ) ||
		       bind( code, with_command( previous, command ).c_str( ) );
	}

	bool GameOptionsModel::reset( std::size_t index ) {
		if( !valid( index ) )
			return false;

		if( options[ index ].m_kind != option_kind_t::key )
			return reset_value( index );

		if( !has_default_keys( options[ index ].m_variable ) )
			return false;

		const std::string text = std::string{ "Reset the keys of " } + options[ index ].m_label;
		return undoable( text.c_str( ), [ this, index ] { return reset_keys( index ); } );
	}

	bool GameOptionsModel::restore_defaults( page_t page ) {
		return undoable( "Restored the defaults", [ this, page ] { return reset_page( page ); } );
	}

	bool GameOptionsModel::reset_page( page_t page ) {
		bool done = true;
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			if( option.m_page != page )
				continue;

			float value{ };
			if( option.m_kind == option_kind_t::key && has_default_keys( option.m_variable ) )
				done = reset_keys( index ) && done;
			else if( option.m_kind != option_kind_t::key && default_value( index, value ) &&
			         m_values[ index ].m_present )
				done = reset_value( index ) && done;
		}

		return done;
	}

	bool GameOptionsModel::clear_command( const char* command ) {
		if( !command || !command[ 0 ] )
			return false;

		bool found{ };
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			// read the engine's bind when it is there: Controls may
			// never have opened, so m_binds can still be empty.
			const char* current = m_sources.m_binding
			                          ? m_sources.m_binding( m_sources.m_context, code )
			                          : m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
			if( !settings::bind_has( current, command ) )
				continue;

			found = true;
			if( !bind( code, settings::bind_without( current, command ).c_str( ) ) )
				return false;
		}

		if( found ) {
			drop_kept( command );
			relist( );
		}

		return found;
	}

	std::size_t GameOptionsModel::mismatches( ) const {
		std::size_t count{ };
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			if( !m_values[ index ].m_present || option.m_kind == option_kind_t::key ||
			    option.m_special == special_t::resolution || option.m_special == special_t::display )
				continue;

			float now{ };
			if( !m_sources.m_variable || !m_sources.m_variable( m_sources.m_context, option.m_variable, now ) ||
			    !same( now, m_values[ index ].m_value ) )
				++count;
		}

		video_mode_t mode{ 0, 0, display_mode_t::unknown };
		if( m_video_known && m_sources.m_video_mode && m_sources.m_video_mode( m_sources.m_context, mode ) &&
		    ( mode.m_width != m_video.m_width || mode.m_height != m_video.m_height ) )
			++count;
		if( m_sources.m_binding ) {
			for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
				const char* now = m_sources.m_binding( m_sources.m_context, code );
				if( std::strcmp( now ? now : "", m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( ) ) !=
				    0 )
					++count;
			}
		}

		return count;
	}

	std::string GameOptionsModel::keys_of( const char* command ) const {
		return key_names_of( command, settings::engine_key_name );
	}

	std::string GameOptionsModel::key_labels_of( const char* command ) const {
		return key_names_of( command, settings::key_display_name );
	}

	std::string GameOptionsModel::key_names_of( const char* command,
	                                            const char* ( *name )( std::int32_t ) noexcept ) const {
		std::string keys;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const char* key = name( code );
			if( !key ||
			    !settings::bind_has( m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( ), command ) )
				continue;

			if( !keys.empty( ) )
				keys += ", ";

			keys += key;
		}

		return keys;
	}
}
