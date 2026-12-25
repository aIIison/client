#pragma once

// the fake releases the update tests share.

#include "boot_update.h"
#include "demos/demo_signature.h"
#include "files.h"
#include "sha256.h"
#include "text.h"
#include "update_check/update_check.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::tests {
	using update_check::assets_prefix;
	using update_check::check_options_t;
	using update_check::package_name;
	using update_check::releases_url;
	using update_check::signature_prefix;
	using update_check::windows_package;

	// a releases endpoint: answers with body, or with code when it is set.
	// m_files are the asset host's: a URL listed there gets its body, any
	// other download a 404.
	struct fake_releases_t {
		std::string                                          m_body;
		std::vector< std::pair< std::string, std::string > > m_files;
		std::int32_t                                         m_code{ };  // non-zero: an HTTP error
		bool                                                 m_offline{ };
		std::size_t                                          m_requests{ };
		std::vector< std::string >                           m_urls;
		std::vector< std::string >                           m_agents;
		std::string                                          m_etag;             // the list's ETag; empty for none
		std::size_t                                          m_not_modified{ };  // "not modified" answers given
	};

	// one release of GitHub's list, without assets.
	inline std::string release_entry( const char* tag, bool prerelease = false, bool draft = false ) {
		return std::string{ R"({ "tag_name": ")" } + tag + R"(", "draft": )" + ( draft ? "true" : "false" ) +
		       R"(, "prerelease": )" + ( prerelease ? "true" : "false" ) +
		       R"(, "html_url": "https://github.com/aIIison/client/releases/tag/)" + tag + R"(", "assets": [ ] })";
	}

	// GitHub's list with one release.
	inline std::string release_body( const char* tag ) {
		return "[ " + release_entry( tag ) + " ]";
	}

	inline os::http_response_t fake_fetch( void* context, const os::http_request_t& request ) {
		auto& releases = *static_cast< fake_releases_t* >( context );
		++releases.m_requests;
		releases.m_urls.emplace_back( request.m_url ? request.m_url : "" );
		releases.m_agents.emplace_back( request.m_user_agent ? request.m_user_agent : "" );

		os::http_response_t response;

		if( releases.m_offline ) {
			response.m_status = os::http_status_t::network_error;
			return response;
		}

		if( releases.m_code ) {
			response.m_status = os::http_status_t::http_error;
			response.m_code   = releases.m_code;

			return response;
		}

		const std::string* body = &releases.m_body;

		for( const auto& file : releases.m_files ) {
			if( file.first == request.m_url )
				body = &file.second;
		}

		// the list, asked with its current ETag: not modified, no body.
		if( body == &releases.m_body && !releases.m_etag.empty( ) && request.m_if_none_match &&
		    releases.m_etag == request.m_if_none_match ) {
			++releases.m_not_modified;
			response.m_status = os::http_status_t::not_modified;
			response.m_code   = 304;
			response.m_etag   = releases.m_etag;

			return response;
		}

		if( body == &releases.m_body && std::strstr( request.m_url, "/download/" ) ) {
			response.m_status = os::http_status_t::http_error;
			response.m_code   = 404;

			return response;
		}

		if( !request.m_sink( request.m_sink_context, body->data( ), body->size( ) ) ) {
			response.m_status = os::http_status_t::cancelled;
			return response;
		}

		response.m_status = os::http_status_t::ok;
		response.m_code   = 200;

		if( body == &releases.m_body )
			response.m_etag = releases.m_etag;

		return response;
	}

	inline check_options_t options( fake_releases_t& releases, const char* current, std::int64_t now ) {
		check_options_t options;
		options.m_url           = releases_url;
		options.m_user_agent    = "P2SR-Client/test";
		options.m_current       = current;
		options.m_now           = now;
		options.m_fetch         = &fake_fetch;
		options.m_fetch_context = &releases;
		options.m_prereleases   = true;

		return options;
	}

	// ---- packages ---------------------------------------------------------

	struct packed_t {
		std::string m_path;
		std::string m_data;
		bool        m_executable{ };
	};

	inline void put16( std::string& out, std::uint32_t value ) {
		out += static_cast< char >( value & 0xff );
		out += static_cast< char >( value >> 8 & 0xff );
	}

	inline void put32( std::string& out, std::uint32_t value ) {
		put16( out, value & 0xffff );
		put16( out, value >> 16 );
	}

	// raw deflate made of stored blocks: valid deflate any reader takes.
	inline std::string deflate_stored( const std::string& data ) {
		std::string out;
		std::size_t at = 0;

		do {
			const std::size_t length = data.size( ) - at < 65535 ? data.size( ) - at : 65535;
			out += static_cast< char >( at + length == data.size( ) ? 1 : 0 );
			put16( out, static_cast< std::uint32_t >( length ) );
			put16( out, static_cast< std::uint32_t >( ~length & 0xffff ) );
			out.append( data, at, length );
			at += length;
		} while( at < data.size( ) );

		return out;
	}

	// one zip header's fixed part: version, flags, method, time, CRC-32 and sizes.
	inline void zip_fields( std::string& out, bool deflate, std::uint32_t crc, std::size_t packed, std::size_t size ) {
		put16( out, 20 );
		put16( out, 0 );
		put16( out, deflate ? 8 : 0 );
		put32( out, 0 );
		put32( out, crc );
		put32( out, static_cast< std::uint32_t >( packed ) );
		put32( out, static_cast< std::uint32_t >( size ) );
	}

	// a zip with each file deflated (or stored), as Compress-Archive makes them.
	inline std::string make_zip( const std::vector< packed_t >& files, bool deflate = true ) {
		std::string out, directory;

		for( const packed_t& file : files ) {
			const std::string   body   = deflate ? deflate_stored( file.m_data ) : file.m_data;
			const std::uint32_t crc    = crc32( file.m_data.data( ), file.m_data.size( ) );
			const std::uint32_t offset = static_cast< std::uint32_t >( out.size( ) );
			put32( out, 0x04034b50 );
			zip_fields( out, deflate, crc, body.size( ), file.m_data.size( ) );
			put16( out, static_cast< std::uint32_t >( file.m_path.size( ) ) );
			put16( out, 0 );
			out += file.m_path + body;

			put32( directory, 0x02014b50 );
			put16( directory, 20 );
			zip_fields( directory, deflate, crc, body.size( ), file.m_data.size( ) );
			put16( directory, static_cast< std::uint32_t >( file.m_path.size( ) ) );

			for( int field = 0; field < 4; ++field )
				put16( directory, 0 );

			put32( directory, 0 );
			put32( directory, offset );
			directory += file.m_path;
		}

		const std::uint32_t start = static_cast< std::uint32_t >( out.size( ) );
		out += directory;
		put32( out, 0x06054b50 );
		put16( out, 0 );
		put16( out, 0 );
		put16( out, static_cast< std::uint32_t >( files.size( ) ) );
		put16( out, static_cast< std::uint32_t >( files.size( ) ) );
		put32( out, static_cast< std::uint32_t >( directory.size( ) ) );
		put32( out, start );
		put16( out, 0 );

		return out;
	}

	// ---- signatures and the asset host --------------------------------

	inline demos::signature::seed_t test_seed( std::uint8_t first ) {
		demos::signature::seed_t seed{ };
		for( std::size_t index = 0; index < seed.size( ); ++index )
			seed[ index ] = static_cast< std::uint8_t >( first + index );

		return seed;
	}

	// SHA256SUMS.txt.sig as the release workflow writes it: 128 hex
	// digits over the prefix and the checksums' hash.
	inline std::string sign_sums( const std::string& sums, const demos::signature::seed_t& seed ) {
		const std::string message   = signature_prefix + sha256_hex( sums.data( ), sums.size( ) );
		const auto        signature = demos::signature::sign( seed, reinterpret_cast< const std::uint8_t* >( message.data( ) ),
		                                                      message.size( ) );

		return hex_text( signature.data( ), signature.size( ) ) + "\n";
	}

	// a signed release of version on the fake asset host, with the
	// client's files in its package.
	struct fake_release_t {
		std::string m_list;
		std::string m_package;
		std::string m_sums;
		std::string m_signature;
	};

	inline std::string asset_base( const char* version ) {
		return std::string{ assets_prefix } + "v" + version + "/";
	}

	inline fake_release_t fake_release( const char* version, const std::vector< packed_t >& files,
	                                    const demos::signature::seed_t& seed ) {
		const std::string base = asset_base( version );
		const std::string name = package_name( windows_package, version );
		fake_release_t    release;
		release.m_package = make_zip( files );
		release.m_sums    = sha256_hex( release.m_package.data( ), release.m_package.size( ) ) + "  " + name + "\n" +
		                 "0000000000000000000000000000000000000000000000000000000000000000  p2sr-sdk-" + version +
		                 ".zip\n";
		release.m_signature = sign_sums( release.m_sums, seed );
		release.m_list =
		    std::string{ R"([ { "tag_name": "v)" } + version +
		    R"(", "draft": false, "prerelease": false, "html_url": "https://github.com/aIIison/client/releases/tag/v)" +
		    version + R"(", "assets": [ { "name": ")" + name + R"(", "browser_download_url": ")" + base + name +
		    R"(" }, { "name": "SHA256SUMS.txt", "browser_download_url": ")" + base +
		    R"(SHA256SUMS.txt" }, { "name": "SHA256SUMS.txt.sig", "browser_download_url": ")" + base +
		    R"(SHA256SUMS.txt.sig" } ] } ])";

		return release;
	}

	inline void serve( fake_releases_t& host, const fake_release_t& release, const char* version ) {
		const std::string base = asset_base( version );
		host.m_body            = release.m_list;
		host.m_files           = { { base + package_name( windows_package, version ), release.m_package },
		                           { base + "SHA256SUMS.txt", release.m_sums },
		                           { base + "SHA256SUMS.txt.sig", release.m_signature } };
	}

	inline std::vector< packed_t > client_files( const char* version ) {
		return { { "p2sr.exe", std::string{ "boot " } + version, false },
		         { "p2sr_core.dll", std::string{ "core " } + version, false },
		         { "version.txt", std::string{ version } + "\n", false },
		         { "ui/menu.rml", std::string{ "menu " } + version, false },
		         { "mods/livesplit/mod.json", std::string{ "livesplit " } + version, false },
		         { "Install.cmd", "@echo off", false } };
	}

	inline std::string text_of( const std::string& path ) {
		std::string text;
		read_file( path, text );

		return text;
	}

	inline void put_file( const std::string& path, const std::string& text ) {
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );
		write_file( path, text );
	}

	inline bool exists( const std::string& path ) {
		std::error_code error;
		return std::filesystem::exists( std::filesystem::u8path( path ), error );
	}

	// an installed 0.1.0 with a player's own mod, and 0.2.0 staged.
	inline void install_old( const std::string& folder, const std::vector< packed_t >& staged ) {
		put_file( folder + "/p2sr.exe", "boot 0.1.0" );
		put_file( folder + "/p2sr_core.dll", "core 0.1.0" );
		put_file( folder + "/version.txt", "0.1.0\n" );
		put_file( folder + "/ui/menu.rml", "menu 0.1.0" );
		put_file( folder + "/ui/old.rml", "gone in 0.2.0" );
		put_file( folder + "/mods/livesplit/mod.json", "livesplit 0.1.0" );
		put_file( folder + "/mods/mine/mod.json", "a player's mod" );
		put_file( folder + "/Uninstall.cmd", "uninstall" );

		for( const packed_t& file : staged )
			put_file( boot::staged_folder( folder ) + "/" + file.m_path, file.m_data );
	}
}
