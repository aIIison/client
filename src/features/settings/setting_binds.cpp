#include "setting_binds.h"

#include "text.h"

#include <cctype>
#include <cstring>

namespace p2sr::settings {
	namespace {
		struct bind_name_t {
			bind_kind_t m_kind;
			const char* m_command;
			const char* m_label;
		};

		constexpr bind_name_t bind_names[]{
		    { bind_kind_t::toggle, toggle_command, "Toggle" },
		    { bind_kind_t::hold_on, hold_on_command, "On while held" },
		    { bind_kind_t::hold_off, hold_off_command, "Off while held" },
		};

		bool setting_character( char character ) noexcept {
			return std::isalnum( static_cast< unsigned char >( character ) ) || character == '_' || character == '.';
		}
	}

	std::string setting_bind( bind_kind_t kind, const char* setting ) {
		for( const bind_name_t& name : bind_names ) {
			if( name.m_kind == kind )
				return std::string{ name.m_command } + " " + ( setting ? setting : "" );
		}

		return { };
	}

	bool parse_setting_bind( const char* part, bind_kind_t& kind, std::string& setting ) {
		const std::string text = trim( part ? part : "" );
		for( const bind_name_t& name : bind_names ) {
			const std::size_t length = std::strlen( name.m_command );
			if( text.compare( 0, length, name.m_command ) != 0 || text.size( ) <= length + 1 || text[ length ] != ' ' )
				continue;

			const std::string word = trim( text.substr( length + 1 ) );
			bool              ok   = !word.empty( );
			for( const char character : word )
				ok = ok && setting_character( character );
			if( !ok )
				return false;

			kind    = name.m_kind;
			setting = word;
			return true;
		}

		return false;
	}

	const char* bind_kind_label( bind_kind_t kind ) noexcept {
		for( const bind_name_t& name : bind_names ) {
			if( name.m_kind == kind )
				return name.m_label;
		}

		return "";
	}
}
