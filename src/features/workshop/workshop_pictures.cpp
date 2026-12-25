#include "workshop_pictures.h"

#include "http_body.h"
#include "text.h"
#include "render/ui_images.h"
#include "version.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <utility>

namespace p2sr::workshop {
	// -- one picture --

	std::string small_picture( const std::string& address ) {
		// the servers Steam gives for a map's picture.
		constexpr const char* servers[]{
		    "https://images.steamusercontent.com/",
		    "https://steamuserimages-a.akamaihd.net/",
		};

		const bool from_steam = std::any_of( std::begin( servers ), std::end( servers ), [ &address ]( const char* server ) {
			return starts_with( address, server );
		} );

		if( !from_steam )
			return { };

		// the size, as Steam's own workshop pages ask for it. Valve doesn't document it: if it ends, the original
		// comes, which is too large, and the box stays.
		return address.substr( 0, address.find_first_of( "?#" ) ) +
		       "?imw=400&imh=400&ima=fit&impolicy=Letterbox&letterbox=false";
	}

	bool read_picture( const std::string& file, image_t& for_row, image_t& for_card ) {
		const auto* data = reinterpret_cast< const std::uint8_t* >( file.data( ) );

		image_t picture;
		if( !decode_picture( data, file.size( ), Pictures::max_side, picture ) )
			return false;

		for_row  = scaled_to_fill( picture, Pictures::row_width, Pictures::row_height );
		for_card = scaled_to_fill( picture, Pictures::card_width, Pictures::card_height );

		return true;
	}

	// -- what the page asks --

	Pictures::~Pictures( ) {
		remove( );
	}

	void Pictures::set_transport( transport_fn_t transport, void* context ) noexcept {
		m_transport         = transport;
		m_transport_context = context;
	}

	void Pictures::request( const std::vector< wanted_t >& wanted ) {
		start( );
		++m_requests;

		{
			const std::lock_guard lock{ m_mutex };
			m_cancel.store( false, std::memory_order_relaxed );
			m_waiting.clear( );

			for( const wanted_t& map : wanted ) {
				const auto known = std::find_if( m_entries.begin( ), m_entries.end( ),
				                                 [ &map ]( const entry_t& entry ) { return entry.m_id == map.m_id; } );

				if( known != m_entries.end( ) ) {
					known->m_wanted = m_requests;
					continue;
				}

				// a worker has it, or it is ready and waits for its frame.
				if( std::find( m_fetching.begin( ), m_fetching.end( ), map.m_id ) != m_fetching.end( ) )
					continue;

				// only from Steam.
				std::string address = small_picture( map.m_address );
				if( !address.empty( ) )
					m_waiting.push_back( { map.m_id, m_opening, std::move( address ) } );
			}
		}

		m_wake.notify_all( );
	}

	bool Pictures::tick( ) {
		if( !m_arrived.load( std::memory_order_acquire ) )
			return false;

		// one a frame: the UI copies it and makes its textures.
		result_t result;
		{
			const std::lock_guard lock{ m_mutex };

			result = std::move( m_results.back( ) );
			m_results.pop_back( );
			m_fetching.erase( std::find( m_fetching.begin( ), m_fetching.end( ), result.m_id ) );
			m_arrived.store( !m_results.empty( ), std::memory_order_relaxed );
		}

		add( result );

		return true;
	}

	const Pictures::entry_t* Pictures::find( std::uint64_t id ) const noexcept {
		for( const entry_t& entry : m_entries ) {
			if( entry.m_id == id )
				return &entry;
		}

		return nullptr;
	}

	const char* Pictures::for_row( std::uint64_t id ) const noexcept {
		const entry_t* entry = find( id );
		return entry ? entry->m_for_row : "";
	}

	const char* Pictures::for_card( std::uint64_t id ) const noexcept {
		const entry_t* entry = find( id );
		return entry ? entry->m_for_card : "";
	}

	// -- the UI's pictures --

	namespace {
		// what the pictures of a map are called: numbers, so a name is never used again.
		void add_image( const image_t& image, char ( &source )[ 48 ] ) {
			static std::uint32_t serial{ };

			char name[ 32 ];
			std::snprintf( name, sizeof( name ), "workshop-%u", static_cast< unsigned >( ++serial ) );

			if( add_ui_image( name, image.m_width, image.m_height, image.m_pixels.data( ) ) )
				ui_image_source( name, source, sizeof( source ) );
		}

		void remove_image( const char* source ) {
			if( source[ 0 ] )
				remove_ui_image( without_folders( source ) );
		}
	}

	// a map without a picture gets an entry too, so it isn't asked for again.
	void Pictures::add( const result_t& result ) {
		entry_t entry{ };
		entry.m_id     = result.m_id;
		entry.m_wanted = m_requests;

		if( !result.m_for_row.m_pixels.empty( ) ) {
			add_image( result.m_for_row, entry.m_for_row );
			add_image( result.m_for_card, entry.m_for_card );
		}

		m_entries.push_back( entry );
		free_unwanted( );
	}

	// past the capacity, the one that wasn't wanted for longest goes; never one of the last request.
	void Pictures::free_unwanted( ) {
		if( m_entries.size( ) <= capacity )
			return;

		const auto oldest = std::min_element( m_entries.begin( ), m_entries.end( ),
		                                      []( const entry_t& left, const entry_t& right ) { return left.m_wanted < right.m_wanted; } );

		if( oldest->m_wanted == m_requests )
			return;

		remove_image( oldest->m_for_row );
		remove_image( oldest->m_for_card );
		m_entries.erase( oldest );
	}

	void Pictures::release( ) {
		{
			const std::lock_guard lock{ m_mutex };

			// what still runs belongs to an opening that is over.
			++m_opening;
			m_cancel.store( true, std::memory_order_relaxed );
			m_waiting.clear( );
			m_fetching.clear( );
			m_results.clear( );
			m_arrived.store( false, std::memory_order_relaxed );
		}

		for( const entry_t& entry : m_entries ) {
			remove_image( entry.m_for_row );
			remove_image( entry.m_for_card );
		}

		m_entries.clear( );
	}

	// -- the workers --

	void Pictures::start( ) {
		if( m_workers[ 0 ].joinable( ) )
			return;

		for( std::thread& worker : m_workers )
			worker = std::thread{ &Pictures::work, this };
	}

	void Pictures::remove( ) {
		release( );

		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
		}

		m_wake.notify_all( );

		for( std::thread& worker : m_workers ) {
			if( worker.joinable( ) )
				worker.join( );
		}

		m_stop = false;
	}

	void Pictures::work( ) {
		std::unique_lock lock{ m_mutex };

		while( true ) {
			m_wake.wait( lock, [ this ] { return m_stop || !m_waiting.empty( ); } );

			if( m_stop )
				return;

			// take the next one.
			const job_t job = std::move( m_waiting.front( ) );
			m_waiting.pop_front( );
			m_fetching.push_back( job.m_id );

			// fetch it without holding the others up.
			lock.unlock( );
			result_t result{ job.m_id, job.m_opening, { }, {} };
			fetch( job, result );
			lock.lock( );

			// the page may have closed meanwhile.
			if( job.m_opening != m_opening )
				continue;

			m_results.push_back( std::move( result ) );
			m_arrived.store( true, std::memory_order_release );
		}
	}

	// result keeps its empty pictures when there is none.
	void Pictures::fetch( const job_t& job, result_t& result ) const {
		http_body_t body{ max_file_size };

		os::http_request_t request{ };
		request.m_url          = job.m_address.c_str( );
		request.m_user_agent   = user_agent( );
		request.m_timeout_ms   = http_timeout_ms;
		request.m_sink         = &http_body_sink;
		request.m_sink_context = &body;
		request.m_cancel       = &m_cancel;

		const os::http_response_t response = m_transport ? m_transport( m_transport_context, request )
		                                                 : os::http_get( request );

		if( response.m_status == os::http_status_t::ok && !body.m_too_big )
			read_picture( body.m_text, result.m_for_row, result.m_for_card );
	}
}
