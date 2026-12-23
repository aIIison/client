#include "sample_modpacks.h"

#include "blake3.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace p2sr::sandbox {
	namespace {
		// the sample's user data folder, in the system's temp folder so a
		// sandbox run never leaves files in the folder it was started from.
		const std::string& user_data( ) {
			static const std::string folder = [] {
				std::error_code       error;
				std::filesystem::path temp = std::filesystem::temp_directory_path( error );

				if( error )
					temp = ".";

				return ( temp / "p2sr-sandbox" / "user data" ).u8string( );
			}( );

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
		const bool written = write_file( "HD portal gun/materials/models/weapons/v_portalgun.vmt",
		                                 "\"VertexLitGeneric\" {}" ) &&
		                     write_file( "HD portal gun/materials/models/weapons/v_portalgun.vtf", "texture" ) &&
		                     write_file( "HD portal gun/models/weapons/v_portalgun.mdl", "model" ) &&
		                     write_file( "Clean HUD/materials/vgui/hud/crosshair.vtf", "texture" ) &&
		                     write_file( "Old textures/materials/metal/wall.vmt", "\"LightmappedGeneric\" {}" ) &&
		                     write_file( "Old textures/models/props/box.phy", "collision" ) &&
		                     write_file( "Quiet buttons/sound/buttons/button3.wav", "sound" );
		if( !written )
			return false;

		// HD portal gun is approved for Run mode, as written above (#1013).
		const char* const approved_files[ 3 ][ 2 ]{
		    { "materials/models/weapons/v_portalgun.vmt", "\"VertexLitGeneric\" {}" },
		    { "materials/models/weapons/v_portalgun.vtf", "texture" },
		    { "models/weapons/v_portalgun.mdl", "model" } };

		for( std::size_t index = 0; index < 3; ++index ) {
			Blake3 hash;
			hash.update( approved_files[ index ][ 1 ],
			             std::char_traits< char >::length( approved_files[ index ][ 1 ] ) );
			m_hashes[ index ]         = blake3_hex( hash.finish( ) );
			m_approved_files[ index ] = { approved_files[ index ][ 0 ], m_hashes[ index ].c_str( ) };
		}

		m_approved[ 0 ] = { "HD portal gun", m_approved_files, 3 };

		// the order Modpacks reads at install: three on, the last one off.
		const setting_id_t order = m_config.add( { modpacks::Modpacks::order_setting, "client", "Modpacks", "Modpacks",
		                                           "The modpacks in their order, first wins, and which are on.",
		                                           setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		m_config.set_text( order, "HD portal gun:1,Clean HUD:1,Old textures:1,Quiet buttons:0" );

		modpacks::modpacks_sources_t sources{ };
		sources.m_config    = &m_config;
		sources.m_events    = &m_events;
		sources.m_user_data = user_data( ).c_str( );
		sources.m_mounts    = []( void* context ) -> AssetMounts* {
            return &static_cast< SampleModpacks* >( context )->m_mounts;
		};

		sources.m_context = this;
		sources.m_changed = []( void* context ) { static_cast< SampleModpacks* >( context )->m_page.refresh( ); };
		sources.m_changed_context = this;
		sources.m_approved_list   = m_approved;

		if( !m_modpacks.install( sources ) )
			return false;

		m_modpacks.set_approved_only( true );
		m_modpacks.set_enabled( true );

		modpacks::page_sources_t page{ };
		page.m_ui         = &m_ui;
		page.m_settings   = &m_settings;
		page.m_modpacks   = &m_modpacks;
		page.m_off_reason = []( void* ) -> const char* { return nullptr; };

		return m_page.install( page ) && m_settings.show( static_cast< std::int32_t >( m_settings.page_count( ) ) - 1 );
	}

	void SampleModpacks::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
	}
}
