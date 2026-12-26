#include "sample_workshop.h"

#include "callback.h"
#include "display_format.h"
#include "http.h"
#include "render/ui_image.h"
#include "sandbox_common.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace p2sr::sandbox {
	namespace {
		using workshop::download_t;
		using workshop::list_t;
		using workshop::map_t;

		constexpr std::size_t map_count{ 4000 };
		constexpr std::size_t maps_a_page{ 50 };

		constexpr const char* first_address = "https://images.steamusercontent.com/ugc/";

		// the first maps' names: ordinary ones, and what a stranger may write.
		constexpr const char* names[]{
		    "Laser Relay Yard",
		    "Funnel Vision",
		    "Three Cubes, One Button",
		    "<b>Bold</b> &amp; {{ name }} <img src=\"x.tga\"/>",
		    "A chamber whose name goes on and on, past the column and past the card, because nobody told it to stop",
		    "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW",
		    "\xD0\x9B\xD0\xB0\xD0\xB7\xD0\xB5\xD1\x80\xD0\xBD\xD1\x8B\xD0\xB9 \xD0\xBC\xD0\xBE\xD1\x81\xD1\x82",
		    "\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBF\xE3\x83\xAB\xE3\x81\xAE\xE9\x83\xA8\xE5\xB1\x8B",
		    "two\nlines\tand a tab",
		    "",
		    "\xE2\x80\xAEturned around",
		};

		constexpr const char* first_words[]{ "Quiet", "Broken", "Hidden", "Upper", "Frozen", "Second", "Narrow" };
		constexpr const char* last_words[]{ "Bridge", "Turbine", "Relay", "Shaft", "Garden", "Loop", "Catapult", "Vault" };
		constexpr const char* authors[]{ "Chell", "Wheatley", "Rattmann", "Caroline", "<i>Cave</i> Johnson" };

		map_t make_map( std::size_t index ) {
			map_t map;
			map.m_id   = 3100000000 + index * 7;
			map.m_item = map.m_id;
			map.m_size = static_cast< std::int64_t >( 2 + index * 13 % 90 ) * 1024 * 1024;

			// past the first names, two words and a number.
			if( index < std::size( names ) ) {
				map.m_name = names[ index ];
			}
			else {
				map.m_name = std::string( first_words[ index % std::size( first_words ) ] ) + " " +
				             last_words[ index % std::size( last_words ) ] + " " + std::to_string( index );
			}

			map.m_author = authors[ index % std::size( authors ) ];

			// every ninth has no picture, and one more isn't on Steam's servers.
			if( index % 9 != 8 )
				map.m_picture = first_address + std::to_string( map.m_id ) + "/";

			if( index == 5 )
				map.m_picture = "https://example.com/picture.jpg";

			if( index % 3 == 0 )
				map.m_file = "workshop/" + std::to_string( map.m_id ) + "/map";

			map.m_subscribed = index % 4 == 0;

			return map;
		}
	}

	SampleWorkshop::SampleWorkshop( Ui& ui ) : m_ui( ui ) {
	}

	bool SampleWorkshop::start( const std::string& badge, const std::string& state ) {
		m_sample = state;

		if( m_sample != "empty" ) {
			for( std::size_t index = 0; index < map_count; ++index )
				m_maps.push_back( make_map( index ) );
		}

		workshop::page_sources_t sources{ };
		sources.m_ui            = &m_ui;
		sources.m_events        = &m_events;
		sources.m_missing       = member_callback< &SampleWorkshop::missing >;
		sources.m_ask           = member_callback< &SampleWorkshop::ask >;
		sources.m_pb            = member_callback< &SampleWorkshop::pb >;
		sources.m_read_download = member_callback< &SampleWorkshop::read_download >;
		sources.m_download      = member_callback< &SampleWorkshop::download >;
		sources.m_cancel        = member_callback< &SampleWorkshop::cancel >;
		sources.m_play          = member_callback< &SampleWorkshop::play >;
		sources.m_find_file     = member_callback< &SampleWorkshop::file >;
		sources.m_ours          = member_callback< &SampleWorkshop::ours >;
		sources.m_delete        = member_callback< &SampleWorkshop::delete_map >;
		sources.m_open_folder   = member_callback< &SampleWorkshop::open_folder >;
		sources.m_subscribe     = member_callback< &SampleWorkshop::subscribe >;
		sources.m_vote          = member_callback< &SampleWorkshop::vote >;
		sources.m_context       = this;

		if( !m_screen.install( sources ) )
			return false;

		m_screen.set_picture_transport( member_callback< &SampleWorkshop::paint_picture >, this );
		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );

		if( !m_screen.open( ) )
			return false;

		// the first map in Popular that isn't here yet.
		if( m_sample == "download" ) {
			m_screen.show_list( list_t::popular );
			m_screen.mark( 1 );
			m_screen.play( );
		}

		// the first map is the client's own, the one after it on this PC the game's.
		if( m_sample == "delete" || m_sample == "delete-game" ) {
			m_screen.show_list( list_t::on_this_pc );
			m_screen.mark( m_sample == "delete" ? 0 : 1 );
			m_screen.request_delete( );
		}

		return true;
	}

	void SampleWorkshop::frame( ) {
		// a map takes about ten seconds.
		if( m_download.m_state == download_t::state_t::running ) {
			m_download.m_received = std::min( m_download.m_received + m_download.m_total / 600, m_download.m_total );

			if( m_download.m_received == m_download.m_total ) {
				m_download.m_state = download_t::state_t::done;
				copy_text( m_download.m_file, "workshop/" + std::to_string( m_download.m_id ) + "/map" );
			}
		}

		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
	}

	// -- the page's sources --

	const char* SampleWorkshop::missing( ) {
		return m_sample == "offline" ? "Steam isn't connected." : nullptr;
	}

	bool SampleWorkshop::ask( const workshop::request_t& request ) {
		std::vector< map_t > maps;

		for( const map_t& map : m_maps ) {
			const bool subscribed = request.m_list != list_t::subscribed || map.m_subscribed;
			const bool here       = request.m_list != list_t::on_this_pc || !map.m_file.empty( );

			if( subscribed && here && contains_without_case( map.m_name.c_str( ), request.m_search ) )
				maps.push_back( map );
		}

		if( request.m_list == list_t::newest )
			std::reverse( maps.begin( ), maps.end( ) );

		// Steam's own lists come in pages.
		workshop::answer_t answer;
		answer.m_number = request.m_number;

		if( !workshop::whole_list( request.m_list ) ) {
			const std::size_t first = std::min( maps.size( ), static_cast< std::size_t >( request.m_page - 1 ) * maps_a_page );
			const std::size_t end   = std::min( maps.size( ), first + maps_a_page );

			answer.m_more = end < maps.size( );
			maps          = { maps.begin( ) + static_cast< std::ptrdiff_t >( first ),
			                  maps.begin( ) + static_cast< std::ptrdiff_t >( end ) };
		}

		answer.m_maps = std::move( maps );
		m_screen.show_answer( std::move( answer ) );

		return true;
	}

	std::int32_t SampleWorkshop::pb( const map_t& map ) {
		return map.m_id % 5 == 0 && !map.m_file.empty( ) ? static_cast< std::int32_t >( map.m_id % 7919 + 900 ) : no_time;
	}

	void SampleWorkshop::read_download( download_t& download ) {
		download = m_download;
	}

	bool SampleWorkshop::download( const map_t& map ) {
		m_download         = { };
		m_download.m_id    = map.m_id;
		m_download.m_total = map.m_size;
		m_download.m_state = download_t::state_t::running;
		copy_text( m_download.m_name, map.m_name );

		return true;
	}

	void SampleWorkshop::cancel( ) {
		m_download.m_state = download_t::state_t::none;
	}

	os::http_response_t SampleWorkshop::paint_picture( const os::http_request_t& request ) {
		constexpr std::int32_t width{ 320 };
		constexpr std::int32_t height{ 180 };

		const auto  seed = std::strtoull( request.m_url + std::strlen( first_address ), nullptr, 10 );
		std::string pixels( static_cast< std::size_t >( width * height * 4 ), '\xFF' );
		std::size_t at{ };

		// a floor under a wall, both lighter to the right.
		for( std::int32_t y = 0; y < height && m_sample != "white"; ++y ) {
			for( std::int32_t x = 0; x < width; ++x, at += 4 ) {
				const std::int32_t light = ( y > height * 2 / 3 ? 30 : 70 ) + x * 60 / width;

				for( std::uint32_t channel = 0; channel < 3; ++channel )
					pixels[ at + channel ] = static_cast< char >( light + static_cast< std::int32_t >( ( seed >> channel ) % 8 * 10 ) );
			}
		}

		const std::string file = encode_png( reinterpret_cast< const std::uint8_t* >( pixels.data( ) ), width, height,
		                                     static_cast< std::size_t >( width ) * 4 );
		request.m_sink( request.m_sink_context, file.data( ), file.size( ) );

		os::http_response_t response;
		response.m_status = os::http_status_t::ok;

		return response;
	}

	bool SampleWorkshop::play( const char* file ) {
		char text[ 200 ];
		std::snprintf( text, sizeof( text ), "The game would load %s now", file );
		m_ui.toast( text, toast_t::success );

		return true;
	}

	std::string SampleWorkshop::file( std::uint64_t id ) {
		for( const map_t& map : m_maps ) {
			if( map.m_id == id )
				return map.m_file;
		}

		return { };
	}

	// every other map on this PC, the first one among them.
	bool SampleWorkshop::ours( std::uint64_t id ) {
		return id % 2 == 0;
	}

	bool SampleWorkshop::delete_map( std::uint64_t id ) {
		std::vector< map_t > here;

		for( map_t& map : m_maps ) {
			if( map.m_id == id )
				map.m_file.clear( );

			if( !map.m_file.empty( ) )
				here.push_back( map );
		}

		m_screen.update_maps( std::move( here ) );
		m_screen.tell_deleted( true );

		return true;
	}

	bool SampleWorkshop::open_folder( std::uint64_t id ) {
		char text[ 200 ];
		std::snprintf( text, sizeof( text ), "The folder of %s would open now", file( id ).c_str( ) );
		m_ui.toast( text, toast_t::success );

		return true;
	}

	bool SampleWorkshop::subscribe( std::uint64_t item, bool subscribe ) {
		m_screen.set_subscribed( item, subscribe );

		return true;
	}

	bool SampleWorkshop::vote( std::uint64_t item, workshop::vote_t vote ) {
		m_screen.set_vote( item, vote );

		return true;
	}
}
