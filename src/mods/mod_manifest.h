#pragma once

#include <cstdint>
#include <string>
#include <vector>

// mod.json, as sdk/mod.schema.json describes it. Read when the client
// starts, never per frame.
namespace p2sr::mods {
	enum class mod_run_status_t : std::uint8_t {
		allowed,        // the author says it may run during runs
		practice_only,  // off in Run mode
	};

	// a screen or HUD element the manifest declares.
	struct mod_document_t {
		std::string m_id;
		std::string m_document;  // relative to the mod folder
		std::string m_title;     // screens: title; HUD elements: label
		float       m_x{ };      // HUD elements only
		float       m_y{ };
	};

	struct mod_manifest_t {
		std::string                   m_id;
		std::string                   m_name;
		std::string                   m_version;
		std::string                   m_author;
		std::string                   m_description;
		std::string                   m_license;
		std::string                   m_homepage;
		std::uint32_t                 m_api_major{ };
		std::uint32_t                 m_api_minor{ };
		bool                          m_windows{ };
		bool                          m_linux{ };
		mod_run_status_t              m_run_status{ mod_run_status_t::allowed };
		std::string                   m_native_windows;  // empty for a content mod
		std::string                   m_native_linux;
		std::vector< mod_document_t > m_screens;
		std::vector< mod_document_t > m_hud_elements;
		std::vector< std::string >    m_stylesheets;
		std::vector< std::string >    m_fonts;

		bool native( ) const noexcept {
			return !m_native_windows.empty( ) || !m_native_linux.empty( );
		}
	};

	// "windows" or "linux": the OS this build runs on (the P2SR_MOD_PLATFORM build define).
	const char* current_platform( ) noexcept;

	// read and check a manifest against the schema's rules: required keys,
	// id and version patterns, platforms, a native library for every listed
	// OS, relative paths without "..", and no unknown keys. false with a
	// message saying what is wrong.
	bool parse_manifest( const char* text, std::size_t size, mod_manifest_t& manifest, std::string& error );

	// the library for this OS, or empty for a content mod.
	const std::string& native_library( const mod_manifest_t& manifest ) noexcept;

	// whether the manifest lists this OS.
	bool supports_platform( const mod_manifest_t& manifest ) noexcept;
}
