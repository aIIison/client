#include "board_submit.h"

#include "json.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace p2sr::board_submit {
	namespace {
		bool key_character( char character ) noexcept {
			return ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) || ( character >= '0' && character <= '9' );
		}

		// the text's lines, each without its blanks; empty ones dropped.
		std::vector< std::string > lines_of( const std::string& text ) {
			std::vector< std::string > lines;
			std::size_t                start = 0;
			while( start <= text.size( ) ) {
				std::size_t end = text.find( '\n', start );
				if( end == std::string::npos )
					end = text.size( );
				std::string line = trim( text.substr( start, end - start ), " \t\r\n\"'" );
				if( !line.empty( ) )
					lines.push_back( std::move( line ) );
				start = end + 1;
			}

			return lines;
		}

		std::string lowercase_text( std::string text ) {
			for( char& character : text )
				character = lowercase( character );

			return text;
		}
	}

	bool valid_key( const std::string& key ) noexcept {
		if( key.size( ) < min_key_length || key.size( ) > max_key_length )
			return false;

		for( const char character : key ) {
			if( !key_character( character ) )
				return false;
		}

		return true;
	}

	bool key_from_text( const std::string& text, const std::string& host, std::string& key ) {
		key.clear( );
		const std::vector< std::string > lines = lines_of( text );
		if( lines.size( ) == 1 && valid_key( lines[ 0 ] ) ) {
			key = lines[ 0 ];
			return true;
		}

		// the key file: host, key, host, key... only this board's key counts.
		const std::string wanted = lowercase_text( host );
		for( std::size_t line = 0; line + 1 < lines.size( ); ++line ) {
			if( !wanted.empty( ) && lowercase_text( lines[ line ] ) == wanted && valid_key( lines[ line + 1 ] ) ) {
				key = lines[ line + 1 ];
				return true;
			}
		}

		return false;
	}

	std::string key_hint( const std::string& key ) {
		if( key.size( ) < 4 )
			return { };

		return "\xE2\x80\xA6" + key.substr( key.size( ) - 4 );
	}

	std::string host_of( const char* url ) {
		if( !url )
			return { };

		std::size_t scheme = 0;
		if( std::strncmp( url, "https://", 8 ) == 0 )
			scheme = 8;
		else if( std::strncmp( url, "http://", 7 ) == 0 )
			scheme = 7;
		if( scheme == 0 )
			return { };

		const char* begin = url + scheme;
		const char* end   = begin;
		while( *end && *end != '/' && *end != '?' && *end != '#' )
			++end;
		// user names in an address aren't for the boards.
		if( end == begin || std::memchr( begin, '@', static_cast< std::size_t >( end - begin ) ) )
			return { };

		return lowercase_text( std::string{ begin, end } );
	}

	std::string key_page_url( const char* base ) {
		std::string url{ base ? base : "" };
		while( !url.empty( ) && url.back( ) == '/' )
			url.pop_back( );
		if( url.empty( ) )
			return { };

		return url + "/more/settings?tab=account";
	}

	bool test_server( const char* url ) noexcept {
		if( !url || std::strncmp( url, "http://", 7 ) != 0 )
			return false;

		const char* host = url + 7;
		std::size_t length{ };
		if( std::strncmp( host, "127.0.0.1:", 10 ) == 0 )
			length = 10;
		else if( std::strncmp( host, "localhost:", 10 ) == 0 )
			length = 10;
		else
			return false;

		// a port, then the path or nothing.
		const char* port = host + length;
		const char* end  = port;
		while( *end >= '0' && *end <= '9' )
			++end;

		return end != port && end - port <= 5 && ( *end == '\0' || *end == '/' );
	}

	std::string write_account( const account_t& account ) {
		return "{\n  \"host\": " + json::quoted( account.m_host ) + ",\n  \"key\": " + json::quoted( account.m_key ) + "\n}\n";
	}

	bool read_account( const std::string& text, account_t& account ) {
		account = { };
		json::value_t root;
		if( !json::parse( text.data( ), text.size( ), root ) || root.m_type != json::type_t::object )
			return false;

		account_t read{ json::text( root, "host" ), json::text( root, "key" ) };
		if( read.m_host.empty( ) || !valid_key( read.m_key ) )
			return false;

		account = std::move( read );
		return true;
	}

	const char* state_name( entry_state_t state ) noexcept {
		switch( state ) {
		case entry_state_t::queued:
			return "queued";
		case entry_state_t::submitted:
			return "submitted";
		case entry_state_t::not_pb:
			return "not_pb";
		case entry_state_t::rejected:
			return "rejected";
		case entry_state_t::failed:
			return "failed";
		default:
			return "";
		}
	}

	bool parse_state( const std::string& name, entry_state_t& state ) noexcept {
		for( const entry_state_t each : { entry_state_t::queued, entry_state_t::submitted, entry_state_t::not_pb, entry_state_t::rejected, entry_state_t::failed } ) {
			if( name == state_name( each ) ) {
				state = each;
				return true;
			}
		}

		return false;
	}

	std::int64_t retry_delay( std::uint32_t tries ) noexcept {
		constexpr std::int64_t first{ 30 };
		constexpr std::int64_t longest{ 60 * 60 };
		std::int64_t           delay = first;
		for( std::uint32_t step = 1; step < tries && delay < longest; ++step )
			delay *= 2;

		return delay < longest ? delay : longest;
	}

	std::string write_queue( const std::vector< entry_t >& entries ) {
		std::string text{ "{\n  \"version\": 1,\n  \"entries\": [" };
		for( std::size_t index = 0; index < entries.size( ); ++index ) {
			const entry_t& entry = entries[ index ];
			text += index ? ",\n    {" : "\n    {";
			text += " \"id\": " + std::to_string( entry.m_id );
			text += ", \"map\": " + json::quoted( entry.m_map );
			text += ", \"map_id\": " + json::quoted( entry.m_map_id );
			text += ", \"ticks\": " + std::to_string( entry.m_ticks );
			text += ", \"score\": " + std::to_string( entry.m_score );
			text += ", \"demo\": " + json::quoted( entry.m_demo );
			text += ", \"created\": " + std::to_string( entry.m_created );
			text += ", \"tries\": " + std::to_string( entry.m_tries );
			text += ", \"next_try\": " + std::to_string( entry.m_next_try );
			text += ", \"state\": " + json::quoted( state_name( entry.m_state ) );
			text += ", \"note\": " + json::quoted( entry.m_note );
			text += ", \"changelog_id\": " + std::to_string( entry.m_changelog_id ) + " }";
		}
		text += entries.empty( ) ? "]\n}\n" : "\n  ]\n}\n";

		return text;
	}

	bool read_queue( const std::string& text, std::vector< entry_t >& entries ) {
		entries.clear( );
		json::value_t root;
		if( !json::parse( text.data( ), text.size( ), root ) || root.m_type != json::type_t::object )
			return false;

		const json::value_t* list = json::member( root, "entries" );
		if( !list || list->m_type != json::type_t::array )
			return false;

		for( const json::value_t& item : list->m_items ) {
			entry_t entry;
			entry.m_id           = static_cast< std::uint64_t >( json::integer( item, "id" ) );
			entry.m_map          = json::text( item, "map" );
			entry.m_map_id       = json::text( item, "map_id" );
			entry.m_ticks        = static_cast< std::int32_t >( json::integer( item, "ticks" ) );
			entry.m_score        = json::integer( item, "score" );
			entry.m_demo         = json::text( item, "demo" );
			entry.m_created      = json::integer( item, "created" );
			entry.m_tries        = static_cast< std::uint32_t >( json::integer( item, "tries" ) );
			entry.m_next_try     = json::integer( item, "next_try" );
			entry.m_note         = json::text( item, "note" );
			entry.m_changelog_id = json::integer( item, "changelog_id" );
			if( entry.m_id == 0 || entry.m_map.empty( ) || entry.m_map_id.empty( ) || entry.m_ticks <= 0 || entry.m_score <= 0 ||
			    !parse_state( json::text( item, "state" ), entry.m_state ) )
				continue;
			entries.push_back( std::move( entry ) );
		}

		return true;
	}

	void trim_queue( std::vector< entry_t >& entries ) {
		std::size_t finished = 0;
		for( const entry_t& entry : entries )
			finished += entry.m_state != entry_state_t::queued;

		// the queue is in the order runs were offered: the oldest first.
		for( auto entry = entries.begin( ); finished > max_kept && entry != entries.end( ); ) {
			if( entry->m_state == entry_state_t::queued ) {
				++entry;
				continue;
			}
			entry = entries.erase( entry );
			--finished;
		}
	}

	std::string form_boundary( std::uint64_t seed, const form_part_t* parts, std::size_t count ) {
		for( std::uint64_t attempt = 0;; ++attempt ) {
			char text[ 48 ];
			std::snprintf( text, sizeof( text ), "----p2sr%016llx%08x", static_cast< unsigned long long >( seed ), static_cast< unsigned >( attempt ) );
			const std::string boundary{ text };

			bool clashes = false;
			for( std::size_t part = 0; part < count && !clashes; ++part ) {
				const char*       data = parts[ part ].m_data ? parts[ part ].m_data : "";
				const std::size_t size = parts[ part ].m_data ? parts[ part ].m_size : 0;
				clashes                = std::search( data, data + size, boundary.begin( ), boundary.end( ) ) != data + size;
			}
			if( !clashes )
				return boundary;
		}
	}

	std::string form_content_type( const std::string& boundary ) {
		return "multipart/form-data; boundary=" + boundary;
	}

	std::string form_body( const std::string& boundary, const form_part_t* parts, std::size_t count ) {
		std::string body;
		for( std::size_t index = 0; index < count; ++index ) {
			const form_part_t& part = parts[ index ];
			body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + ( part.m_name ? part.m_name : "" ) + "\"";
			if( part.m_file_name )
				body += std::string{ "; filename=\"" } + part.m_file_name + "\"\r\nContent-Type: application/octet-stream";
			body += "\r\n\r\n";
			if( part.m_data )
				body.append( part.m_data, part.m_size );
			body += "\r\n";
		}
		body += "--" + boundary + "--\r\n";

		return body;
	}

	const char* link_state_name( link_state_t state ) noexcept {
		switch( state ) {
		case link_state_t::loading:
			return "loading";
		case link_state_t::unlinked:
			return "not linked";
		case link_state_t::waiting:
			return "waiting for a key";
		case link_state_t::checking:
			return "checking the key";
		case link_state_t::linked:
			return "linked";
		case link_state_t::refused:
			return "the key was refused";
		default:
			return "";
		}
	}

	const char* refusal( const run_check_t& check ) noexcept {
		if( !check.m_enabled )
			return "auto-submit is off";
		// a scripted test only ever reaches its own fake server.
		if( check.m_test_mode && !check.m_test_server )
			return "a test run";
		if( !check.m_linked )
			return "no account is linked";
		if( !check.m_finished )
			return "the attempt didn't finish";
		if( !check.m_run_mode || check.m_practice )
			return "practice mode";
		if( check.m_not_legal )
			return "the attempt didn't count";
		if( !check.m_allowed )
			return "a feature awaits verifier approval";
		if( !check.m_saved )
			return "it wasn't saved";
		if( !check.m_board_map )
			return "the boards don't list this chamber";
		if( check.m_coop )
			return "coop runs aren't submitted yet";
		if( !check.m_demo )
			return "no demo was recorded";
		if( !check.m_faster )
			return "your time on the boards is as fast";

		return nullptr;
	}

	outcome_t outcome( const os::http_response_t& response ) noexcept {
		switch( response.m_status ) {
		case os::http_status_t::ok:
			return outcome_t::ok;
		case os::http_status_t::network_error:
		case os::http_status_t::timeout:
		case os::http_status_t::cancelled:
		case os::http_status_t::unavailable:
			return outcome_t::retry;
		case os::http_status_t::http_error:
			return response.m_code >= 500 || response.m_code == 408 || response.m_code == 429 ? outcome_t::retry : outcome_t::refused;
		default:
			return outcome_t::refused;
		}
	}

	bool parse_user( const std::string& body, std::string& profile ) {
		profile.clear( );
		json::value_t root;
		if( !json::parse( body.data( ), body.size( ), root ) || root.m_type != json::type_t::object )
			return false;

		profile = json::text( root, "userId" );
		return !profile.empty( );
	}

	bool parse_current_pb( const std::string& body, std::int64_t& score ) {
		score = -1;
		json::value_t root;
		if( !json::parse( body.data( ), body.size( ), root ) || root.m_type != json::type_t::object )
			return false;

		// {} is no PB; a row without a readable score is an answer we don't know.
		if( root.m_keys.empty( ) )
			return true;

		const std::int64_t read = json::integer( root, "score", -1 );
		if( read <= 0 )
			return false;

		score = read;
		return true;
	}

	std::int64_t parse_submitted( const std::string& body ) {
		json::value_t root;
		if( !json::parse( body.data( ), body.size( ), root ) || root.m_type != json::type_t::object )
			return 0;

		const std::int64_t id = json::integer( root, "id" );
		return id > 0 ? id : 0;
	}
}
