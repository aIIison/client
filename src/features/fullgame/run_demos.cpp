#include "run_demos.h"

#include "demo_files/demo_robot_track.h"
#include "demos/demos.h"
#include "files.h"
#include "game_maps.h"
#include "http_body.h"
#include "ordered_pool.h"
#include "zip.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::run_demos {
	namespace {
		namespace fs = std::filesystem;

		// connecting, and the longest stall of a transfer.
		constexpr std::uint32_t request_timeout_ms{ 30000 };

		// a demo bigger than this isn't one a run has.
		constexpr std::uint32_t max_demo{ 64 * 1024 * 1024 };

		// a Drive folder's sub folders ("blue", "orange") are followed this deep.
		constexpr int max_folder_depth{ 3 };

		// how many demos one run may bring; a full coop run has about 120.
		constexpr std::size_t max_demos{ 2000 };

		// a Drive folder's files downloading at once: Drive answers each in
		// about half a second, so one at a time a 300 demo run took minutes.
		// each one waiting holds its file in memory.
		constexpr std::size_t folder_downloads{ 6 };

		std::string path_text( const fs::path& path ) {
			const auto text = path.generic_u8string( );
			return { text.begin( ), text.end( ) };
		}

		std::string lower( std::string text ) {
			for( char& character : text ) {
				if( character >= 'A' && character <= 'Z' )
					character = static_cast< char >( character - 'A' + 'a' );
			}

			return text;
		}

		bool has_extension( const std::string& name, const char* extension ) {
			const std::string low  = lower( name );
			const std::size_t size = std::strlen( extension );

			return low.size( ) > size && low.compare( low.size( ) - size, size, extension ) == 0;
		}

		bool starts_with( const std::string& text, const char* head, std::size_t size ) {
			return text.size( ) >= size && std::memcmp( text.data( ), head, size ) == 0;
		}

		// what a download is, from its first bytes.
		enum class kind_t : std::uint8_t {
			demo,
			zip,
			rar,
			seven_zip,
			page,
			other
		};

		kind_t sniff( const std::string& body ) {
			if( starts_with( body, demos::demo_magic, sizeof( demos::demo_magic ) ) )
				return kind_t::demo;

			if( zip::looks_like_zip( body.data( ), body.size( ) ) )
				return kind_t::zip;

			if( starts_with( body, "Rar!\x1a\x07", 6 ) )
				return kind_t::rar;

			if( starts_with( body, "7z\xbc\xaf\x27\x1c", 6 ) )
				return kind_t::seven_zip;

			const std::size_t first = body.find_first_not_of( " \t\r\n" );
			if( first != std::string::npos && body[ first ] == '<' )
				return kind_t::page;

			return kind_t::other;
		}

		// the reason for an archive the client doesn't open.
		const char* archive_reason( const std::string& name, kind_t kind ) {
			if( kind == kind_t::rar || has_extension( name, ".rar" ) )
				return "Demos in a .rar: extract them and import the folder";

			if( kind == kind_t::seven_zip || has_extension( name, ".7z" ) )
				return "Demos in a .7z: extract them and import the folder";

			return nullptr;
		}

		// a file name safe in the run's folder: the last part of a path,
		// letters, digits and ._-() kept, the rest '_'.
		std::string safe_name( const std::string& path ) {
			const std::size_t slash = path.find_last_of( "/\\" );
			std::string       name  = path.substr( slash == std::string::npos ? 0 : slash + 1 );
			for( char& character : name ) {
				const bool alnum = ( character >= 'a' && character <= 'z' ) ||
				                   ( character >= 'A' && character <= 'Z' ) || ( character >= '0' && character <= '9' );
				if( !alnum && !std::strchr( "._-()", character ) )
					character = '_';
			}
			while( !name.empty( ) && name[ 0 ] == '.' )
				name.erase( 0, 1 );

			if( name.size( ) > 120 )
				name = name.substr( name.size( ) - 120 );

			if( !has_extension( name, ".dem" ) )
				name += ".dem";

			return name;
		}

		// the few HTML entities a Drive page writes in a name.
		std::string html_text( std::string text ) {
			const std::pair< const char*, const char* > entities[]{
			    { "&amp;", "&" }, { "&#39;", "'" }, { "&quot;", "\"" }, { "&lt;", "<" }, { "&gt;", ">" } };

			for( const auto& [ entity, plain ] : entities ) {
				std::size_t at = 0;
				while( ( at = text.find( entity, at ) ) != std::string::npos ) {
					text.replace( at, std::strlen( entity ), plain );
					at += std::strlen( plain );
				}
			}

			return text;
		}

		// the text between head and the next tail after it, from at.
		std::string between( const std::string& text, std::size_t at, const char* head, const char* tail ) {
			const std::size_t start = text.find( head, at );
			if( start == std::string::npos )
				return { };

			const std::size_t from = start + std::strlen( head );
			const std::size_t end  = text.find( tail, from );

			return end == std::string::npos ? std::string{ } : text.substr( from, end - from );
		}

		enum class got_t : std::uint8_t {
			ok,
			too_big,
			failed,
			cancelled
		};

		class Fetcher {
		public:
			Fetcher( const options_t& options, std::string folder, result_t& result )
			    : m_options( options ), m_folder( std::move( folder ) ), m_result( result ) {
			}

			void link( const link_t& link ) {
				switch( link.m_host ) {
				case host_t::drive_file:
					drive_file( link.m_url, link.m_id );
					break;
				case host_t::drive_folder:
					drive_folder( link.m_url, link.m_id );
					break;
				case host_t::dropbox:
					dropbox( link.m_url );
					break;
				case host_t::mediafire:
					mediafire( link.m_url );
					break;
				case host_t::video:
					break;
				case host_t::unknown:
					problem( link.m_url, "Demos on this site aren't downloaded: download them and import the folder" );
					break;
				}
			}

			bool cancelled( ) const noexcept {
				return m_cancelled.load( std::memory_order_relaxed ) ||
				       ( m_options.m_cancel && m_options.m_cancel->load( std::memory_order_relaxed ) );
			}

		private:
			void problem( const std::string& link, const char* reason ) {
				for( const problem_t& known : m_result.m_problems ) {
					if( known.m_link == link && known.m_reason == reason )
						return;
				}

				m_result.m_problems.push_back( { link, reason } );
			}

			got_t get( const std::string& url, std::string& body ) {
				if( cancelled( ) )
					return got_t::cancelled;

				http_body_t        received{ static_cast< std::size_t >( m_options.m_max_download ) };
				os::http_request_t request{ };
				request.m_url              = url.c_str( );
				request.m_user_agent       = m_options.m_user_agent ? m_options.m_user_agent : "";
				request.m_timeout_ms       = request_timeout_ms;
				request.m_sink             = http_body_sink;
				request.m_sink_context     = &received;
				request.m_progress         = m_counting_files ? nullptr : m_options.m_progress;
				request.m_progress_context = m_options.m_progress_context;
				request.m_cancel           = m_options.m_cancel;

				const os::http_response_t response =
				    m_options.m_transport ? m_options.m_transport( m_options.m_transport_context, request )
				                          : os::http_get( request );

				if( received.m_too_big )
					return got_t::too_big;

				if( response.m_status == os::http_status_t::cancelled ) {
					m_cancelled = true;
					return got_t::cancelled;
				}

				if( response.m_status != os::http_status_t::ok )
					return got_t::failed;

				body = std::move( received.m_text );
				return got_t::ok;
			}

			// why a download didn't come, in the player's words; null when it
			// was cancelled.
			static const char* missed_reason( got_t got ) {
				if( got == got_t::too_big )
					return "The download is too big to open here: download it and import the folder";

				if( got == got_t::failed )
					return "The download didn't come: the link may be gone or private";

				return nullptr;
			}

			void missed( const std::string& link, got_t got ) {
				if( const char* reason = missed_reason( got ) )
					problem( link, reason );
			}

			// a downloaded file: a demo or a zip of demos is kept.
			void take( const std::string& link, const std::string& name, const std::string& body ) {
				const kind_t kind = sniff( body );
				if( const char* reason = archive_reason( name, kind ) ) {
					problem( link, reason );
					return;
				}

				if( kind == kind_t::demo ) {
					save( name, body );
					return;
				}

				if( kind == kind_t::zip ) {
					unzip( link, body );
					return;
				}

				problem( link, kind == kind_t::page ? "The link opens a page, not a file: it may be private"
				                                    : "The download is neither a demo nor a zip" );
			}

			static bool want_demo( void*, const std::string& path ) {
				return has_extension( path, ".dem" );
			}

			static bool want_none( void*, const std::string& ) {
				return false;
			}

			void unzip( const std::string& link, const std::string& archive ) {
				// every path is checked before anything is written, so a zip
				// with one path outside its folder gives nothing at all.
				std::string problem_text;
				const auto  ignore = []( void*, const zip::entry_t& ) { return true; };
				if( !zip::read( archive, ignore, nullptr, problem_text, max_demo, &want_none ) ) {
					problem( link, problem_text.find( "outside" ) != std::string::npos
					                   ? "The zip holds a path outside its folder, so nothing was taken from it"
					                   : "The zip couldn't be read" );

					return;
				}

				const auto each = []( void* context, const zip::entry_t& entry ) {
					auto& self = *static_cast< Fetcher* >( context );

					if( !starts_with( entry.m_data, demos::demo_magic, sizeof( demos::demo_magic ) ) )
						return true;

					return self.save( entry.m_path, entry.m_data );
				};

				if( !zip::read( archive, each, this, problem_text, max_demo, &want_demo ) )
					problem( link, "The zip couldn't be read" );
			}

			// writes a demo under its own name in the run's folder; a name
			// taken already gets " (2)" and on.
			bool save( const std::string& path, const std::string& data ) {
				if( m_result.m_demos.size( ) >= max_demos )
					return false;

				const std::string name = safe_name( path );
				std::string       file = name;
				std::error_code   error;

				for( int copy = 2; fs::exists( fs::u8path( m_folder + "/" + file ), error ); ++copy )
					file = name.substr( 0, name.size( ) - 4 ) + " (" + std::to_string( copy ) + ").dem";

				const std::string target = m_folder + "/" + file;
				if( !write_file( target, data ) )
					return false;

				m_result.m_demos.push_back( { target, file, { }, robot_t::none } );
				return true;
			}

			// a Drive file's bytes, through the virus-scan page when there is
			// one; null, or why they didn't come. name is the folder's, empty
			// for a file linked alone, and becomes the file's. it touches only
			// its arguments, so several run at once.
			const char* drive_download( const std::string& id, std::string& name, std::string& body ) {
				if( const char* reason = archive_reason( name, kind_t::other ) )
					return reason;

				got_t got = get( drive_file_url( id ), body );
				if( got != got_t::ok )
					return missed_reason( got );

				// a file too big for Drive's virus scan comes as a page that
				// asks first; its form leads to the file.
				if( sniff( body ) == kind_t::page && body.find( "id=\"download-form\"" ) != std::string::npos ) {
					const std::size_t form   = body.find( "id=\"download-form\"" );
					const std::string action = between( body, form, "action=\"", "\"" );
					if( action != "https://drive.usercontent.google.com/download" )
						return "The link opens a page, not a file: it may be private";

					if( name.empty( ) )
						name = html_text( between( body, body.find( "uc-name-size" ), "\">", "</a>" ) );

					if( const char* reason = archive_reason( name, kind_t::other ) )
						return reason;

					std::string url = action + "?";

					for( const char* field : { "id", "export", "confirm", "uuid" } ) {
						const std::string value =
						    between( body, form, ( std::string{ "name=\"" } + field + "\" value=\"" ).c_str( ), "\"" );
						if( !value.empty( ) )
							url += std::string{ url.back( ) == '?' ? "" : "&" } + field + "=" + value;
					}

					got = get( url, body );
					if( got != got_t::ok )
						return missed_reason( got );
				}

				if( name.empty( ) )
					name = id;

				return nullptr;
			}

			void drive_file( const std::string& link, const std::string& id ) {
				std::string name, body;
				const char* reason = drive_download( id, name, body );

				if( cancelled( ) )
					return;

				if( reason )
					problem( link, reason );
				else
					take( link, name, body );
			}

			// a Drive folder's file: listed, then downloaded beside others.
			struct drive_entry_t {
				std::string m_id;
				std::string m_name;
				std::string m_body;
				const char* m_reason{ };
			};

			// a folder's files, sub folders and all, listed first; then
			// downloaded a few at once and taken in the folder's order. the
			// progress counts files: bytes of several files at once would jump.
			void drive_folder( const std::string& link, const std::string& id ) {
				m_counting_files = true;
				std::vector< drive_entry_t > files;
				list_drive_folder( link, id, 0, files );

				struct pool_t {
					Fetcher&                      m_self;
					const std::string&            m_link;
					std::vector< drive_entry_t >& m_files;
				} pool{ *this, link, files };
				const auto work = []( void* context, std::size_t index ) {
					auto&          pool  = *static_cast< pool_t* >( context );
					drive_entry_t& entry = pool.m_files[ index ];
					entry.m_reason       = pool.m_self.drive_download( entry.m_id, entry.m_name, entry.m_body );

					return !pool.m_self.cancelled( );
				};

				const auto done = []( void* context, std::size_t index ) {
					auto&    pool = *static_cast< pool_t* >( context );
					Fetcher& self = pool.m_self;

					drive_entry_t& entry = pool.m_files[ index ];
					if( entry.m_reason )
						self.problem( pool.m_link, entry.m_reason );
					else
						self.take( pool.m_link, entry.m_name, entry.m_body );

					entry.m_body             = { };
					const options_t& options = self.m_options;
					if( options.m_progress &&
					    !options.m_progress( options.m_progress_context, index + 1, pool.m_files.size( ) ) )
						self.m_cancelled.store( true, std::memory_order_relaxed );

					return !self.cancelled( );
				};

				if( !cancelled( ) )
					run_ordered( files.size( ), folder_downloads, work, done, &pool );

				m_counting_files = false;
			}

			// a public folder's view lists its files and folders; it is a
			// page, not an API, so anything unexpected is a problem, not a crash.
			void list_drive_folder( const std::string& link, const std::string& id, int depth,
			                        std::vector< drive_entry_t >& files ) {
				std::string page;
				const got_t got = get( drive_folder_url( id ), page );
				if( got != got_t::ok ) {
					missed( link, got );
					return;
				}

				constexpr const char entry_head[]{ "class=\"flip-entry\" id=\"entry-" };
				std::size_t          at      = page.find( entry_head );
				bool                 entries = false;
				while( at != std::string::npos && !cancelled( ) ) {
					const std::size_t start = at + sizeof( entry_head ) - 1;
					const std::size_t next  = page.find( entry_head, start );
					const std::string entry = page.substr( start, next == std::string::npos ? std::string::npos
					                                                                        : next - start );
					at                      = next;

					const std::string child = entry.substr( 0, entry.find( '"' ) );
					const std::string name  = html_text( between( entry, 0, "class=\"flip-entry-title\">", "<" ) );

					if( !drive_id( child ) )
						continue;

					entries = true;

					if( entry.find( "/drive/folders/" ) != std::string::npos ) {
						if( depth + 1 < max_folder_depth )
							list_drive_folder( link, child, depth + 1, files );
					}
					else if( has_extension( name, ".dem" ) || has_extension( name, ".zip" ) ||
					         archive_reason( name, kind_t::other ) ) {
						files.push_back( { child, name, { }, nullptr } );
					}
				}

				if( !entries && depth == 0 )
					problem( link, "The Drive folder couldn't be listed: it may be private" );
			}

			void dropbox( const std::string& link ) {
				const std::string name = url_file_name( link );
				if( const char* reason = archive_reason( name, kind_t::other ) ) {
					problem( link, reason );
					return;
				}

				std::string body;
				const got_t got = get( dropbox_url( link ), body );
				if( got != got_t::ok ) {
					missed( link, got );
					return;
				}

				take( link, name, body );
			}

			// a file's page links its download from the "Download" button.
			void mediafire( const std::string& link ) {
				std::string page;
				got_t       got = get( link, page );
				if( got != got_t::ok ) {
					missed( link, got );
					return;
				}

				// the button's own tag: its href comes before its id.
				const std::size_t button = page.find( "id=\"downloadButton\"" );
				const std::size_t tag    = button == std::string::npos ? std::string::npos : page.rfind( "<a", button );
				const std::string url    = between( page, tag == std::string::npos ? 0 : tag, "href=\"https://download",
				                                    "\"" );
				const std::string full   = "https://download" + url;

				const std::string host = full.substr( 8, full.find( '/', 8 ) - 8 );
				if( url.empty( ) || host.size( ) < 14 ||
				    host.compare( host.size( ) - 14, 14, ".mediafire.com" ) != 0 ) {
					problem( link, "The MediaFire page has no download: the file may be gone" );
					return;
				}

				const std::string name = url_file_name( full );
				if( const char* reason = archive_reason( name, kind_t::other ) ) {
					problem( link, reason );
					return;
				}

				std::string body;
				got = get( full, body );
				if( got != got_t::ok ) {
					missed( link, got );
					return;
				}

				take( link, name, body );
			}

			const options_t& m_options;
			std::string      m_folder;
			result_t&        m_result;
			std::atomic_bool m_cancelled{ };
			bool             m_counting_files{ };  // set before a folder's downloads start, read by them
		};

		std::size_t game_order( const std::string& map ) {
			const cm_map_t* maps = game_maps( );
			std::size_t     index{ };
			while( index < game_map_count && map != maps[ index ].m_file )
				++index;

			return index;
		}

		// -1, 0 or 1, comparing runs of digits as numbers.
		int natural_compare( const std::string& left, const std::string& right ) {
			std::size_t a = 0, b = 0;
			while( a < left.size( ) && b < right.size( ) ) {
				const bool digit_a = left[ a ] >= '0' && left[ a ] <= '9';
				const bool digit_b = right[ b ] >= '0' && right[ b ] <= '9';
				if( digit_a && digit_b ) {
					std::size_t end_a = a, end_b = b;
					while( end_a < left.size( ) && left[ end_a ] >= '0' && left[ end_a ] <= '9' )
						++end_a;
					while( end_b < right.size( ) && right[ end_b ] >= '0' && right[ end_b ] <= '9' )
						++end_b;

					// leading zeros aside, the longer number is the bigger.
					std::size_t start_a = a, start_b = b;
					while( start_a + 1 < end_a && left[ start_a ] == '0' )
						++start_a;
					while( start_b + 1 < end_b && right[ start_b ] == '0' )
						++start_b;

					if( end_a - start_a != end_b - start_b )
						return end_a - start_a < end_b - start_b ? -1 : 1;

					const int digits = left.compare( start_a, end_a - start_a, right, start_b, end_b - start_b );
					if( digits != 0 )
						return digits < 0 ? -1 : 1;

					a = end_a;
					b = end_b;
					continue;
				}

				const char low_a = lower( std::string( 1, left[ a ] ) )[ 0 ];
				const char low_b = lower( std::string( 1, right[ b ] ) )[ 0 ];
				if( low_a != low_b )
					return low_a < low_b ? -1 : 1;

				++a;
				++b;
			}

			return a < left.size( ) ? 1 : ( b < right.size( ) ? -1 : 0 );
		}

		// a demo's place in its recording's sequence: sar_autorecord's x, x_2
		// ... x_10 (number 1, 2 ... 10, base x) or the client's 01_map, 02_map
		// (one base for all); a copy's " (2)" from a second folder aside. a
		// name in neither form is its own base, number 1.
		void split_name( const std::string& name, std::string& base, std::uint32_t& number ) {
			std::string stem = has_extension( name, ".dem" ) ? name.substr( 0, name.size( ) - 4 ) : name;
			if( const std::size_t copy = stem.rfind( " (" );
			    copy != std::string::npos && copy > 0 && stem.back( ) == ')' )
				stem.erase( copy );

			const auto digits = []( const std::string& text, std::size_t from, std::size_t to ) {
				if( from >= to || to - from > 9 )
					return false;

				for( std::size_t at = from; at < to; ++at ) {
					if( text[ at ] < '0' || text[ at ] > '9' )
						return false;
				}

				return true;
			};

			const std::size_t lead = stem.find( '_' );
			if( lead != std::string::npos && digits( stem, 0, lead ) ) {
				base.clear( );
				number = static_cast< std::uint32_t >( std::stoul( stem.substr( 0, lead ) ) );

				return;
			}

			const std::size_t tail = stem.rfind( '_' );
			if( tail != std::string::npos && tail > 0 && digits( stem, tail + 1, stem.size( ) ) ) {
				base   = stem.substr( 0, tail );
				number = static_cast< std::uint32_t >( std::stoul( stem.substr( tail + 1 ) ) );

				return;
			}

			base   = stem;
			number = 1;
		}
	}

	std::string run_folder( const char* user_data, const std::string& run_id ) {
		if( !user_data || !user_data[ 0 ] || !speedrun::valid_id( run_id.c_str( ) ) )
			return { };

		return path_text( fs::u8path( user_data ) / "run_demos" / run_id );
	}

	bool fetch( const speedrun::run_t& run, const options_t& options, result_t& result ) {
		result                   = { };
		const std::string folder = run_folder( options.m_user_data, run.m_id );
		if( folder.empty( ) )
			return false;

		// what an earlier fetch left is replaced.
		std::error_code error;
		fs::remove_all( fs::u8path( folder ), error );
		fs::create_directories( fs::u8path( folder ), error );

		if( error || !fs::is_directory( fs::u8path( folder ), error ) )
			return false;

		result.m_folder = folder;

		const std::vector< link_t > links = find_links( run.m_comment );
		Fetcher                     fetcher{ options, folder, result };
		bool                        any = false;

		for( const link_t& link : links ) {
			if( fetcher.cancelled( ) )
				break;

			any = any || link.m_host != host_t::video;
			fetcher.link( link );
		}

		if( fetcher.cancelled( ) ) {
			result.m_status = status_t::cancelled;
			return true;
		}

		if( !any )
			result.m_problems.push_back( { { }, "The run links no demos: import a folder of them instead" } );

		// each demo's map and robot, from the demo itself.
		std::string bytes;

		for( demo_t& demo : result.m_demos ) {
			if( !read_file( demo.m_path, bytes, max_demo ) )
				continue;

			const auto*          data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			demos::demo_header_t header{ };
			if( demos::parse_header( data, bytes.size( ), header ) )
				demo.m_map = header.m_map;

			demo.m_robot = demos::recording_robot( data, bytes.size( ) ).m_robot;
		}

		sort_demos( result.m_demos );

		result.m_status = result.m_demos.empty( ) ? status_t::none
		                                          : ( result.m_problems.empty( ) ? status_t::ok : status_t::partial );

		return true;
	}

	void sort_demos( std::vector< demo_t >& demos ) {
		struct keyed_t {
			std::size_t   m_order;  // its sequence's place in the game
			std::string   m_base;
			std::uint32_t m_number;
			demo_t        m_demo;
		};

		std::vector< keyed_t > keyed;
		keyed.reserve( demos.size( ) );

		for( demo_t& demo : demos ) {
			keyed_t key{ game_order( demo.m_map ), { }, 0, std::move( demo ) };
			split_name( key.m_demo.m_name, key.m_base, key.m_number );
			keyed.push_back( std::move( key ) );
		}

		// a sequence goes where its first demo's map is: the demos after it
		// may revisit maps (the coop hub) and still come in the run's order.
		for( keyed_t& key : keyed ) {
			const keyed_t* first = &key;

			for( const keyed_t& other : keyed ) {
				if( other.m_base == key.m_base && other.m_number < first->m_number )
					first = &other;
			}

			key.m_order = game_order( first->m_demo.m_map );
		}

		std::stable_sort( keyed.begin( ), keyed.end( ), []( const keyed_t& left, const keyed_t& right ) {
			if( left.m_order != right.m_order )
				return left.m_order < right.m_order;

			if( const int bases = natural_compare( left.m_base, right.m_base ); bases != 0 )
				return bases < 0;

			if( left.m_number != right.m_number )
				return left.m_number < right.m_number;

			if( left.m_demo.m_robot != right.m_demo.m_robot )
				return static_cast< int >( left.m_demo.m_robot ) < static_cast< int >( right.m_demo.m_robot );

			return natural_compare( left.m_demo.m_name, right.m_demo.m_name ) < 0;
		} );

		for( std::size_t index = 0; index < demos.size( ); ++index )
			demos[ index ] = std::move( keyed[ index ].m_demo );
	}
}
