#include "setting_stamps.h"

#include "blake3.h"
#include "client.h"
#include "hud/crosshair.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

// writes the client's own settings into a demo, with the pictures they draw.
namespace p2sr::demos {
	std::string setting_text( const Config& config, setting_id_t setting ) {
		const setting_info_t* info = config.info( setting );

		if( !info )
			return { };

		char number[ 32 ]{ };

		switch( info->m_type ) {
		case setting_type_t::toggle:
			return config.toggle( setting ) ? "1" : "0";

		case setting_type_t::integer:
			return std::to_string( config.integer( setting ) );

		case setting_type_t::key:
			return std::to_string( config.key( setting ) );

		case setting_type_t::decimal:
			std::snprintf( number, sizeof( number ), "%.6g", static_cast< double >( config.decimal( setting ) ) );
			return number;

		case setting_type_t::text:
		case setting_type_t::choice:
			return config.text( setting );
		}

		return { };
	}

	// -- what is recorded --

	namespace {
		// in the order a demo has them.
		constexpr const char* recorded_names[]{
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

		// those of them the client has.
		std::vector< setting_id_t > recorded_ids( const Config& config ) {
			std::vector< setting_id_t > ids;

			for( const char* const name : recorded_names ) {
				const setting_id_t setting = config.find( name );

				if( setting != invalid_setting )
					ids.push_back( setting );
			}

			return ids;
		}

		// the pictures the crosshair loaded for it.
		std::vector< crosshair::picture_file_t > files_of( const crosshair::Crosshair& crosshair, const char* setting ) {
			std::vector< crosshair::picture_file_t > files;
			crosshair.picture_files( setting, files );

			return files;
		}
	}

	bool setting_recorded( const Config& config, setting_id_t setting ) {
		const setting_info_t* info = config.info( setting );

		return info && std::any_of( std::begin( recorded_names ), std::end( recorded_names ), [ info ]( const char* name ) {
			       return std::strcmp( name, info->m_name ) == 0;
		       } );
	}

	// -- as messages --

	stamp::MessageWriter setting_message( const Config& config, setting_id_t setting ) {
		return stamp::setting( config.info( setting )->m_name, setting_text( config, setting ).c_str( ) );
	}

	std::vector< stamp::MessageWriter > picture_messages( const crosshair::Crosshair& crosshair, const char* setting ) {
		std::vector< stamp::MessageWriter > messages;

		for( const crosshair::picture_file_t& file : files_of( crosshair, setting ) )
			messages.push_back( stamp::picture( setting, file.m_name.c_str( ), file.m_digest ) );

		return messages;
	}

	std::vector< stamp::MessageWriter > all_setting_messages( Client& client ) {
		const Config&                       config = client.config( );
		std::vector< stamp::MessageWriter > messages;

		for( const setting_id_t setting : recorded_ids( config ) ) {
			messages.push_back( setting_message( config, setting ) );

			const char* const name = config.info( setting )->m_name;
			for( const stamp::MessageWriter& picture : picture_messages( client.get< crosshair::Crosshair >( ), name ) )
				messages.push_back( picture );
		}

		return messages;
	}

	// -- as lines --

	void print_settings( Client& client, print_fn_t print, void* context ) {
		const Config& config = client.config( );

		for( const setting_id_t setting : recorded_ids( config ) ) {
			const std::string name  = config.info( setting )->m_name;
			const std::string value = name + " = " + setting_text( config, setting );
			print( context, value.c_str( ) );

			for( const crosshair::picture_file_t& file : files_of( client.get< crosshair::Crosshair >( ), name.c_str( ) ) ) {
				const bool        read    = file.m_digest != blake3_digest_t{ };
				const std::string hash    = read ? blake3_hex( file.m_digest ) : "unreadable";
				const std::string picture = "picture " + name + " = " + file.m_name + " " + hash;

				print( context, picture.c_str( ) );
			}
		}
	}
}
