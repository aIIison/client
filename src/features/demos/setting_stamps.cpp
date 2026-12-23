#include "setting_stamps.h"

#include <cstdio>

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

	namespace {
		struct hashed_file_t {
			std::string     m_name;
			blake3_digest_t m_digest;  // zeros: unreadable
		};

		// the setting recorded covers, or null; with its files hashed.
		const setting_info_t* covered( const recorded_settings_t& recorded, setting_id_t setting,
		                               std::vector< hashed_file_t >& files ) {
			const setting_info_t* info = recorded.m_config ? recorded.m_config->info( setting ) : nullptr;

			if( !info )
				return nullptr;

			bool listed{ };

			for( const std::string& name : recorded.m_names )
				listed = listed || name == info->m_name;

			if( !listed )
				return nullptr;

			std::vector< setting_file_t > drawn;

			if( recorded.m_files )
				recorded.m_files( recorded.m_context, info->m_name, drawn );

			for( const setting_file_t& file : drawn ) {
				blake3_digest_t digest{ };

				if( !file_blake3( file.m_path, digest ) )
					digest = { };

				files.push_back( { file.m_name, digest } );
			}

			return info;
		}

		template < typename visit_t >
		void each_setting( const recorded_settings_t& recorded, visit_t&& visit ) {
			if( !recorded.m_config )
				return;

			for( const std::string& name : recorded.m_names ) {
				const setting_id_t setting = recorded.m_config->find( name.c_str( ) );

				if( setting != invalid_setting )
					visit( setting );
			}
		}
	}

	bool setting_messages( const recorded_settings_t& recorded, setting_id_t setting,
	                       std::vector< stamp::MessageWriter >& out ) {
		std::vector< hashed_file_t > files;
		const setting_info_t*        info = covered( recorded, setting, files );

		if( !info )
			return false;

		out.push_back( stamp::setting( info->m_name, setting_text( *recorded.m_config, setting ).c_str( ) ) );

		for( const hashed_file_t& file : files )
			out.push_back( stamp::picture( info->m_name, file.m_name.c_str( ), file.m_digest ) );

		return true;
	}

	void all_setting_messages( const recorded_settings_t& recorded, std::vector< stamp::MessageWriter >& out ) {
		each_setting( recorded, [ & ]( setting_id_t setting ) { setting_messages( recorded, setting, out ); } );
	}

	namespace {
		void print_setting( const recorded_settings_t& recorded, setting_id_t setting, print_fn_t print,
		                    void* context ) {
			std::vector< hashed_file_t > files;
			const setting_info_t*        info = covered( recorded, setting, files );

			if( !info )
				return;

			print( context,
			       ( std::string( info->m_name ) + " = " + setting_text( *recorded.m_config, setting ) ).c_str( ) );

			for( const hashed_file_t& file : files ) {
				const std::string hash = file.m_digest == blake3_digest_t{ } ? std::string{ "unreadable" }
				                                                             : blake3_hex( file.m_digest );

				print( context,
				       ( std::string( "picture " ) + info->m_name + " = " + file.m_name + " " + hash ).c_str( ) );
			}
		}
	}

	void print_settings( const recorded_settings_t& recorded, print_fn_t print, void* context ) {
		if( !print )
			return;

		each_setting( recorded, [ & ]( setting_id_t setting ) { print_setting( recorded, setting, print, context ); } );
	}
}
