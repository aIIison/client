#include "setting_stamps.h"

#include "client.h"
#include "folders.h"
#include "hud/crosshair.h"
#include "text.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// the crosshair's and the portal indicator's options, which the console doesn't have, and their pictures.
namespace p2sr::demos {
	namespace {
		// "<choice>.png", the extension in any case.
		bool picture_of( const std::string& name, const std::string& choice ) {
			if( name.size( ) != choice.size( ) + 4 || name.compare( 0, choice.size( ), choice ) != 0 )
				return false;

			return equal_without_case( name.c_str( ) + choice.size( ), ".png" );
		}

		// the crosshair's picture. a missing one is listed by its name all the same.
		void add_picture( const std::filesystem::path& folder, const std::string& choice,
		                  std::vector< setting_file_t >& files ) {
			if( choice.empty( ) )
				return;

			// look for it in the folder.
			std::error_code                     error;
			std::filesystem::directory_iterator entry{ folder, error };

			for( std::filesystem::directory_iterator end; !error && entry != end; entry.increment( error ) ) {
				const std::string name = path_text( entry->path( ).filename( ) );

				if( !picture_of( name, choice ) )
					continue;

				files.push_back( { name, entry->path( ).u8string( ) } );
				return;
			}

			// it isn't there.
			const std::string name = choice + ".png";
			files.push_back( { name, ( folder / std::filesystem::u8path( name ) ).u8string( ) } );
		}

		// the portal indicator's picture set: a folder of one picture for each side and state.
		void add_picture_set( const std::filesystem::path& folder, const std::string& choice,
		                      std::vector< setting_file_t >& files ) {
			if( choice.empty( ) )
				return;

			const std::filesystem::path set = folder / std::filesystem::u8path( choice );

			for( const auto& side : crosshair::set_files ) {
				for( const char* file : side )
					files.push_back( { choice + "/" + file, ( set / file ).u8string( ) } );
			}
		}

		// the pictures a style setting chooses; any other setting has none.
		void setting_files( void* context, const char* setting, std::vector< setting_file_t >& files ) {
			Client&                     client = *static_cast< Client* >( context );
			const std::filesystem::path folder =
			    std::filesystem::u8path( client.user_data( ) ) / crosshair::pictures_folder;

			if( std::strcmp( setting, crosshair::style_setting ) == 0 )
				add_picture( folder, crosshair::chosen_picture( client.config( ) ), files );

			if( std::strcmp( setting, crosshair::quickhud_style_setting ) == 0 )
				add_picture_set( folder, crosshair::chosen_set( client.config( ) ), files );
		}
	}

	recorded_settings_t crosshair_settings( Client& client ) {
		// where the values and the pictures come from.
		recorded_settings_t settings{ };
		settings.m_context = &client;
		settings.m_config  = &client.config( );
		settings.m_files   = &setting_files;

		// in the order a demo records them.
		settings.m_names = {
		    // the crosshair.
		    crosshair::style_setting,
		    crosshair::size_setting,
		    crosshair::gap_setting,
		    crosshair::thickness_setting,
		    crosshair::outline_setting,
		    crosshair::resolution_setting,
		    crosshair::scaling_setting,
		    crosshair::colour_setting,
		    // the portal indicator.
		    crosshair::quickhud_style_setting,
		    crosshair::blue_setting,
		    crosshair::orange_setting,
		};

		return settings;
	}
}
