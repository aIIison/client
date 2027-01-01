#include "setting_stamps.h"

#include "client.h"
#include "hud/crosshair.h"

#include <vector>

// the crosshair's and the portal indicator's options, which the console doesn't have, and their pictures.
namespace p2sr::demos {
	namespace {
		// the pictures the crosshair loaded for a style setting; any other setting has none.
		void setting_files( void* context, const char* setting, std::vector< setting_file_t >& files ) {
			std::vector< crosshair::picture_file_t > loaded;
			static_cast< Client* >( context )->get< crosshair::Crosshair >( ).picture_files( setting, loaded );

			for( const crosshair::picture_file_t& file : loaded )
				files.push_back( { file.m_name, file.m_digest } );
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
