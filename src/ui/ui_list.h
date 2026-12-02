#pragma once

#include "ui.h"
#include <RmlUi/Core/DataVariable.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// a bound list as RmlUi sees it: an array of row structs whose fields are
// read straight from the producer's rows. read-only: edits come back
// through events, so Set is never supported.
namespace p2sr {
	class UiFieldDefinition final : public Rml::VariableDefinition {
	public:
		UiFieldDefinition( ui_value_t type, std::size_t capacity );

		bool Get( void* pointer, Rml::Variant& variant ) override;

	private:
		ui_value_t  m_type;
		std::size_t m_capacity;
	};

	class UiRowDefinition final : public Rml::VariableDefinition {
	public:
		struct member_t {
			std::string                          m_name;
			std::size_t                          m_offset;
			std::unique_ptr< UiFieldDefinition > m_definition;
		};

		UiRowDefinition( );

		Rml::DataVariable Child( void* pointer, const Rml::DataAddressEntry& address ) override;
		Rml::StringList   ReflectMemberNames( ) override;

		std::vector< member_t > m_members;
	};

	// the DataVariable's pointer is the list itself; rows are found from it.
	//
	// when the list gets shorter, RmlUi may read a row the producer just
	// dropped: data-for removes the elements of those rows, but the views on
	// those elements themselves (data-attr, data-class on the repeated
	// element) sort level with it and can update first. those reads get a
	// blank row, never one past the producer's end; only an index past
	// every row RmlUi has been told about is out of range.
	class UiListDefinition final : public Rml::VariableDefinition {
	public:
		UiListDefinition( const void* rows, std::size_t row_size, const std::size_t* row_count );

		int               Size( void* ) override;
		Rml::DataVariable Child( void*, const Rml::DataAddressEntry& address ) override;

		UiRowDefinition m_row;

	private:
		const std::uint8_t*         m_rows;
		std::size_t                 m_row_size;
		const std::size_t*          m_row_count;
		std::size_t                 m_shown_count{ };
		std::vector< std::uint8_t > m_blank_row;
	};
}
