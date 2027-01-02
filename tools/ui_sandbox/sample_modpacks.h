#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "assets/asset_mounts.h"
#include "client.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"

#include <string>

// the modpacks of Mods & modpacks in Settings: made-up ones in the sandbox's user data folder. nothing mounts: the
// engine's mounts are there, but without a file system.
namespace p2sr::sandbox {
	class SampleModpacks {
	public:
		~SampleModpacks( );
		SampleModpacks( Client& client, tests::FakeGame& game );
		SampleModpacks( const SampleModpacks& )            = delete;
		SampleModpacks& operator=( const SampleModpacks& ) = delete;

		// before the mods' page, which lists them. three modpacks in the load order, one not approved for runs,
		// one switched off, one approved. written once, so the page names no real path.
		bool start( );

		modpacks::ModpacksPage& page( ) noexcept {
			return m_page;
		}

		// each sandbox frame: the folders' scan comes back on a frame.
		void frame( );

	private:
		// start's steps.
		bool write_sample_modpacks( );
		bool write_sample( const char* path, const char* text );
		void approve_portal_gun( );

		Client&                 m_client;
		tests::FakeGame&        m_game;
		AssetMounts             m_mounts;
		modpacks::Modpacks&     m_modpacks;
		modpacks::ModpacksPage& m_page;

		// the approved list: HD portal gun as the sample writes it.
		std::string               m_hashes[ 3 ];
		modpacks::approved_file_t m_approved_files[ 3 ]{ };
		modpacks::approved_pack_t m_approved[ 2 ]{ };
	};
}
