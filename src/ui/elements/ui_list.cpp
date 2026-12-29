#include "ui_list.h"

#include <RmlUi/Core/Log.h>

#include <algorithm>
#include <cstring>

namespace p2sr {
	UiFieldDefinition::UiFieldDefinition( ui_value_t type, std::size_t capacity )
	    : VariableDefinition( Rml::DataVariableType::Scalar ), m_type( type ), m_capacity( capacity ) {
	}

	bool UiFieldDefinition::Get( void* pointer, Rml::Variant& variant ) {
		switch( m_type ) {
		case ui_value_t::toggle:
			variant = *static_cast< const bool* >( pointer );

			return true;
		case ui_value_t::integer:
			variant = static_cast< int >( *static_cast< const std::int32_t* >( pointer ) );

			return true;
		case ui_value_t::decimal:
			variant = *static_cast< const float* >( pointer );

			return true;
		case ui_value_t::text: {
			const char* text = static_cast< const char* >( pointer );
			variant          = Rml::String( text, strnlen( text, m_capacity ) );

			return true;
		}
		}

		return false;
	}

	UiRowDefinition::UiRowDefinition( ) : VariableDefinition( Rml::DataVariableType::Struct ) {
	}

	Rml::DataVariable UiRowDefinition::Child( void* pointer, const Rml::DataAddressEntry& address ) {
		for( member_t& member : m_members ) {
			if( member.m_name == address.name )
				return Rml::DataVariable( member.m_definition.get( ),
				                          static_cast< std::uint8_t* >( pointer ) + member.m_offset );
		}

		Rml::Log::Message( Rml::Log::LT_WARNING, "list rows have no field '%s'", address.name.c_str( ) );

		return { };
	}

	Rml::StringList UiRowDefinition::ReflectMemberNames( ) {
		Rml::StringList names;

		for( const member_t& member : m_members )
			names.push_back( member.m_name );

		return names;
	}

	UiListDefinition::UiListDefinition( const void* rows, std::size_t row_size, const std::size_t* row_count )
	    : VariableDefinition( Rml::DataVariableType::Array ), m_rows( static_cast< const std::uint8_t* >( rows ) ),
	      m_row_size( row_size ), m_row_count( row_count ), m_blank_row( row_size ) {
	}

	// each data-for over the list asks for the size before it adds or removes its elements. the count never goes
	// down: once one of them has dropped its rows, another can still have views on the same ones.
	int UiListDefinition::Size( void* ) {
		m_shown_count = std::max( m_shown_count, m_taken_count );

		return static_cast< int >( m_taken_count );
	}

	std::vector< bool > UiListDefinition::take_rows( ) {
		const std::size_t   count  = *m_row_count;
		const std::size_t   before = m_taken_count;
		std::vector< bool > changed( std::max( count, before ), true );

		m_taken_count = count;
		m_taken_rows.resize( std::max( m_taken_rows.size( ), count * m_row_size ) );

		for( std::size_t index = 0; index < count; ++index ) {
			const std::uint8_t* row   = m_rows + index * m_row_size;
			std::uint8_t*       taken = m_taken_rows.data( ) + index * m_row_size;

			if( index < before && std::memcmp( taken, row, m_row_size ) == 0 )
				changed[ index ] = false;
			else
				std::memcpy( taken, row, m_row_size );
		}

		return changed;
	}

	Rml::DataVariable UiListDefinition::Child( void*, const Rml::DataAddressEntry& address ) {
		// RmlUi's own arrays answer 'size' too ({{ rows.size }}).
		if( address.index < 0 && address.name == "size" )
			return Rml::MakeLiteralIntVariable( static_cast< int >( m_taken_count ) );

		// a row the producer has.
		const std::size_t index = static_cast< std::size_t >( address.index );
		if( address.index >= 0 && index < m_taken_count )
			return Rml::DataVariable( &m_row, m_taken_rows.data( ) + index * m_row_size );

		// one it just dropped.
		if( address.index >= 0 && index < m_shown_count )
			return Rml::DataVariable( &m_row, m_blank_row.data( ) );

		Rml::Log::Message( Rml::Log::LT_WARNING, "list row %d is out of range", address.index );

		return { };
	}
}
