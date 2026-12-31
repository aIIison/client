#include "workshop_pictures.h"

#include "http_body.h"
#include "map_picture.h"
#include "text.h"
#include "version.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace p2sr::workshop {
	// -- one picture --

	namespace {
		// the address of a copy with no side longer than this.
		std::string copy_address( const std::string& address, std::int32_t side ) {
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
			// comes, which is too large for a row, and the box stays.
			const std::string pixels = std::to_string( side );

			return address.substr( 0, address.find_first_of( "?#" ) ) + "?imw=" + pixels + "&imh=" + pixels +
			       "&ima=fit&impolicy=Letterbox&letterbox=false";
		}
	}

	std::string small_picture( const std::string& address ) {
		return copy_address( address, Pictures::max_side );
	}

	std::string large_picture( const std::string& address ) {
		return copy_address( address, behind_width );
	}

	bool read_picture( const std::string& file, picture_sizes_t& sizes ) {
		const auto* data = reinterpret_cast< const std::uint8_t* >( file.data( ) );

		image_t picture;
		if( !decode_picture( data, file.size( ), Pictures::max_side, picture ) )
			return false;

		premultiply_alpha( picture.m_pixels.data( ), picture.m_pixels.size( ) / 4 );
		sizes.m_for_row  = scaled_to_fill( picture, Pictures::row_width, Pictures::row_height );
		sizes.m_for_card = scaled_to_fill( picture, Pictures::card_width, Pictures::card_height );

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

	void Pictures::set_own_folder( std::string folder ) {
		m_own_folder = std::move( folder );
	}

	void Pictures::request( const std::vector< wanted_t >& wanted ) {
		start( );
		++m_requests;
		m_marked = 0;

		{
			const std::lock_guard lock{ m_mutex };
			m_cancel.store( false, std::memory_order_relaxed );
			m_waiting.clear( );

			for( const wanted_t& map : wanted ) {
				want( { map.m_id, false }, small_picture( map.m_address ) );

				if( map.m_marked ) {
					m_marked = map.m_id;
					want( { map.m_id, true }, large_picture( map.m_address ) );
				}
			}
		}

		m_wake.notify_all( );
	}

	// under the mutex. the address is empty when it isn't one of Steam's.
	void Pictures::want( const copy_t& copy, std::string address ) {
		const auto known = std::find_if( m_entries.begin( ), m_entries.end( ),
		                                 [ &copy ]( const entry_t& entry ) { return entry.m_copy == copy; } );

		if( known != m_entries.end( ) ) {
			known->m_wanted = m_requests;
			return;
		}

		// a worker has it, or it is ready and waits for its frame.
		if( std::find( m_fetching.begin( ), m_fetching.end( ), copy ) != m_fetching.end( ) )
			return;

		if( !address.empty( ) )
			m_waiting.push_back( { copy, m_opening, std::move( address ) } );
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
			m_fetching.erase( std::find( m_fetching.begin( ), m_fetching.end( ), result.m_copy ) );
			m_arrived.store( !m_results.empty( ), std::memory_order_relaxed );
		}

		add( std::move( result ) );

		return true;
	}

	const Pictures::entry_t* Pictures::find( const copy_t& copy ) const noexcept {
		for( const entry_t& entry : m_entries ) {
			if( entry.m_copy == copy )
				return &entry;
		}

		return nullptr;
	}

	const char* Pictures::for_row( std::uint64_t id ) const noexcept {
		const entry_t* entry = find( { id, false } );
		return entry ? entry->m_for_row : "";
	}

	const char* Pictures::for_card( std::uint64_t id ) const noexcept {
		const entry_t* entry = find( { id, false } );
		return entry ? entry->m_for_card : "";
	}

	const char* Pictures::behind( std::uint64_t id ) const noexcept {
		const entry_t* entry = find( { id, true } );
		return entry ? entry->m_behind : "";
	}

	bool Pictures::missing( const wanted_t& map ) const {
		const entry_t* entry = find( { map.m_id, true } );
		return entry ? entry->m_behind[ 0 ] == '\0' : large_picture( map.m_address ).empty( );
	}

	// -- the UI's pictures --

	// a map without a picture gets an entry too, so it isn't asked for again.
	void Pictures::add( result_t result ) {
		entry_t entry{ };
		entry.m_copy   = result.m_copy;
		entry.m_wanted = m_requests;

		// a size that isn't there leaves its source empty.
		add_picture( std::move( result.m_sizes.m_for_row ), entry.m_for_row );
		add_picture( std::move( result.m_sizes.m_for_card ), entry.m_for_card );
		add_picture( std::move( result.m_sizes.m_behind ), entry.m_behind );

		m_entries.push_back( entry );
		free_backgrounds( );
		free_unwanted( );
	}

	// a background takes up to 8 MB, so only the marked map's stays, and what the backdrop still shows.
	void Pictures::free_backgrounds( ) {
		for( auto entry = m_entries.begin( ); entry != m_entries.end( ); ) {
			const bool shown = m_backdrop && m_backdrop->holds( entry->m_behind );

			if( !entry->m_copy.m_large || entry->m_copy.m_id == m_marked || shown ) {
				++entry;
				continue;
			}

			remove_pictures( *entry );
			entry = m_entries.erase( entry );
		}
	}

	// past the capacity, the small one that wasn't wanted for longest goes; never one of the last request.
	void Pictures::free_unwanted( ) {
		if( m_entries.size( ) <= capacity )
			return;

		auto oldest = m_entries.end( );

		for( auto entry = m_entries.begin( ); entry != m_entries.end( ); ++entry ) {
			if( entry->m_wanted == m_requests || entry->m_copy.m_large )
				continue;

			if( oldest == m_entries.end( ) || entry->m_wanted < oldest->m_wanted )
				oldest = entry;
		}

		if( oldest == m_entries.end( ) )
			return;

		remove_pictures( *oldest );
		m_entries.erase( oldest );
	}

	void Pictures::remove_pictures( const entry_t& entry ) {
		remove_picture( entry.m_for_row );
		remove_picture( entry.m_for_card );
		remove_picture( entry.m_behind );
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

		for( const entry_t& entry : m_entries )
			remove_pictures( entry );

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
			m_fetching.push_back( job.m_copy );

			// fetch it without holding the others up.
			lock.unlock( );
			result_t result{ job.m_copy, job.m_opening, {} };
			fetch( job, result.m_sizes );
			lock.lock( );

			// the page may have closed meanwhile.
			if( job.m_opening != m_opening )
				continue;

			m_results.push_back( std::move( result ) );
			m_arrived.store( true, std::memory_order_release );
		}
	}

	void Pictures::fetch( const job_t& job, picture_sizes_t& sizes ) const {
		const bool        large    = job.m_copy.m_large;
		const std::size_t max_size = large ? max_picture_size : max_file_size;
		const std::string file     = fetch_file( m_transport, m_transport_context, job.m_address, max_size, m_cancel );

		if( !large )
			read_picture( file, sizes );
		else if( read_behind( file, sizes.m_behind ) )
			replace_saved_picture( m_own_folder, job.m_copy.m_id, file );
	}

	std::string Pictures::fetch_file( transport_fn_t transport, void* context, const std::string& address,
	                                  std::size_t max_size, const std::atomic_bool& cancel ) {
		http_body_t body{ max_size };

		os::http_request_t request{ };
		request.m_url          = address.c_str( );
		request.m_user_agent   = user_agent( );
		request.m_timeout_ms   = http_timeout_ms;
		request.m_sink         = &http_body_sink;
		request.m_sink_context = &body;
		request.m_cancel       = &cancel;

		const os::http_response_t response = transport ? transport( context, request ) : os::http_get( request );
		const bool                whole    = response.m_status == os::http_status_t::ok && !body.m_too_big;

		return whole ? std::move( body.m_text ) : std::string{ };
	}
}
