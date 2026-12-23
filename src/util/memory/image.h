#pragma once

#include "address.h"
#include "os.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

// reading a mapped 32-bit PE or ELF image. the structs are laid out as the formats fix them; our own definitions
// keep memory/ free of <Windows.h> and <elf.h>, so both formats parse on both OSes.
namespace p2sr::image {

	// -- the PE format --

	struct pe_dos_header_t {
		std::uint16_t m_magic;
		std::uint8_t  m_unused[ 58 ];
		std::int32_t  m_nt_headers;  // e_lfanew
	};

	struct pe_file_header_t {
		std::uint16_t m_machine;
		std::uint16_t m_section_count;
		std::uint32_t m_time_stamp;
		std::uint32_t m_symbol_table;
		std::uint32_t m_symbol_count;
		std::uint16_t m_optional_header_size;
		std::uint16_t m_characteristics;
	};

	// only the start of IMAGE_OPTIONAL_HEADER32, up to SizeOfImage.
	struct pe_optional_header_t {
		std::uint16_t m_magic;
		std::uint8_t  m_unused[ 54 ];
		std::uint32_t m_image_size;
	};

	struct pe_nt_headers_t {
		std::uint32_t        m_signature;
		pe_file_header_t     m_file;
		pe_optional_header_t m_optional;
	};

	struct pe_section_header_t {
		char          m_name[ 8 ];
		std::uint32_t m_virtual_size;
		std::uint32_t m_virtual_address;
		std::uint32_t m_raw_size;
		std::uint32_t m_raw_address;
		std::uint32_t m_relocations;
		std::uint32_t m_line_numbers;
		std::uint16_t m_relocation_count;
		std::uint16_t m_line_number_count;
		std::uint32_t m_characteristics;
	};

	// one library's entry in the import directory (IMAGE_IMPORT_DESCRIPTOR).
	struct pe_import_descriptor_t {
		std::uint32_t m_names;  // OriginalFirstThunk: the names, by RVA
		std::uint32_t m_time_stamp;
		std::uint32_t m_forwarder_chain;
		std::uint32_t m_library;  // the library's name, by RVA
		std::uint32_t m_slots;    // FirstThunk: the addresses the loader bound
	};

	// -- the ELF format --

	struct elf_header_t {
		std::uint8_t  m_ident[ 16 ];
		std::uint16_t m_type;
		std::uint16_t m_machine;
		std::uint32_t m_version;
		std::uint32_t m_entry;
		std::uint32_t m_program_headers;  // e_phoff
		std::uint32_t m_section_headers;  // e_shoff
		std::uint32_t m_flags;
		std::uint16_t m_header_size;
		std::uint16_t m_program_header_size;
		std::uint16_t m_program_header_count;
		std::uint16_t m_section_header_size;
		std::uint16_t m_section_header_count;
		std::uint16_t m_section_names;
	};

	struct elf_program_header_t {
		std::uint32_t m_type;
		std::uint32_t m_offset;
		std::uint32_t m_virtual_address;
		std::uint32_t m_physical_address;
		std::uint32_t m_file_size;
		std::uint32_t m_memory_size;
		std::uint32_t m_flags;
		std::uint32_t m_align;
	};

	static_assert( sizeof( pe_dos_header_t ) == 64, "IMAGE_DOS_HEADER is 64 bytes" );
	static_assert( sizeof( pe_file_header_t ) == 20, "IMAGE_FILE_HEADER is 20 bytes" );
	static_assert( sizeof( pe_optional_header_t ) == 60, "SizeOfImage sits at offset 56" );
	static_assert( sizeof( pe_section_header_t ) == 40, "IMAGE_SECTION_HEADER is 40 bytes" );
	static_assert( sizeof( pe_import_descriptor_t ) == 20, "IMAGE_IMPORT_DESCRIPTOR is 20 bytes" );
	static_assert( sizeof( elf_header_t ) == 52, "Elf32_Ehdr is 52 bytes" );
	static_assert( sizeof( elf_program_header_t ) == 32, "Elf32_Phdr is 32 bytes" );

	inline constexpr std::uint16_t pe_dos_magic{ 0x5a4d };            // "MZ"
	inline constexpr std::uint32_t pe_nt_signature{ 0x00004550 };     // "PE\0\0"
	inline constexpr std::uint16_t pe_optional_magic32{ 0x10b };      // PE32
	inline constexpr std::uint32_t pe_section_execute{ 0x20000000 };  // IMAGE_SCN_MEM_EXECUTE
	inline constexpr std::uint32_t pe_section_read{ 0x40000000 };     // IMAGE_SCN_MEM_READ
	inline constexpr std::uint32_t pe_section_write{ 0x80000000 };    // IMAGE_SCN_MEM_WRITE
	inline constexpr std::uint32_t pe_import_ordinal{ 0x80000000 };   // IMAGE_ORDINAL_FLAG32

	// where DataDirectory[ IMAGE_DIRECTORY_ENTRY_IMPORT ] is in the optional header.
	inline constexpr std::uint32_t pe_import_directory{ 104 };

	inline constexpr std::uint8_t  elf_magic[ 4 ]{ 0x7f, 'E', 'L', 'F' };
	inline constexpr std::uint8_t  elf_class32{ 1 };  // ELFCLASS32
	inline constexpr std::uint32_t elf_load{ 1 };     // PT_LOAD
	inline constexpr std::uint32_t elf_execute{ 1 };  // PF_X
	inline constexpr std::uint32_t elf_write{ 2 };    // PF_W
	inline constexpr std::uint32_t elf_read{ 4 };     // PF_R

	// the loader maps ELF segments in whole i386 pages.
	inline constexpr std::uint32_t elf_page_size{ 0x1000 };

	// -- what the client reads from either --

	enum class format_t : std::uint8_t {
		none,
		pe,
		elf,
	};

	// one mapped part of an image: a PE section, or an ELF PT_LOAD segment (the loader doesn't map ELF section
	// headers, so segments are what a running ELF image has).
	struct section_t {
		char             m_name[ 9 ]{ };  // the PE section name; empty for an ELF segment
		Address          m_base{ };
		std::size_t      m_size{ };
		os::protection_t m_protection{ };  // from the image's own flags, not the current pages
	};

	// a PE image has a handful of sections and an ELF image two to five loaded segments; an image with more is
	// rejected rather than cut short.
	inline constexpr std::size_t max_sections{ 32 };

	struct sections_t {
		std::array< section_t, max_sections > m_sections{ };
		std::size_t                           m_count{ };
	};

	inline os::protection_t protection( bool read, bool write, bool execute ) noexcept {
		if( execute && write )
			return os::protection_t::read_write_execute;

		if( execute )
			return read ? os::protection_t::read_execute : os::protection_t::execute;

		if( write )
			return os::protection_t::read_write;

		return read ? os::protection_t::read : os::protection_t::none;
	}

	// the headers a PE image's first one points at.
	inline const pe_nt_headers_t* nt_headers( Address module ) noexcept {
		const auto* dos = module.as< const pe_dos_header_t* >( );
		return module.add( dos->m_nt_headers ).as< const pe_nt_headers_t* >( );
	}

	// tell the two formats apart by their magic bytes.
	inline format_t format( Address module ) noexcept {
		if( !module )
			return format_t::none;

		const auto* dos = module.as< const pe_dos_header_t* >( );
		if( dos->m_magic == pe_dos_magic ) {
			const auto* nt    = nt_headers( module );
			const bool  valid = nt->m_signature == pe_nt_signature && nt->m_optional.m_magic == pe_optional_magic32;

			return valid ? format_t::pe : format_t::none;
		}

		const auto* elf = module.as< const elf_header_t* >( );
		if( std::memcmp( elf->m_ident, elf_magic, sizeof( elf_magic ) ) == 0 && elf->m_ident[ 4 ] == elf_class32 &&
		    elf->m_program_header_size == sizeof( elf_program_header_t ) )
			return format_t::elf;

		return format_t::none;
	}

	// the ELF header lives at the start of the lowest PT_LOAD page, so that page's virtual address (first) is
	// where module is mapped; end is the virtual address past the highest segment.
	inline bool elf_span( Address module, std::uint32_t& first, std::uint32_t& end ) noexcept {
		const auto*   elf     = module.as< const elf_header_t* >( );
		const auto*   headers = module.add( elf->m_program_headers ).as< const elf_program_header_t* >( );
		std::uint32_t lowest{ 0xffffffff };
		std::uint32_t highest{ };

		// the lowest and highest address any loaded segment covers.
		for( std::uint16_t index = 0; index < elf->m_program_header_count; ++index ) {
			const elf_program_header_t& header = headers[ index ];
			if( header.m_type != elf_load )
				continue;

			if( header.m_virtual_address < lowest )
				lowest = header.m_virtual_address;

			if( header.m_virtual_address + header.m_memory_size > highest )
				highest = header.m_virtual_address + header.m_memory_size;
		}

		if( highest <= lowest )
			return false;

		first = lowest & ~( elf_page_size - 1 );
		end   = highest;

		return true;
	}

	// the mapped size: SizeOfImage for PE, the first PT_LOAD page to the end of the last segment for ELF. 0 when
	// module is neither.
	inline std::size_t size( Address module ) noexcept {
		switch( format( module ) ) {
		case format_t::pe:
			return nt_headers( module )->m_optional.m_image_size;
		case format_t::elf: {
			std::uint32_t first{ };
			std::uint32_t end{ };

			return elf_span( module, first, end ) ? end - first : 0;
		}
		case format_t::none:
			break;
		}

		return 0;
	}

	// a PE image's sections.
	inline bool pe_sections( Address module, sections_t& out ) noexcept {
		const auto* nt = nt_headers( module );
		if( nt->m_file.m_section_count > max_sections )
			return false;

		// the section headers come after the optional header.
		const std::size_t offset  = offsetof( pe_nt_headers_t, m_optional ) + nt->m_file.m_optional_header_size;
		const auto*       headers = Address{ nt }.add( offset ).as< const pe_section_header_t* >( );

		for( std::uint16_t index = 0; index < nt->m_file.m_section_count; ++index ) {
			const pe_section_header_t& header  = headers[ index ];
			section_t&                 section = out.m_sections[ out.m_count++ ];

			std::memcpy( section.m_name, header.m_name, sizeof( header.m_name ) );
			section.m_base = module.add( header.m_virtual_address );
			section.m_size = header.m_virtual_size ? header.m_virtual_size : header.m_raw_size;

			const bool read      = ( header.m_characteristics & pe_section_read ) != 0;
			const bool write     = ( header.m_characteristics & pe_section_write ) != 0;
			const bool execute   = ( header.m_characteristics & pe_section_execute ) != 0;
			section.m_protection = protection( read, write, execute );
		}

		return true;
	}

	// an ELF image's loaded segments.
	inline bool elf_sections( Address module, sections_t& out ) noexcept {
		std::uint32_t first{ };
		std::uint32_t end{ };
		if( !elf_span( module, first, end ) )
			return false;

		const auto* elf     = module.as< const elf_header_t* >( );
		const auto* headers = module.add( elf->m_program_headers ).as< const elf_program_header_t* >( );

		for( std::uint16_t index = 0; index < elf->m_program_header_count; ++index ) {
			const elf_program_header_t& header = headers[ index ];
			if( header.m_type != elf_load )
				continue;

			if( out.m_count == max_sections )
				return false;

			section_t& section = out.m_sections[ out.m_count++ ];
			section.m_base     = module.add( header.m_virtual_address - first );
			section.m_size     = header.m_memory_size;

			const bool read      = ( header.m_flags & elf_read ) != 0;
			const bool write     = ( header.m_flags & elf_write ) != 0;
			const bool execute   = ( header.m_flags & elf_execute ) != 0;
			section.m_protection = protection( read, write, execute );
		}

		return true;
	}

	// list the mapped parts of an image. false when module is no image or has more than max_sections of them.
	inline bool sections( Address module, sections_t& out ) noexcept {
		out = { };

		switch( format( module ) ) {
		case format_t::pe:
			return pe_sections( module, out );
		case format_t::elf:
			return elf_sections( module, out );
		case format_t::none:
			break;
		}

		return false;
	}

	// the import address table slot through which a mapped PE image calls function, imported by name from any
	// library: what the loader bound there is what the image calls. null when it imports no such name, or module
	// is no PE image.
	inline void** pe_import( Address module, const char* function ) noexcept {
		if( format( module ) != format_t::pe || !function )
			return nullptr;

		// is there an import directory?
		const auto* nt = nt_headers( module );
		if( nt->m_file.m_optional_header_size < pe_import_directory + 2 * sizeof( std::uint32_t ) )
			return nullptr;

		const Address       optional  = Address{ &nt->m_optional };
		const std::uint32_t directory = *optional.add( pe_import_directory ).as< const std::uint32_t* >( );
		if( !directory )
			return nullptr;

		// every library, up to the empty entry that ends the list.
		const auto* library = module.add( directory ).as< const pe_import_descriptor_t* >( );

		for( ; library->m_library; ++library ) {
			if( !library->m_names || !library->m_slots )
				continue;

			// every name it's asked for; the slots are in the same order.
			const auto* names = module.add( library->m_names ).as< const std::uint32_t* >( );

			for( std::size_t index = 0; names[ index ]; ++index ) {
				if( names[ index ] & pe_import_ordinal )
					continue;

				// the name is past a two-byte hint.
				const auto* name = module.add( names[ index ] + 2 ).as< const char* >( );
				if( std::strcmp( name, function ) == 0 )
					return module.add( library->m_slots + index * sizeof( std::uint32_t ) ).as< void** >( );
			}
		}

		return nullptr;
	}
}
