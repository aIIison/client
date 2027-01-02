#pragma once

#include "private_member.h"
#include "ui_backend.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace p2sr::tests {
	inline std::vector< ui_command_t > UiBackend::* g_ui_commands{ };
	template struct private_member_t< g_ui_commands, &UiBackend::m_commands >;

	// a bound value as text: a toggle is "0" or "1".
	inline std::string bound_text( const ui_command_t& bound ) {
		char text[ 32 ]{ };

		switch( bound.m_type ) {
		case ui_value_t::text:
			return static_cast< const char* >( bound.m_pointer );

		case ui_value_t::toggle:
			return *static_cast< const bool* >( bound.m_pointer ) ? "1" : "0";

		case ui_value_t::integer:
			return std::to_string( *static_cast< const std::int32_t* >( bound.m_pointer ) );

		case ui_value_t::decimal:
			std::snprintf( text, sizeof( text ), "%g", static_cast< double >( *static_cast< const float* >( bound.m_pointer ) ) );
			return text;
		}

		return text;
	}

	// what was bound last to that model under that name; null for nothing. without a device no command of the UI runs, so
	// they all wait in its queue.
	inline const ui_command_t* find_bound( const char* model, const char* name ) {
		ui_model_t          which = invalid_model;
		const ui_command_t* bound{ };

		for( const ui_command_t& command : UiBackend::instance( ).*g_ui_commands ) {
			if( command.m_kind == ui_command_t::kind_t::create_model && command.m_name == model ) {
				which = command.m_model;
				bound = nullptr;
			}

			const bool binds = command.m_kind == ui_command_t::kind_t::bind || command.m_kind == ui_command_t::kind_t::bind_list;
			if( binds && command.m_model == which && command.m_name == name )
				bound = &command;
		}

		return bound;
	}

	// what a screen, a HUD element or a row shows there: the value it bound, now. "" when it bound none.
	inline std::string shown( const char* model, const char* name ) {
		const ui_command_t* const bound = find_bound( model, name );
		return bound ? bound_text( *bound ) : std::string{ };
	}

	// a list that it bound there, as it is now.
	template < typename row_t >
	struct shown_rows_t {
		const row_t*       m_rows{ };
		const std::size_t* m_count{ };

		std::size_t count( ) const {
			return m_count ? *m_count : 0;
		}

		const row_t& operator[]( std::size_t index ) const {
			return m_rows[ index ];
		}
	};

	template < typename row_t >
	shown_rows_t< row_t > shown_rows( const char* model, const char* name ) {
		const ui_command_t* const list = find_bound( model, name );
		return list ? shown_rows_t< row_t >{ static_cast< const row_t* >( list->m_pointer ), list->m_row_count }
		            : shown_rows_t< row_t >{ };
	}
}
