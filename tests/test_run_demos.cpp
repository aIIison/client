#include "files.h"
#include "http.h"
#include "fullgame/ordered_pool.h"
#include "fullgame/run_demos.h"
#include "fullgame/run_links.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"

#include <atomic>
#include <filesystem>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;
		using run_demos::default_max_download;
		using run_demos::drive_file_url;
		using run_demos::drive_folder_url;
		using run_demos::drive_id;
		using run_demos::dropbox_url;
		using run_demos::fetch;
		using run_demos::find_links;
		using run_demos::host_t;
		using run_demos::link_t;
		using run_demos::options_t;
		using run_demos::percent_decoded;
		using run_demos::problem_t;
		using run_demos::result_t;
		using run_demos::run_folder;
		using run_demos::run_ordered;
		using run_demos::sort_demos;
		using run_demos::status_t;
		using run_demos::url_file_name;

		// a coop demo of map recorded by the robot in slot of two players.
		std::string coop_demo( const char* map, std::uint32_t slot ) {
			std::vector< std::uint8_t > bytes = demo_bytes( map, 600 );
			add_player( bytes, slot, 2 );
			add_frame( bytes, 7, 600 );

			return { bytes.begin( ), bytes.end( ) };
		}

		void put16( std::string& out, std::uint32_t value ) {
			out += static_cast< char >( value & 0xFF );
			out += static_cast< char >( ( value >> 8 ) & 0xFF );
		}

		void put32( std::string& out, std::uint32_t value ) {
			put16( out, value & 0xFFFF );
			put16( out, value >> 16 );
		}

		// the fields a zip repeats for an entry, in its own header and in the directory.
		void put_entry_fields( std::string& to, const std::string& path, const std::string& data ) {
			const std::uint32_t size = static_cast< std::uint32_t >( data.size( ) );

			put16( to, 0 );  // flags
			put16( to, 0 );  // stored
			put32( to, 0 );  // time and date
			put32( to, crc32( data.data( ), data.size( ) ) );
			put32( to, size );
			put32( to, size );
			put16( to, static_cast< std::uint32_t >( path.size( ) ) );
		}

		// a zip of stored entries.
		std::string make_zip( const std::vector< std::pair< std::string, std::string > >& files ) {
			std::string out, directory;

			// each entry, and its line in the directory.
			for( const auto& [ path, data ] : files ) {
				const std::uint32_t offset = static_cast< std::uint32_t >( out.size( ) );

				put32( out, 0x04034b50 );
				put16( out, 20 );
				put_entry_fields( out, path, data );
				put16( out, 0 );
				out += path + data;

				put32( directory, 0x02014b50 );
				put16( directory, 20 );
				put16( directory, 20 );
				put_entry_fields( directory, path, data );

				for( int field = 0; field < 4; ++field )
					put16( directory, 0 );

				put32( directory, 0 );
				put32( directory, offset );
				directory += path;
			}

			// the directory, then the record that says where it is.
			const std::uint32_t start = static_cast< std::uint32_t >( out.size( ) );
			out += directory;
			put32( out, 0x06054b50 );
			put32( out, 0 );
			put16( out, static_cast< std::uint32_t >( files.size( ) ) );
			put16( out, static_cast< std::uint32_t >( files.size( ) ) );
			put32( out, static_cast< std::uint32_t >( directory.size( ) ) );
			put32( out, start );
			put16( out, 0 );

			return out;
		}

		// one row of a folder view: a file or a folder behind url.
		std::string folder_entry( const std::string& id, const std::string& url, const std::string& name ) {
			return R"(<div class="flip-entry" id="entry-)" + id +
			       R"(" tabindex="0" role="link"><div class="flip-entry-info"><a href=")" + url +
			       R"(" target="_blank"><div class="flip-entry-title">)" + name + R"(</div></a></div></div>)";
		}

		// a Drive folder view, as drive.google.com/embeddedfolderview writes it.
		std::string folder_view( const std::vector< std::pair< std::string, std::string > >& files,
		                         const std::vector< std::pair< std::string, std::string > >& folders ) {
			std::string page = R"(<!DOCTYPE html><html><body><div class="flip-entries">)";

			for( const auto& [ id, name ] : files )
				page += folder_entry( id, "https://drive.google.com/file/d/" + id + "/view?usp=drive_web", name );

			for( const auto& [ id, name ] : folders )
				page += folder_entry( id, "https://drive.google.com/drive/folders/" + id, name );

			return page + "</div></body></html>";
		}

		// Drive's page for a file too big to scan, cut to what matters.
		std::string virus_scan_page( const std::string& id, const char* name ) {
			return std::string{
			           R"(<!DOCTYPE html><html><head><title>Google Drive - Virus scan warning</title></head><body><div class="uc-main"><p class="uc-warning-subcaption"><span class="uc-name-size"><a href="/open?id=)" } +
			       id + "\">" + name +
			       R"(</a> (34M)</span> is too large for Google to scan for viruses.</p><form id="download-form" action="https://drive.usercontent.google.com/download" method="get"><input type="submit" id="uc-download-link" value="Download anyway"/><input type="hidden" name="id" value=")" +
			       id +
			       R"("><input type="hidden" name="export" value="download"><input type="hidden" name="confirm" value="t"><input type="hidden" name="uuid" value="57f6a17d"></form></body></html>)";
		}

		// a folder's files are asked for from several threads at once.
		struct fake_web_t {
			std::map< std::string, std::string > m_pages;
			std::vector< std::string >           m_asked;
			std::mutex                           m_mutex;
		};

		os::http_response_t fake_transport( void* context, const os::http_request_t& request ) {
			auto& web = *static_cast< fake_web_t* >( context );
			{
				const std::lock_guard lock{ web.m_mutex };
				web.m_asked.push_back( request.m_url );
			}

			os::http_response_t response;
			const auto          page = web.m_pages.find( request.m_url );
			if( page == web.m_pages.end( ) ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 404;

				return response;
			}

			// in two chunks, as a transfer comes; the sink may refuse more.
			const std::string& body = page->second;
			const std::size_t  half = body.size( ) / 2;
			if( !request.m_sink( request.m_sink_context, body.data( ), half ) ||
			    !request.m_sink( request.m_sink_context, body.data( ) + half, body.size( ) - half ) ) {
				response.m_status = os::http_status_t::cancelled;
				return response;
			}

			response.m_status = os::http_status_t::ok;
			response.m_code   = 200;

			return response;
		}

		bool asked_for( const fake_web_t& web, const char* part ) {
			for( const std::string& url : web.m_asked ) {
				if( url.find( part ) != std::string::npos )
					return true;
			}

			return false;
		}

		bool reports( const result_t& result, const char* link_part, const char* reason_part ) {
			for( const problem_t& problem : result.m_problems ) {
				if( problem.m_link.find( link_part ) != std::string::npos &&
				    problem.m_reason.find( reason_part ) != std::string::npos )
					return true;
			}

			return false;
		}

		// every file under root sits in the run's folder.
		bool only_in( const std::string& root, const std::string& folder, std::size_t& files ) {
			std::error_code error;
			const fs::path  inside = fs::u8path( folder ).lexically_normal( );
			files                  = 0;

			for( fs::recursive_directory_iterator it{ fs::u8path( root ), error }, end; !error && it != end;
			     it.increment( error ) ) {
				if( !it->is_regular_file( error ) )
					continue;

				++files;

				if( it->path( ).parent_path( ).lexically_normal( ) != inside )
					return false;
			}

			return !error;
		}

		// --- links ---

		bool test_links( ) {
			// a comment with every kind of link.
			const std::string comment =
			    "Blue demos: https://drive.google.com/file/d/1um3BDoJ_q82qPnZDs9WTA8kHu96yAV_3/view?usp=sharing. "
			    "Orange: "
			    "(https://drive.google.com/drive/folders/1a0rILTmVyNOUKrhlznHU9IAHN-9Oliok?usp=sharing)\n"
			    "again https://drive.google.com/open?id=1um3BDoJ_q82qPnZDs9WTA8kHu96yAV_3 video "
			    "https://youtu.be/M-8OOZkUUu8 "
			    "https://steamcommunity.com/linkfilter/"
			    "?u=https%3A%2F%2Fdrive.google.com%2Fdrive%2Ffolders%2F11Stvm5G6VvYoeXxicB_yZRq9hp_TVWJv%3Fusp%"
			    "3Dsharing "
			    "https://www.dropbox.com/s/wu2arrv5rp7pa66/coop2652.rar?dl=0 "
			    "https://www.mediafire.com/file/abc123/run.zip/file https://example.com/run.zip";

			// seven links are found in it.
			const std::vector< link_t > links = find_links( comment );
			if( links.size( ) != 7 )
				return false;

			// the same Drive file twice counts once; the Steam filter's link
			// is the Drive folder it wraps.
			const bool kinds =
			    links[ 0 ].m_host == host_t::drive_file && links[ 0 ].m_id == "1um3BDoJ_q82qPnZDs9WTA8kHu96yAV_3" &&
			    links[ 1 ].m_host == host_t::drive_folder && links[ 1 ].m_id == "1a0rILTmVyNOUKrhlznHU9IAHN-9Oliok" &&
			    links[ 1 ].m_url.back( ) != ')' && links[ 2 ].m_host == host_t::video &&
			    links[ 3 ].m_host == host_t::drive_folder && links[ 3 ].m_id == "11Stvm5G6VvYoeXxicB_yZRq9hp_TVWJv" &&
			    links[ 4 ].m_host == host_t::dropbox && links[ 5 ].m_host == host_t::mediafire &&
			    links[ 6 ].m_host == host_t::unknown;
			if( !kinds || links[ 0 ].m_url.back( ) == '.' )
				return false;

			// the download addresses, names and ids made from them.
			return dropbox_url( links[ 4 ].m_url ) == "https://www.dropbox.com/s/wu2arrv5rp7pa66/coop2652.rar?dl=1" &&
			       dropbox_url( "https://www.dropbox.com/scl/fo/x/y?rlkey=z" ) ==
			           "https://www.dropbox.com/scl/fo/x/y?rlkey=z&dl=1" &&
			       url_file_name( links[ 4 ].m_url ) == "coop2652.rar" &&
			       url_file_name( "https://x.com/a%20b.dem?x=1" ) == "a b.dem" &&
			       percent_decoded( "%2Fa%2" ) == "/a%2" && !drive_id( "short" ) && !drive_id( "abc/../defghijk" );
		}

		// --- fetching ---

		constexpr const char* file_id{ "1um3BDoJ_q82qPnZDs9WTA8kHu96yAV_3" };
		constexpr const char* big_id{ "1pjWvjFAtkeMSJ28tMDZ9ZdWdtoh1XC5f" };
		constexpr const char* folder_id{ "1a0rILTmVyNOUKrhlznHU9IAHN-9Oliok" };
		constexpr const char* sub_id{ "1QlCqINHiTZ2TbVVfw0lbOhvMCW6PwDZK" };
		constexpr const char* hub_id{ "1L25on2p1NVNLU7x74qW-9VGb3wEM2nuA" };
		constexpr const char* hub_blue_id{ "1Iy1ML57uRnvwAIz83dEhM-Err0bWhLUm" };
		constexpr const char* rar_id{ "1KkEIFbj3gQXyUZIw4q5eBaj58zbY6e5f" };
		constexpr const char* text_id{ "1b2342JuoZ3aZwQftsFMF0-hmkRNJuB_P" };

		std::string drive( const char* id ) {
			return drive_file_url( id );
		}

		void run_web( fake_web_t& web ) {
			// a Drive file: a demo itself.
			web.m_pages[ drive( file_id ) ] = coop_demo( "mp_coop_doors", 0 );

			// a Drive file behind the virus-scan page: a zip of demos.
			web.m_pages[ drive( big_id ) ] = virus_scan_page( big_id, "amc_25-00-150.zip" );
			web.m_pages[ std::string{ "https://drive.usercontent.google.com/download?id=" } + big_id +
			             "&export=download&confirm=t&uuid=57f6a17d" ] =
			    make_zip( { { "orange/mp_coop_doors.dem", coop_demo( "mp_coop_doors", 1 ) },
			                { "blue/mp_coop_start.dem", coop_demo( "mp_coop_start", 0 ) },
			                { "pak01_dir.vpk", "VPK" } } );

			// a Drive folder: a demo, a sub folder with another, a .rar and notes.
			web.m_pages[ drive_folder_url( folder_id ) ] = folder_view(
			    { { hub_id, "mp_coop_lobby_3.dem" }, { rar_id, "25-52-483_orng.rar" }, { text_id, "notes.txt" } },
			    { { sub_id, "blue" } } );
			web.m_pages[ drive( hub_id ) ]            = coop_demo( "mp_coop_lobby_3", 1 );
			web.m_pages[ drive_folder_url( sub_id ) ] = folder_view( { { hub_blue_id, "mp_coop_lobby_3.dem" } }, { } );
			web.m_pages[ drive( hub_blue_id ) ]       = coop_demo( "mp_coop_lobby_3", 0 );

			// Dropbox: a zip, but with a path that leaves its folder.
			web.m_pages[ "https://www.dropbox.com/s/evil/run.zip?dl=1" ] =
			    make_zip( { { "mp_coop_paint_come_along.dem", coop_demo( "mp_coop_paint_come_along", 0 ) },
			                { "../../escape.dem", coop_demo( "mp_coop_doors", 0 ) } } );

			// MediaFire: the page, then its download.
			web.m_pages[ "https://www.mediafire.com/file/abc123/fling.dem/file" ] =
			    R"(<html><a class="input popsok" aria-label="Download file" href="https://download1234.mediafire.com/xyz/abc123/fling.dem" id="downloadButton">Download</a></html>)";
			web.m_pages[ "https://download1234.mediafire.com/xyz/abc123/fling.dem" ] = coop_demo( "mp_coop_fling_3",
			                                                                                      1 );
		}

		// a run whose comment links every kind of page on the fake web.
		speedrun::run_t linked_run( ) {
			speedrun::run_t run;
			run.m_id = "yow3q00z";
			run.m_comment =
			    std::string{ "Blue: https://drive.google.com/file/d/" } + file_id +
			    "/view and https://drive.google.com/file/d/" + big_id +
			    "/view\nOrange: https://drive.google.com/drive/folders/" + folder_id +
			    " https://www.dropbox.com/s/evil/run.zip?dl=0 https://www.dropbox.com/s/r/run.rar?dl=0 "
			    "https://www.mediafire.com/file/abc123/fling.dem/file https://example.com/run.zip https://youtu.be/x";

			return run;
		}

		// are the six demos in the game's order, each with its map and robot from the demo?
		bool in_game_order( const result_t& result ) {
			const char* maps[]{ "mp_coop_start", "mp_coop_lobby_3", "mp_coop_lobby_3",
			                    "mp_coop_doors", "mp_coop_doors",   "mp_coop_fling_3" };

			for( std::size_t index = 0; index < 6; ++index ) {
				if( result.m_demos[ index ].m_map != maps[ index ] || result.m_demos[ index ].m_robot == robot_t::none )
					return false;
			}

			return result.m_demos[ 0 ].m_robot == robot_t::blue && result.m_demos[ 5 ].m_robot == robot_t::orange &&
			       result.m_demos[ 1 ].m_name != result.m_demos[ 2 ].m_name;
		}

		bool test_fetch_run( ) {
			// the fake web, and the run that links it.
			TempFolder folder{ "run_demos" };
			fake_web_t web;
			run_web( web );
			const speedrun::run_t run = linked_run( );
			options_t             options;
			options.m_user_data         = folder.path( );
			options.m_user_agent        = "P2SR-Client/test";
			options.m_transport         = fake_transport;
			options.m_transport_context = &web;

			// some of it comes: six demos.
			result_t result;

			if( !fetch( run, options, result ) || result.m_status != status_t::partial || result.m_demos.size( ) != 6 )
				return false;

			if( !in_game_order( result ) )
				return false;

			// what couldn't be fetched says why; the .rar files, the unknown
			// site and the .txt were never asked for.
			if( !reports( result, "drive/folders", ".rar" ) || !reports( result, "run.rar", ".rar" ) ||
			    !reports( result, "evil", "outside" ) || !reports( result, "example.com", "aren't downloaded" ) ||
			    result.m_problems.size( ) != 4 )
				return false;

			if( asked_for( web, "example.com" ) || asked_for( web, rar_id ) || asked_for( web, "run.rar" ) ||
			    asked_for( web, text_id ) || asked_for( web, "youtu" ) )
				return false;

			// the refused zip gave nothing, the vpk wasn't kept, and nothing
			// was written outside the run's folder.
			std::size_t files{ };
			if( !only_in( folder.path( ), result.m_folder, files ) || files != 6 )
				return false;

			// and the demos are the good ones, inside it.
			for( const run_demos::demo_t& demo : result.m_demos ) {
				if( demo.m_map == "mp_coop_paint_come_along" || demo.m_path.rfind( result.m_folder + "/", 0 ) != 0 )
					return false;
			}

			// a second fetch replaces the first.
			return fetch( run, options, result ) && result.m_demos.size( ) == 6 &&
			       only_in( folder.path( ), result.m_folder, files ) && files == 6;
		}

		bool test_fetch_limits( ) {
			// one linked file of 4 KB, with a cap of 1 KB.
			TempFolder      folder{ "run_demos" };
			fake_web_t      web;
			speedrun::run_t run;
			run.m_id                        = "zzzzzzzz";
			run.m_comment                   = std::string{ "https://drive.google.com/file/d/" } + file_id + "/view";
			web.m_pages[ drive( file_id ) ] = std::string( 4096, 'x' );

			options_t options;
			options.m_user_data         = folder.path( );
			options.m_transport         = fake_transport;
			options.m_transport_context = &web;
			options.m_max_download      = 1024;

			// over the cap: stopped, reported, nothing kept.
			result_t    result;
			std::size_t files{ };

			if( !fetch( run, options, result ) || result.m_status != status_t::none ||
			    !reports( result, file_id, "too big" ) || !only_in( folder.path( ), result.m_folder, files ) ||
			    files != 0 )
				return false;

			// a page instead of a file (a private link); a run with no links.
			web.m_pages[ drive( file_id ) ] = "<html><body>Sign in</body></html>";
			options.m_max_download          = default_max_download;

			if( !fetch( run, options, result ) || result.m_status != status_t::none ||
			    !reports( result, file_id, "private" ) )
				return false;

			run.m_comment = "PB! https://youtu.be/x";
			if( !fetch( run, options, result ) || result.m_status != status_t::none || result.m_problems.size( ) != 1 )
				return false;

			// cancelled before it starts: nothing asked.
			std::atomic_bool cancel{ true };
			run.m_comment           = std::string{ "https://drive.google.com/file/d/" } + file_id + "/view";
			options.m_cancel        = &cancel;
			const std::size_t asked = web.m_asked.size( );

			if( !fetch( run, options, result ) || result.m_status != status_t::cancelled ||
			    web.m_asked.size( ) != asked )
				return false;

			// a bad run id or no user data folder: it doesn't start.
			run.m_id = "../x";
			options_t none;

			return !fetch( run, options, result ) && !fetch( speedrun::run_t{ }, none, result ) &&
			       run_folder( folder.path( ), "a/b" ).empty( );
		}

		// what the progress callback saw, and the file count it stops at.
		struct seen_t {
			std::vector< std::uint64_t > m_done;
			std::uint64_t                m_stop_at{ };
		};

		bool see_progress( void* context, std::uint64_t received, std::uint64_t total ) {
			auto& seen = *static_cast< seen_t* >( context );
			seen.m_done.push_back( received * 100 + total );

			return received != seen.m_stop_at;
		}

		// a folder of many files: downloaded side by side, kept in the
		// folder's order, the progress counting files; a progress that says
		// stop cancels the rest.
		bool test_fetch_folder( ) {
			TempFolder                                           folder{ "run_demos" };
			fake_web_t                                           web;
			std::vector< std::pair< std::string, std::string > > files;

			// twenty files of one name, the robots taking turns.
			for( int index = 0; index < 20; ++index ) {
				const std::string id = "1folderfile" + std::to_string( 100 + index );
				files.push_back( { id, "coop.dem" } );
				web.m_pages[ drive( id.c_str( ) ) ] = coop_demo( "mp_coop_doors",
				                                                 static_cast< std::uint32_t >( index % 2 ) );
			}

			web.m_pages[ drive_folder_url( folder_id ) ] = folder_view( files, { } );

			speedrun::run_t run;
			run.m_id      = "yow3q00z";
			run.m_comment = std::string{ "https://drive.google.com/drive/folders/" } + folder_id;
			seen_t    seen;
			options_t options;
			options.m_user_data         = folder.path( );
			options.m_transport         = fake_transport;
			options.m_transport_context = &web;
			options.m_progress          = see_progress;
			options.m_progress_context  = &seen;

			// all twenty come, and the progress counts them one by one.
			result_t result;

			if( !fetch( run, options, result ) || result.m_status != status_t::ok || result.m_demos.size( ) != 20 ||
			    seen.m_done.size( ) != 20 )
				return false;

			for( std::size_t index = 0; index < 20; ++index ) {
				if( seen.m_done[ index ] != ( index + 1 ) * 100 + 20 )
					return false;
			}

			// one name twice over: the copies are numbered in the folder's
			// order, which alternates the robots.
			for( const run_demos::demo_t& demo : result.m_demos ) {
				std::uint32_t copy = 1;

				if( demo.m_name != "coop.dem" )
					copy = static_cast< std::uint32_t >( std::stoul( demo.m_name.substr( 6 ) ) );

				if( demo.m_robot != ( copy % 2 ? robot_t::blue : robot_t::orange ) )
					return false;
			}

			// a progress that says stop on the third cancels the rest.
			seen.m_done.clear( );
			seen.m_stop_at = 3;

			return fetch( run, options, result ) && result.m_status == status_t::cancelled && seen.m_done.size( ) == 3;
		}

		// --- the ordered pool ---

		struct pool_test_t {
			std::size_t                m_count{ 16 };
			std::size_t                m_fail{ ~std::size_t{} };  // the job whose work fails
			std::size_t                m_stop{ ~std::size_t{} };  // the job whose done says stop
			std::atomic< std::size_t > m_running{ }, m_most{ }, m_started{ };
			std::vector< std::size_t > m_done;
		};

		bool pool_work( void* context, std::size_t index ) {
			// count who is running, and keep the most there were.
			auto&             test    = *static_cast< pool_test_t* >( context );
			const std::size_t running = ++test.m_running;
			++test.m_started;

			for( std::size_t most = test.m_most;
			     running > most && !test.m_most.compare_exchange_weak( most, running ); ) {
			}

			// the early jobs finish last.
			std::this_thread::sleep_for( std::chrono::milliseconds( ( test.m_count - index ) % 5 ) );
			--test.m_running;

			return index != test.m_fail;
		}

		bool pool_done( void* context, std::size_t index ) {
			auto& test = *static_cast< pool_test_t* >( context );
			test.m_done.push_back( index );

			return index != test.m_stop;
		}

		bool done_in_order( const pool_test_t& test, std::size_t count ) {
			if( test.m_done.size( ) != count )
				return false;

			for( std::size_t index = 0; index < count; ++index ) {
				if( test.m_done[ index ] != index )
					return false;
			}

			return true;
		}

		bool test_pool( ) {
			// every job, done in order, never more than width at once.
			pool_test_t all;

			if( !run_ordered( all.m_count, 4, pool_work, pool_done, &all ) || !done_in_order( all, 16 ) ||
			    all.m_most > 4 || all.m_started != 16 )
				return false;

			// a failed job: the ones before it done, it and later ones not,
			// nothing started past the window.
			pool_test_t failed;
			failed.m_fail = 5;

			if( run_ordered( failed.m_count, 4, pool_work, pool_done, &failed ) || !done_in_order( failed, 5 ) ||
			    failed.m_started > 5 + 4 )
				return false;

			// done says stop (a cancel): the same.
			pool_test_t stopped;
			stopped.m_stop = 2;

			if( run_ordered( stopped.m_count, 4, pool_work, pool_done, &stopped ) || !done_in_order( stopped, 3 ) ||
			    stopped.m_started > 2 + 4 )
				return false;

			// nothing to do, or one thread.
			pool_test_t none, one;
			return run_ordered( 0, 4, pool_work, pool_done, &none ) && none.m_done.empty( ) &&
			       run_ordered( one.m_count, 1, pool_work, pool_done, &one ) && done_in_order( one, 16 ) &&
			       one.m_most == 1;
		}

		bool same_names( const std::vector< run_demos::demo_t >& demos, const std::vector< const char* >& names ) {
			if( demos.size( ) != names.size( ) )
				return false;

			for( std::size_t index = 0; index < names.size( ); ++index ) {
				if( demos[ index ].m_name != names[ index ] )
					return false;
			}

			return true;
		}

		// sar_autorecord's base demo comes first, then _2 ... _10 as numbers, and a map may be played twice in a row.
		bool sorts_single_run( ) {
			std::vector< run_demos::demo_t > single{
			    { "", "fullgame_54-53-250_10.dem", "sp_a2_intro", robot_t::none },
			    { "", "fullgame_54-53-250_2.dem", "sp_a1_intro2", robot_t::none },
			    { "", "fullgame_54-53-250_7.dem", "sp_a1_intro6", robot_t::none },
			    { "", "fullgame_54-53-250.dem", "sp_a1_intro1", robot_t::none },
			    { "", "fullgame_54-53-250_6.dem", "sp_a1_intro6", robot_t::none },
			    { "", "fullgame_54-53-250_100.dem", "sp_a4_finale4", robot_t::none },
			    { "", "fullgame_54-53-250_9.dem", "sp_a1_wakeup", robot_t::none },
			};

			sort_demos( single );

			return same_names( single,
			                   { "fullgame_54-53-250.dem", "fullgame_54-53-250_2.dem", "fullgame_54-53-250_6.dem",
			                     "fullgame_54-53-250_7.dem", "fullgame_54-53-250_9.dem", "fullgame_54-53-250_10.dem",
			                     "fullgame_54-53-250_100.dem" } );
		}

		// both robots' folders in one download: hub visits stay between their courses, each level blue then orange.
		bool sorts_coop_run( ) {
			std::vector< run_demos::demo_t > coop{
			    { "", "coop_21 (2).dem", "mp_coop_lobby_3", robot_t::orange },
			    { "", "coop_11.dem", "mp_coop_lobby_3", robot_t::blue },
			    { "", "coop_2.dem", "mp_coop_lobby_3", robot_t::blue },
			    { "", "coop_3.dem", "mp_coop_wall_intro", robot_t::blue },
			    { "", "coop (2).dem", "mp_coop_start", robot_t::orange },
			    { "", "coop.dem", "mp_coop_start", robot_t::blue },
			    { "", "coop_12.dem", "mp_coop_tbeam_redirect", robot_t::blue },
			    { "", "coop_21.dem", "mp_coop_lobby_3", robot_t::blue },
			    { "", "coop_10.dem", "mp_coop_wall_5", robot_t::blue },
			};

			sort_demos( coop );

			return same_names( coop, { "coop.dem", "coop (2).dem", "coop_2.dem", "coop_3.dem", "coop_10.dem",
			                           "coop_11.dem", "coop_12.dem", "coop_21.dem", "coop_21 (2).dem" } );
		}

		// the client's own run names number from the front.
		bool sorts_client_names( ) {
			std::vector< run_demos::demo_t > client{
			    { "", "03_mp_coop_lobby_3.dem", "mp_coop_lobby_3", robot_t::blue },
			    { "", "10_mp_coop_lobby_3.dem", "mp_coop_lobby_3", robot_t::blue },
			    { "", "01_mp_coop_start.dem", "mp_coop_start", robot_t::blue },
			    { "", "04_mp_coop_doors.dem", "mp_coop_doors", robot_t::blue },
			};

			sort_demos( client );

			return same_names( client, { "01_mp_coop_start.dem", "03_mp_coop_lobby_3.dem", "04_mp_coop_doors.dem",
			                             "10_mp_coop_lobby_3.dem" } );
		}

		// names that say nothing of the order go by the maps' place in the game.
		bool sorts_by_map( ) {
			std::vector< run_demos::demo_t > named{
			    { "", "doors.dem", "mp_coop_doors", robot_t::blue },
			    { "", "y.dem", "unknown_map", robot_t::blue },
			    { "", "start.dem", "mp_coop_start", robot_t::orange },
			};

			sort_demos( named );
			return same_names( named, { "start.dem", "doors.dem", "y.dem" } );
		}

		bool test_sort( ) {
			return sorts_single_run( ) && sorts_coop_run( ) && sorts_client_names( ) && sorts_by_map( );
		}

		const test_t tests[]{
		    { "run demos links", test_links },         { "run demos fetch", test_fetch_run },
		    { "run demos limits", test_fetch_limits }, { "run demos folder", test_fetch_folder },
		    { "run demos pool", test_pool },           { "run demos sort", test_sort },
		};
	}

	test_table_t run_demos_tests( ) noexcept {
		return make_table( tests );
	}
}
