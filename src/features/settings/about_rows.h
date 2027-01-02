#pragma once

#include "component.h"

#include <cstdint>

// Settings > General > About: the client's version (core/version.h, from the release tag) and whether a newer one is
// out (update_check/), the folder with the player's settings and files, and its licenses. game thread, never per frame.
namespace p2sr::settings {
	class AboutRows : public SelfAdding< AboutRows, Component > {
	public:
		static constexpr const char* client_row{ "about_client" };
		static constexpr const char* folder_row{ "about_folder" };
		static constexpr const char* licence_row{ "about_licence" };

		AboutRows( );

		void install( ) override;
		void remove( ) override;

		// the update check's line under the version, and the newer release its button opens in the browser; empty
		// for the page with all releases. copied.
		void set_update( const char* line, const char* page );

		const char* update( ) const noexcept {
			return m_update;
		}

	private:
		bool add_rows( ) const;
		bool add_buttons( );
		void open_release( std::int32_t );
		void open_folder( std::int32_t );
		void open_licence( std::int32_t );

		char m_version[ 64 ]{ };  // "P2SR Client 0.4.0"
		char m_folder[ 260 ]{ };
		char m_files[ 320 ]{ };
		char m_update[ 320 ]{ };
		char m_page[ 256 ]{ };
	};
}
