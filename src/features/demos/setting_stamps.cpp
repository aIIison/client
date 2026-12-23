#include "setting_stamps.h"

#include <algorithm>
#include <cstdio>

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
		struct hashed_file_t {
			std::string     m_name;
			blake3_digest_t m_digest;  // zeros: unreadable
		};

		hashed_file_t hashed( const setting_file_t& file ) {
			blake3_digest_t digest{ };

			if( !file_blake3( file.m_path, digest ) )
				digest = { };

			return { file.m_name, digest };
		}

		// the setting recorded covers, or null; with its files hashed.
		const setting_info_t* covered( const recorded_settings_t& recorded, setting_id_t setting,
		                               std::vector< hashed_file_t >& files ) {
			const setting_info_t* info = recorded.m_config ? recorded.m_config->info( setting ) : nullptr;

			if( !info )
				return nullptr;

			// is it one of the names?
			const std::vector< std::string >& names = recorded.m_names;

			if( std::find( names.begin( ), names.end( ), info->m_name ) == names.end( ) )
				return nullptr;

			// what does it draw?
			std::vector< setting_file_t > drawn;

			if( recorded.m_files )
				recorded.m_files( recorded.m_context, info->m_name, drawn );

			for( const setting_file_t& file : drawn )
				files.push_back( hashed( file ) );

			return info;
		}

		// the recorded settings the Config has.
		std::vector< setting_id_t > recorded_ids( const recorded_settings_t& recorded ) {
			std::vector< setting_id_t > ids;

			if( !recorded.m_config )
				return ids;

			for( const std::string& name : recorded.m_names ) {
				const setting_id_t setting = recorded.m_config->find( name.c_str( ) );

				if( setting != invalid_setting )
					ids.push_back( setting );
			}

			return ids;
		}
	}

	// -- as messages --

	bool setting_messages( const recorded_settings_t& recorded, setting_id_t setting,
	                       std::vector< stamp::MessageWriter >& out ) {
		std::vector< hashed_file_t > files;
		const setting_info_t*        info = covered( recorded, setting, files );

		if( !info )
			return false;

		// its value, then its pictures.
		const std::string value = setting_text( *recorded.m_config, setting );
		out.push_back( stamp::setting( info->m_name, value.c_str( ) ) );

		for( const hashed_file_t& file : files )
			out.push_back( stamp::picture( info->m_name, file.m_name.c_str( ), file.m_digest ) );

		return true;
	}

	void all_setting_messages( const recorded_settings_t& recorded, std::vector< stamp::MessageWriter >& out ) {
		for( const setting_id_t setting : recorded_ids( recorded ) )
			setting_messages( recorded, setting, out );
	}

	// -- as lines --

	namespace {
		void print_setting( const recorded_settings_t& recorded, setting_id_t setting, print_fn_t print,
		                    void* context ) {
			std::vector< hashed_file_t > files;
			const setting_info_t*        info = covered( recorded, setting, files );

			if( !info )
				return;

			const std::string name  = info->m_name;
			const std::string value = name + " = " + setting_text( *recorded.m_config, setting );
			print( context, value.c_str( ) );

			for( const hashed_file_t& file : files ) {
				const bool        read    = file.m_digest != blake3_digest_t{ };
				const std::string hash    = read ? blake3_hex( file.m_digest ) : "unreadable";
				const std::string picture = "picture " + name + " = " + file.m_name + " " + hash;

				print( context, picture.c_str( ) );
			}
		}
	}

	void print_settings( const recorded_settings_t& recorded, print_fn_t print, void* context ) {
		if( !print )
			return;

		for( const setting_id_t setting : recorded_ids( recorded ) )
			print_setting( recorded, setting, print, context );
	}
}
