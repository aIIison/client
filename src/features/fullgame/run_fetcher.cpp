#include "run_fetcher.h"

#include "callback.h"
#include "demos/demos.h"
#include "files.h"
#include "http_body.h"
#include "ordered_pool.h"
#include "text.h"
#include "zip.h"

#include <cstring>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::run_demos {
	namespace {
		namespace fs = std::filesystem;

		// connecting, and the longest stall of a transfer.
		constexpr std::uint32_t download_timeout_ms{ 30000 };

		// a Drive folder's sub folders ("blue", "orange") are followed this deep.
		constexpr int max_folder_depth{ 3 };

		// how many demos one run may bring; a full coop run has about 120.
		constexpr std::size_t max_demos{ 2000 };

		// a file name's length at most, without the extension it may still get.
		constexpr std::size_t max_file_name{ 120 };

		// a Drive folder's files downloading at once: Drive answers each in about half a second, so one at a
		// time a 300 demo run took minutes. each one waiting holds its file in memory.
		constexpr std::size_t folder_downloads{ 6 };

		// -- what a download is --

		// told from its first bytes.
		enum class kind_t : std::uint8_t {
			demo,
			zip,
			rar,
			seven_zip,
			page,
			other
		};

		bool starts_with_bytes( const std::string& text, const char* head, std::size_t size ) {
			return text.size( ) >= size && std::memcmp( text.data( ), head, size ) == 0;
		}

		bool looks_like_demo( const std::string& body ) {
			return starts_with_bytes( body, sdk::DEMO_HEADER_ID, sizeof( sdk::DEMO_HEADER_ID ) );
		}

		kind_t sniff( const std::string& body ) {
			// the archives and demos all start with a magic.
			if( looks_like_demo( body ) )
				return kind_t::demo;

			if( zip::looks_like_zip( body.data( ), body.size( ) ) )
				return kind_t::zip;

			if( starts_with_bytes( body, "Rar!\x1a\x07", 6 ) )
				return kind_t::rar;

			if( starts_with_bytes( body, "7z\xbc\xaf\x27\x1c", 6 ) )
				return kind_t::seven_zip;

			// a page begins with a tag.
			const std::size_t first = body.find_first_not_of( " \t\r\n" );
			if( first != std::string::npos && body[ first ] == '<' )
				return kind_t::page;

			return kind_t::other;
		}

		// the reason for an archive the client doesn't open; null for anything else.
		const char* archive_reason( const std::string& name, kind_t kind = kind_t::other ) {
			if( kind == kind_t::rar || extension_is( name, ".rar" ) )
				return "The client can't open .rar archives";

			if( kind == kind_t::seven_zip || extension_is( name, ".7z" ) )
				return "The client can't open .7z archives";

			return nullptr;
		}

		// a file name safe in the run's folder: the last part of a path, letters, digits and ._-() kept, the
		// rest '_'.
		std::string safe_name( const std::string& path ) {
			// no folder, and only plain characters.
			std::string name = base_name( path );

			for( char& character : name ) {
				if( !letter_or_digit( character ) && !std::strchr( "._-()", character ) )
					character = '_';
			}

			// no hidden file, and no way up.
			name.erase( 0, name.find_first_not_of( '.' ) );

			if( name.size( ) > max_file_name )
				name = name.substr( name.size( ) - max_file_name );

			if( !extension_is( name, ".dem" ) )
				name += ".dem";

			return name;
		}

		// -- reading a page --

		// the few HTML entities a Drive page writes in a name.
		std::string html_text( std::string text ) {
			const std::pair< const char*, const char* > entities[]{
			    { "&amp;", "&" }, { "&#39;", "'" }, { "&quot;", "\"" }, { "&lt;", "<" }, { "&gt;", ">" } };

			// each entity becomes its character.
			for( const auto& [ entity, plain ] : entities ) {
				std::size_t at = 0;

				// go on behind it, so nothing is read twice.
				while( ( at = text.find( entity, at ) ) != std::string::npos ) {
					text.replace( at, std::strlen( entity ), plain );
					at += std::strlen( plain );
				}
			}

			return text;
		}

		// the text between head and the next tail after it, from at; empty without both.
		std::string between( const std::string& text, std::size_t at, const char* head, const char* tail ) {
			const std::size_t start = text.find( head, at );
			if( start == std::string::npos )
				return { };

			const std::size_t from = start + std::strlen( head );
			const std::size_t end  = text.find( tail, from );
			if( end == std::string::npos )
				return { };

			return text.substr( from, end - from );
		}

		// the form of Drive's page that asks first.
		constexpr const char* download_form{ "id=\"download-form\"" };

		constexpr const char* private_page{ "The link opens a page, not a file: it may be private" };
	}

	bool extension_is( const std::string& name, const char* extension ) {
		return name.size( ) > std::strlen( extension ) && ends_with( lowercase( name ), extension );
	}

	Fetcher::Fetcher( const options_t& options, std::string folder, result_t& result )
	    : m_options( options ), m_folder( std::move( folder ) ), m_result( result ) {
	}

	void Fetcher::fetch( const link_t& link ) {
		// each site has its own way to the file.
		switch( link.m_host ) {
		case host_t::drive_file:
			fetch_drive_file( link.m_url, link.m_id );
			break;
		case host_t::drive_folder:
			fetch_drive_folder( link.m_url, link.m_id );
			break;
		case host_t::dropbox:
			fetch_dropbox( link.m_url );
			break;
		case host_t::mediafire:
			fetch_mediafire( link.m_url );
			break;
		case host_t::video:
			break;
		case host_t::unknown:
			add_problem( link.m_url, "Demos on this site aren't downloaded" );
			break;
		}
	}

	bool Fetcher::cancelled( ) const noexcept {
		if( m_cancelled.load( std::memory_order_relaxed ) )
			return true;

		return m_options.m_cancel && m_options.m_cancel->load( std::memory_order_relaxed );
	}

	// -- one request --

	Fetcher::got_t Fetcher::get( const std::string& url, std::string& body ) {
		if( cancelled( ) )
			return got_t::cancelled;

		// the request.
		http_body_t        received{ static_cast< std::size_t >( m_options.m_max_download ) };
		os::http_request_t request{ };
		request.m_url              = url.c_str( );
		request.m_user_agent       = m_options.m_user_agent ? m_options.m_user_agent : "";
		request.m_timeout_ms       = download_timeout_ms;
		request.m_sink             = http_body_sink;
		request.m_sink_context     = &received;
		request.m_progress         = m_counting_files ? nullptr : m_options.m_progress;
		request.m_progress_context = m_options.m_progress_context;
		request.m_cancel           = m_options.m_cancel;

		// tests answer it themselves.
		const os::http_response_t response = m_options.m_transport
		                                         ? m_options.m_transport( m_options.m_transport_context, request )
		                                         : os::http_get( request );

		// why there is no answer.
		if( received.m_too_big )
			return got_t::too_big;

		if( response.m_status == os::http_status_t::cancelled ) {
			m_cancelled = true;
			return got_t::cancelled;
		}

		if( response.m_status == os::http_status_t::network_error || response.m_status == os::http_status_t::timeout ||
		    response.m_status == os::http_status_t::unavailable )
			return got_t::offline;

		if( response.m_status != os::http_status_t::ok )
			return got_t::failed;

		// all of it came.
		body = std::move( received.m_text );

		return got_t::ok;
	}

	const char* Fetcher::missed_reason( got_t got ) {
		if( got == got_t::too_big )
			return "The download is too big to open here";

		if( got == got_t::offline )
			return "Couldn't connect to the download site";

		if( got == got_t::failed )
			return "The download link may be gone or private";

		return nullptr;
	}

	void Fetcher::add_missed( const std::string& link, got_t got ) {
		if( const char* reason = missed_reason( got ) )
			add_problem( link, reason );
	}

	void Fetcher::add_problem( const std::string& link, const char* reason ) {
		// a folder's files share its link: each reason once.
		for( const problem_t& known : m_result.m_problems ) {
			if( known.m_link == link && known.m_reason == reason )
				return;
		}

		m_result.m_problems.push_back( { link, reason } );
	}

	// -- Google Drive --

	const char* Fetcher::drive_download( const std::string& id, std::string& name, std::string& body ) {
		if( const char* reason = archive_reason( name ) )
			return reason;

		// the file, or a page in its place.
		const got_t got = get( drive_file_url( id ), body );
		if( got != got_t::ok )
			return missed_reason( got );

		// a file too big for Drive's virus scan comes as a page that asks first; its form leads to the file.
		if( sniff( body ) == kind_t::page && body.find( download_form ) != std::string::npos ) {
			if( const char* reason = drive_confirmed( name, body ) )
				return reason;
		}

		if( name.empty( ) )
			name = id;

		return nullptr;
	}

	const char* Fetcher::drive_confirmed( std::string& name, std::string& body ) {
		// the form has to lead to Drive's own download.
		const std::size_t form   = body.find( download_form );
		const std::string action = between( body, form, "action=\"", "\"" );
		if( action != "https://drive.usercontent.google.com/download" )
			return private_page;

		// the page says the file's name.
		if( name.empty( ) ) {
			const std::size_t link = body.find( "uc-name-size" );
			name                   = html_text( between( body, link, "\">", "</a>" ) );
		}

		if( const char* reason = archive_reason( name ) )
			return reason;

		// the form's fields, as a browser would send them.
		std::string url = action + "?";

		for( const char* field : { "id", "export", "confirm", "uuid" } ) {
			const std::string input = std::string{ "name=\"" } + field + "\" value=\"";
			const std::string value = between( body, form, input.c_str( ), "\"" );
			if( value.empty( ) )
				continue;

			if( url.back( ) != '?' )
				url += "&";

			url += std::string{ field } + "=" + value;
		}

		const got_t got = get( url, body );

		// a cancelled one has no reason to give: the fetch says it was cancelled.
		return got == got_t::ok ? nullptr : missed_reason( got );
	}

	void Fetcher::fetch_drive_file( const std::string& link, const std::string& id ) {
		std::string name;
		std::string body;
		const char* reason = drive_download( id, name, body );

		if( cancelled( ) )
			return;

		if( reason )
			add_problem( link, reason );
		else
			take( link, name, body );
	}

	void Fetcher::fetch_drive_folder( const std::string& link, const std::string& id ) {
		// the progress counts files: bytes of several files at once would jump.
		m_counting_files = true;

		// its files are listed first, sub folders and all.
		drive_download_t folder{ };
		folder.m_fetcher = this;
		folder.m_link    = link;
		list_drive_folder( link, id, 0, folder.m_files );

		// then downloaded a few at once and taken in the folder's order.
		if( !cancelled( ) )
			run_ordered( folder.m_files.size( ), folder_downloads, member_callback< &drive_download_t::download >,
			             member_callback< &drive_download_t::take >, &folder );

		m_counting_files = false;
	}

	bool Fetcher::drive_download_t::download( std::size_t index ) {
		drive_entry_t& file = m_files[ index ];
		file.m_reason       = m_fetcher->drive_download( file.m_id, file.m_name, file.m_body );

		return !m_fetcher->cancelled( );
	}

	bool Fetcher::drive_download_t::take( std::size_t index ) {
		drive_entry_t& file = m_files[ index ];
		if( file.m_reason )
			m_fetcher->add_problem( m_link, file.m_reason );
		else
			m_fetcher->take( m_link, file.m_name, file.m_body );

		// its bytes aren't needed any more.
		file.m_body = { };

		// the caller hears of each file, and may stop there.
		const options_t& options = m_fetcher->m_options;
		if( options.m_progress && !options.m_progress( options.m_progress_context, index + 1, m_files.size( ) ) )
			m_fetcher->m_cancelled.store( true, std::memory_order_relaxed );

		return !m_fetcher->cancelled( );
	}

	// a public folder's view lists its files and folders; it is a page, not an API, so anything unexpected is a
	// problem, not a crash.
	void Fetcher::list_drive_folder( const std::string& link, const std::string& id, int depth,
	                                 std::vector< drive_entry_t >& files ) {
		std::string page;
		const got_t got = get( drive_folder_url( id ), page );
		if( got != got_t::ok ) {
			add_missed( link, got );
			return;
		}

		// each entry of the page goes up to the next one.
		const std::string entry_head{ "class=\"flip-entry\" id=\"entry-" };
		std::size_t       at     = page.find( entry_head );
		bool              listed = false;

		while( at != std::string::npos && !cancelled( ) ) {
			const std::size_t start = at + entry_head.size( );
			at                      = page.find( entry_head, start );

			const std::size_t size  = at == std::string::npos ? std::string::npos : at - start;
			const std::string entry = page.substr( start, size );

			// its id and its name.
			const std::string child = entry.substr( 0, entry.find( '"' ) );
			const std::string name  = html_text( between( entry, 0, "class=\"flip-entry-title\">", "<" ) );

			if( !drive_id( child ) )
				continue;

			listed = true;

			// a sub folder's files are the run's too.
			if( entry.find( "/drive/folders/" ) != std::string::npos ) {
				if( depth + 1 < max_folder_depth )
					list_drive_folder( link, child, depth + 1, files );

				continue;
			}

			// an archive the client can't open is kept too: it gives the reason.
			if( extension_is( name, ".dem" ) || extension_is( name, ".zip" ) || archive_reason( name ) )
				files.push_back( { child, name, { }, nullptr } );
		}

		if( !listed && depth == 0 )
			add_problem( link, "The Drive folder couldn't be listed: it may be private" );
	}

	// -- the other hosts --

	void Fetcher::fetch_file( const std::string& link, const std::string& name, const std::string& url ) {
		// a name can tell already that it's no use.
		if( const char* reason = archive_reason( name ) ) {
			add_problem( link, reason );
			return;
		}

		// download it, and see what it is.
		std::string body;
		const got_t got = get( url, body );

		if( got == got_t::ok )
			take( link, name, body );
		else
			add_missed( link, got );
	}

	void Fetcher::fetch_dropbox( const std::string& link ) {
		fetch_file( link, url_file_name( link ), dropbox_url( link ) );
	}

	void Fetcher::fetch_mediafire( const std::string& link ) {
		// a file's page links its download from the "Download" button.
		std::string page;
		const got_t got = get( link, page );
		if( got != got_t::ok ) {
			add_missed( link, got );
			return;
		}

		// the button's own tag: its href comes before its id.
		const std::size_t button = page.find( "id=\"downloadButton\"" );
		std::size_t       tag    = 0;
		if( button != std::string::npos && page.rfind( "<a", button ) != std::string::npos )
			tag = page.rfind( "<a", button );

		const std::string rest = between( page, tag, "href=\"https://download", "\"" );
		const std::string url  = "https://download" + rest;

		// it has to be MediaFire's own.
		const std::size_t host_start = std::strlen( "https://" );
		const std::string host       = url.substr( host_start, url.find( '/', host_start ) - host_start );
		if( rest.empty( ) || !ends_with( host, ".mediafire.com" ) ) {
			add_problem( link, "The MediaFire page has no download: the file may be gone" );
			return;
		}

		fetch_file( link, url_file_name( url ), url );
	}

	// -- what came --

	void Fetcher::take( const std::string& link, const std::string& name, const std::string& body ) {
		// an archive the client can't open is a problem of its own.
		const kind_t kind = sniff( body );
		if( const char* reason = archive_reason( name, kind ) ) {
			add_problem( link, reason );
			return;
		}

		// keep the demos.
		switch( kind ) {
		case kind_t::demo:
			save( name, body );
			break;
		case kind_t::zip:
			unzip( link, body );
			break;
		case kind_t::page:
			// a page that asks to sign in, most likely.
			add_problem( link, private_page );
			break;
		default:
			add_problem( link, "The download is neither a demo nor a zip" );
			break;
		}
	}

	namespace {
		// which paths of a zip are unpacked.
		bool want_demo( void*, const std::string& path ) {
			return extension_is( path, ".dem" );
		}

		bool want_none( void*, const std::string& ) {
			return false;
		}

		bool pass_over( void*, const zip::entry_t& ) {
			return true;
		}
	}

	void Fetcher::unzip( const std::string& link, const std::string& archive ) {
		std::string problem;

		// every path is checked before anything is written, so a zip with one path outside its folder gives
		// nothing at all.
		if( !zip::read( archive, &pass_over, nullptr, problem, demos::max_demo_size, &want_none ) ) {
			const bool outside = problem.find( "outside" ) != std::string::npos;
			add_problem( link, outside ? "The zip holds a path outside its folder, so nothing was taken from it"
			                           : "The zip couldn't be read" );
			return;
		}

		if( !zip::read( archive, member_callback< &Fetcher::take_zipped >, this, problem, demos::max_demo_size, &want_demo ) )
			add_problem( link, "The zip couldn't be read" );
	}

	bool Fetcher::take_zipped( const zip::entry_t& entry ) {
		// a file only called .dem is passed over.
		return !looks_like_demo( entry.m_data ) || save( entry.m_path, entry.m_data );
	}

	bool Fetcher::save( const std::string& path, const std::string& data ) {
		if( m_result.m_demos.size( ) >= max_demos )
			return false;

		// a name that isn't taken yet.
		const std::string name = safe_name( path );
		const std::string stem = name.substr( 0, name.size( ) - std::strlen( ".dem" ) );
		std::string       file = name;
		std::error_code   error;

		for( int copy = 2; fs::exists( fs::u8path( m_folder + "/" + file ), error ); ++copy )
			file = stem + " (" + std::to_string( copy ) + ").dem";

		const std::string target = m_folder + "/" + file;
		if( !write_file( target, data ) )
			return false;

		// its map and robot are read once every demo is here.
		demo_t demo{ };
		demo.m_path = target;
		demo.m_name = file;
		m_result.m_demos.push_back( demo );

		return true;
	}
}
