#include "sample_workshop.h"

#include "callback.h"
#include "clock.h"
#include "display_format.h"
#include "http.h"
#include "render/ui_image.h"
#include "sandbox_common.h"
#include "text.h"
#include "workshop/map_details.h"
#include "workshop/stranger_text.h"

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

		// Steam's answers take a moment: the details, and then the comments.
		constexpr int details_frames{ 12 };
		constexpr int comments_frames{ 24 };

		constexpr std::uint64_t first_number{ 3100000000 };
		constexpr std::uint64_t number_step{ 7 };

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
			map.m_id   = first_number + index * number_step;
			map.m_item = map.m_id;
			map.m_size = static_cast< std::int64_t >( 2 + index * 13 % 90 ) * 1024 * 1024;

			// past the first names, two words and a number.
			if( index < std::size( names ) )
				map.m_name = names[ index ];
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
			map.m_coop       = index % 5 == 1 || index % 12 == 0;

			return map;
		}

		// what strangers write about their maps, with Steam's tags, and without.
		constexpr const char* descriptions[]{
		    "[h1]Laser Relay Yard[/h1]\n"
		    "Two rooms, [b]four relays[/b] and one laser that has to be in all of them at once. Nothing here needs a "
		    "[i]ninja[/i] jump or a portal while you fall: if it feels like it does, there is another way.\n\n"
		    "[img]https://example.com/picture.png[/img]\n"
		    "[h2]What is in it[/h2]\n"
		    "[list]\n[*]Lasers, relays and a single reflection cube\n[*]A light bridge you can turn around\n"
		    "[*]About [u]15 to 25 minutes[/u] for a first run\n[/list]\n"
		    "[h2]Changes[/h2]\n"
		    "[quote]v1.3: the last door can't be skipped any more. Thanks to everyone who reported it![/quote]\n"
		    "v1.2: the cube comes back when it falls into the acid.\n"
		    "v1.1: brighter lights in the second room, because half of you didn't see the panel behind the glass.\n\n\n\n\n"
		    "The music is my own. More maps are in [url=https://example.com/maps]my collection[/url]. "
		    "Please rate it, and tell me [spoiler]how long the last room took you[/spoiler].",
		    "",
		    "A short one. Get the cube, then think again.",
		    "[b]Unclosed [i]tags [url=https://example.com and [brackets] that are none",
		    "\xD0\x9C\xD0\xBE\xD1\x81\xD1\x82. \xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBF\xE3\x83\xAB",
		};

		constexpr const char* comment_texts[]{
		    "Great map! The second relay took me ages.",
		    "Is there a way back to the first room once the bridge is gone? I had to load my last save.\n\n"
		    "Everything else worked fine.",
		    "[b]18:42[/b] on my first try, 3:10 on the third",
		    "nice",
		    "\xD0\x9E\xD1\x82\xD0\xBB\xD0\xB8\xD1\x87\xD0\xBD\xD0\xB0\xD1\x8F "
		    "\xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD0\xB0",
		    "<b>{{ comment.text }}</b> &amp; https://example.com/averylongaddresswithoutanyspacesinitwhichhastobreaksomewhere"
		    "/averylongaddresswithoutanyspacesinitwhichhastobreaksomewhere",
		};

		// the lists open with the first map; its description is the longest. every third map has no comments.
		workshop::map_details_t make_details( std::uint64_t item ) {
			const auto index = static_cast< std::size_t >( ( item - first_number ) / number_step );

			workshop::map_details_t details;
			details.m_item        = item;
			details.m_description = workshop::plain_text( descriptions[ index % std::size( descriptions ) ] );
			details.m_updated     = unix_time( ) - static_cast< std::int64_t >( index % 11 * index % 900 + 3 ) * 24 * 60 * 60;
			details.m_votes_up    = static_cast< std::uint32_t >( 1204 + index * 37 % 9000 );
			details.m_votes_down  = static_cast< std::uint32_t >( 41 + index * 13 % 300 );
			details.m_subscribers = static_cast< std::int64_t >( 18342 + index * 911 % 90000 );

			return details;
		}

		workshop::map_comments_t make_comments( std::uint64_t item ) {
			const auto index = static_cast< std::size_t >( ( item - first_number ) / number_step );

			workshop::map_comments_t comments;
			comments.m_item  = item;
			comments.m_total = index % 3 == 1 ? 0 : 287;

			for( std::size_t row = 0; row < workshop::shown_comments && comments.m_total > 0; ++row ) {
				workshop::comment_t comment;
				comment.m_author  = workshop::clean_line( authors[ ( index + row ) % std::size( authors ) ], "" );
				comment.m_written = unix_time( ) - static_cast< std::int64_t >( row * row * row ) * 9 * 60 * 60;
				comment.m_text    = workshop::plain_text( comment_texts[ row % std::size( comment_texts ) ] );
				comments.m_newest.push_back( std::move( comment ) );
			}

			return comments;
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
		sources.m_read_details  = member_callback< &SampleWorkshop::read_details >;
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

		if( m_sample == "voted" ) {
			m_screen.show_list( list_t::popular );
			m_screen.mark( 2 );
			m_screen.vote( workshop::vote_t::down );
		}

		// neither a description nor comments.
		if( m_sample == "plain" ) {
			m_screen.show_list( list_t::popular );
			m_screen.mark( 1 );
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

		answer_details( );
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

			const bool players = request.m_players == workshop::players_t::any ||
			                     map.m_coop == ( request.m_players == workshop::players_t::two );

			if( subscribed && here && players && contains_without_case( map.m_name.c_str( ), request.m_search ) )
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
		constexpr std::int32_t width{ sample_picture_width };
		constexpr std::int32_t height{ sample_picture_height };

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

	void SampleWorkshop::read_details( std::uint64_t item ) {
		m_asked_item   = item;
		m_answer_frame = 0;
	}

	void SampleWorkshop::answer_details( ) {
		if( m_asked_item == 0 )
			return;

		++m_answer_frame;

		if( m_answer_frame == details_frames )
			m_screen.show_details( make_details( m_asked_item ) );

		if( m_answer_frame < comments_frames )
			return;

		m_screen.show_comments( make_comments( std::exchange( m_asked_item, 0 ) ) );
	}
}
