#include "workshop_partner.h"

#include "client.h"
#include "client/part_callbacks.h"
#include "client/run_part.h"
#include "coop_link.h"
#include "workshop/local_maps.h"
#include "workshop/workshop_finish.h"

#include <charconv>
#include <cstdio>
#include <cstring>
#include <utility>

namespace p2sr::coop {
	namespace {
		// the lines: "end <ticks> <reasons> <shown> <goes on>" and "has <number>" from the host, and the guest's answer
		// "has <number> <0 or 1>".
		constexpr const char* end_word{ "end" };
		constexpr const char* has_word{ "has" };

		// a whole number that fits, and nothing after it.
		template < typename T >
		bool read( const char* text, T& value ) noexcept {
			const char* const last    = text + std::strlen( text );
			const auto [ end, error ] = std::from_chars( text, last, value );

			return error == std::errc{ } && end == last;
		}

		bool read( const char* text, bool& value ) noexcept {
			std::int32_t number{ };
			if( !read( text, number ) || number < 0 || number > 1 )
				return false;

			value = number == 1;
			return true;
		}
	}

	WorkshopPartner::WorkshopPartner( ) : SelfAdding{ "workshop_partner", stage_t::run } {
		needs< Link >( );
	}

	// its lines go over the coop link.
	void WorkshopPartner::install( ) {
		sources_t sources{ };
		sources.m_context    = &client( );
		sources.m_tell_guest = component_callback< &Link::send_workshop >;
		sources.m_tell_host  = component_callback< &Link::ask_workshop >;
		sources.m_ended      = run_callback< &RunPart::m_workshop, &workshop::WorkshopRun::host_finished >;
		sources.m_has_map    = component_callback< &WorkshopPartner::map_here >;
		sources.m_answered   = component_callback< &workshop::FinishScreen::next_changed >;

		install( sources );
		get< Link >( ).set_workshop_listener( this );
	}

	void WorkshopPartner::remove( ) {
		get< Link >( ).set_workshop_listener( nullptr );
		m_sources = { };
	}

	bool WorkshopPartner::map_here( std::uint64_t number ) const {
		return !get< workshop::LocalMaps >( ).file_now( number ).empty( );
	}

	bool WorkshopPartner::install( const sources_t& sources ) {
		const bool sends = sources.m_tell_guest && sources.m_tell_host;
		if( !sends || !sources.m_ended || !sources.m_has_map || !sources.m_answered )
			return false;

		m_sources = sources;
		forget( );

		return true;
	}

	// -- the host --

	bool WorkshopPartner::tell_end( const workshop_end_t& end ) {
		if( !m_sources.m_tell_guest )
			return false;

		char line[ 64 ];
		std::snprintf( line, sizeof( line ), "%s %d %u %d %d", end_word, static_cast< int >( end.m_ticks ),
		               static_cast< unsigned >( end.m_not_legal ), end.m_shown ? 1 : 0, end.m_can_go_on ? 1 : 0 );

		return m_sources.m_tell_guest( m_sources.m_context, line );
	}

	partner_map_t WorkshopPartner::partner_has( std::uint64_t number ) {
		if( !m_sources.m_tell_guest || number == 0 )
			return partner_map_t::no_client;

		if( number == m_asked )
			return m_answer;

		char line[ 32 ];
		std::snprintf( line, sizeof( line ), "%s %llu", has_word, static_cast< unsigned long long >( number ) );

		if( !m_sources.m_tell_guest( m_sources.m_context, line ) )
			return partner_map_t::no_client;

		m_asked  = number;
		m_answer = partner_map_t::unknown;

		return m_answer;
	}

	bool WorkshopPartner::take_from_guest( std::int32_t count, const char* const* words ) {
		if( count != 3 || std::strcmp( words[ 0 ], has_word ) != 0 )
			return false;

		std::uint64_t number{ };
		bool          here{ };
		if( !read( words[ 1 ], number ) || !read( words[ 2 ], here ) )
			return false;

		// an answer to an older question.
		if( number == 0 || number != m_asked )
			return false;

		m_answer = here ? partner_map_t::here : partner_map_t::missing;
		m_sources.m_answered( m_sources.m_context );

		return true;
	}

	// -- the guest --

	bool WorkshopPartner::take_from_host( std::int32_t count, const char* const* words ) {
		if( count == 5 && std::strcmp( words[ 0 ], end_word ) == 0 ) {
			workshop_end_t end{ };
			const bool     attempt = read( words[ 1 ], end.m_ticks ) && read( words[ 2 ], end.m_not_legal );
			const bool     panel   = read( words[ 3 ], end.m_shown ) && read( words[ 4 ], end.m_can_go_on );
			if( !attempt || !panel || end.m_ticks < 0 )
				return false;

			m_end     = end;
			m_has_end = true;

			return true;
		}

		std::uint64_t number{ };
		if( count != 2 || std::strcmp( words[ 0 ], has_word ) != 0 || !read( words[ 1 ], number ) || number == 0 )
			return false;

		m_question = number;
		return true;
	}

	void WorkshopPartner::frame( ) {
		if( std::exchange( m_has_end, false ) )
			m_sources.m_ended( m_sources.m_context, m_end );

		const std::uint64_t number = std::exchange( m_question, 0 );
		if( number == 0 )
			return;

		char line[ 32 ];
		std::snprintf( line, sizeof( line ), "%s %llu %d", has_word, static_cast< unsigned long long >( number ),
		               m_sources.m_has_map( m_sources.m_context, number ) ? 1 : 0 );

		m_sources.m_tell_host( m_sources.m_context, line );
	}
}
