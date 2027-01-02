#include "sample_modpacks.h"

#include "../../tests/private_member.h"
#include "blake3.h"
#include "components.h"
#include "files.h"

#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr::tests {
	namespace {
		// what the next scan gets, for a list of approved modpacks of the sample's own.
		modpacks::scan_job_t modpacks::Modpacks::* g_job{ };
	}

	template struct private_member_t< g_job, &modpacks::Modpacks::m_job >;
}

namespace p2sr::sandbox {
	SampleModpacks::SampleModpacks( Client& client, tests::FakeGame& game )
	    : m_client( client ), m_game( game ), m_modpacks( client.get< modpacks::Modpacks >( ) ),
	      m_page( client.get< modpacks::ModpacksPage >( ) ) {
	}

	// before the list a scan may still read goes.
	SampleModpacks::~SampleModpacks( ) {
		m_client.components( ).remove( m_modpacks.stage( ) );
	}

	bool SampleModpacks::start( ) {
		if( !write_sample_modpacks( ) )
			return false;

		approve_portal_gun( );

		// the order Modpacks reads at install: three on, the last one off.
		Config&            config = m_client.config( );
		const setting_id_t order  = config.add( { modpacks::Modpacks::order_setting, "client", "Modpacks", "Modpacks",
		                                          "The modpacks in their order, first wins, and which are on.",
		                                          setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		config.set_text( order, "HD portal gun:1,Clean HUD:1,Old textures:1,Quiet buttons:0" );

		// on, and in Run mode, as the client starts. the page needs Settings, which is the sandbox's to put in.
		m_game.m_asset_mounts = &m_mounts;
		m_client.components( ).install( m_modpacks );
		m_client.apply_enabled_state( );
		m_page.install( );

		return m_modpacks.works( ) && m_page.problem( ).empty( );
	}

	bool SampleModpacks::write_sample_modpacks( ) {
		const std::pair< const char*, const char* > files[]{
		    { "HD portal gun/materials/models/weapons/v_portalgun.vmt", "\"VertexLitGeneric\" {}" },
		    { "HD portal gun/materials/models/weapons/v_portalgun.vtf", "texture" },
		    { "HD portal gun/models/weapons/v_portalgun.mdl", "model" },
		    { "Clean HUD/materials/vgui/hud/crosshair.vtf", "texture" },
		    { "Old textures/materials/metal/wall.vmt", "\"LightmappedGeneric\" {}" },
		    { "Old textures/models/props/box.phy", "collision" },
		    { "Quiet buttons/sound/buttons/button3.wav", "sound" },

		    // left out for its name: the line under the list.
		    { "HD Textures (v2)/materials/metal/floor.vtf", "texture" },
		};

		// write each, stopping at the first that fails.
		for( const auto& [ path, contents ] : files ) {
			if( !write_sample( path, contents ) )
				return false;
		}

		return true;
	}

	bool SampleModpacks::write_sample( const char* path, const char* text ) {
		const std::filesystem::path file = std::filesystem::u8path( m_client.user_data( ) ) / "modpacks" /
		                                   std::filesystem::u8path( path );
		std::error_code error;
		std::filesystem::create_directories( file.parent_path( ), error );

		return write_file( file.u8string( ), text );
	}

	// HD portal gun is approved for Run mode, as written above.
	void SampleModpacks::approve_portal_gun( ) {
		// the files of HD portal gun, and their hashes as the approved list has them.
		const char* const approved_files[ 3 ][ 2 ]{
		    { "materials/models/weapons/v_portalgun.vmt", "\"VertexLitGeneric\" {}" },
		    { "materials/models/weapons/v_portalgun.vtf", "texture" },
		    { "models/weapons/v_portalgun.mdl", "model" } };

		for( std::size_t index = 0; index < 3; ++index ) {
			// hashed from the same content.
			const char* content = approved_files[ index ][ 1 ];
			Blake3      hash;
			hash.update( content, std::char_traits< char >::length( content ) );
			m_hashes[ index ]         = blake3_hex( hash.finish( ) );
			m_approved_files[ index ] = { approved_files[ index ][ 0 ], m_hashes[ index ].c_str( ) };
		}

		m_approved[ 0 ]                              = { "HD portal gun", m_approved_files, 3 };
		( m_modpacks.*tests::g_job ).m_approved_list = m_approved;
	}

	void SampleModpacks::frame( ) {
		m_client.events( ).dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_game.m_state } );
	}
}
