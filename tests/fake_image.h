#pragma once

#include "image.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace p2sr::tests {

	// a minimal mapped PE image: headers, one section, SizeOfImage bytes.
	inline std::vector< std::uint8_t > make_pe_image( std::size_t size, std::size_t section_size = 0x80,
	                                                  std::uint32_t access = image::pe_section_execute ) {
		std::vector< std::uint8_t > image( size );
		auto*                       dos = reinterpret_cast< image::pe_dos_header_t* >( image.data( ) );
		dos->m_magic                    = image::pe_dos_magic;
		dos->m_nt_headers               = sizeof( image::pe_dos_header_t );

		auto* nt                          = reinterpret_cast< image::pe_nt_headers_t* >( image.data( ) + dos->m_nt_headers );
		nt->m_signature                   = image::pe_nt_signature;
		nt->m_file.m_section_count        = 1;
		nt->m_file.m_optional_header_size = sizeof( image::pe_optional_header_t );
		nt->m_optional.m_magic            = image::pe_optional_magic32;
		nt->m_optional.m_image_size       = static_cast< std::uint32_t >( image.size( ) );

		image::pe_section_header_t section{ };
		std::memcpy( section.m_name, ".text\0\0\0", 8 );
		section.m_virtual_address = 0x100;
		section.m_virtual_size    = static_cast< std::uint32_t >( section_size );
		section.m_characteristics = image::pe_section_read | access;
		std::memcpy( image.data( ) + dos->m_nt_headers + sizeof( image::pe_nt_headers_t ), &section,
		             sizeof( section ) );

		return image;
	}

}
