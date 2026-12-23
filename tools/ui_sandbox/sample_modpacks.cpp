#include "sample_modpacks.h"

#include "callback.h"
#include "blake3.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace p2sr::sandbox {
	namespace {
		// the system's temp folder, or the current one without it.
		std::filesystem::path temp_folder( ) {
			std::error_code             error;
			const std::filesystem::path temp = std::filesystem::temp_directory_path( error );

			return error ? "." : temp;
		}

		// the sample's user data folder, in the system's temp folder so a
		// sandbox run never leaves files in the folder it was started from.
		const std::string& user_data( ) {
			static const std::string folder = ( temp_folder( ) / "p2sr-sandbox" / "user data" ).u8string( );

			return folder;
		}

		bool write_file( const char* path, const char* text ) {
			const std::filesystem::path file = std::filesystem::u8path( user_data( ) ) / "modpacks" /
			                                   std::filesystem::u8path( path );
			std::error_code error;
			std::filesystem::create_directories( file.parent_path( ), error );
			std::ofstream out( file, std::ios::binary );
			out << text;

			return static_cast< bool >( out );
		}
	}

	SampleModpacks::SampleModpacks( Ui& ui, Config& config, settings::SettingsScreen& settings )
	    : m_ui( ui ), m_config( config ), m_settings( settings ) {
	}

	bool SampleModpacks::start( ) {
		if( !write_sample_modpacks( ) )
			return false;

		approve_portal_gun( );

		// the order Modpacks reads at install: three on, the last one off.
		const setting_id_t order = m_config.add( { modpacks::Modpacks::order_setting, "client", "Modpacks", "Modpacks",
		                                           "The modpacks in their order, first wins, and which are on.",
		                                           setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		m_config.set_text( order, "HD portal gun:1,Clean HUD:1,Old textures:1,Quiet buttons:0" );

		return install_modpacks( ) && install_page( );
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
		};

		// write each, stopping at the first that fails.
		for( const auto& [ path, contents ] : files ) {
			if( !write_file( path, contents ) )
				return false;
		}

		return true;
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

		m_approved[ 0 ] = { "HD portal gun", m_approved_files, 3 };
	}

	bool SampleModpacks::install_modpacks( ) {
		// over the sample's folder, only approved packs on.
		modpacks::modpacks_sources_t sources{ };
		sources.m_config          = &m_config;
		sources.m_events          = &m_events;
		sources.m_user_data       = user_data( ).c_str( );
		sources.m_mounts          = member_callback< &SampleModpacks::mounts >;
		sources.m_context         = this;
		sources.m_changed         = member_callback< &SampleModpacks::m_page, &modpacks::ModpacksPage::refresh >;
		sources.m_changed_context = this;
		sources.m_approved_list   = m_approved;

		// then switched on.
		if( !m_modpacks.install( sources ) )
			return false;

		m_modpacks.set_approved_only( true );
		m_modpacks.set_enabled( true );

		return true;
	}

	// their page in Settings, shown.
	bool SampleModpacks::install_page( ) {
		modpacks::page_sources_t page{ };
		page.m_ui         = &m_ui;
		page.m_settings   = &m_settings;
		page.m_modpacks   = &m_modpacks;
		page.m_off_reason = []( void* ) -> const char* { return nullptr; };

		return m_page.install( page ) && m_settings.show( static_cast< std::int32_t >( m_settings.page_count( ) ) - 1 );
	}

	AssetMounts* SampleModpacks::mounts( ) {
		return &m_mounts;
	}

	void SampleModpacks::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
	}
}
