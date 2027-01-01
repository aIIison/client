#include "partner_sets.h"

#include "cache.h"
#include "callback.h"
#include "client.h"
#include "fullgame/ordered_pool.h"
#include "partner_segments.h"
#include "takeover/run_loader.h"
#include "version.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>
#include <utility>

// the loader owns all file, network and replay work. the session asks for a pair and takes it when ready.
namespace p2sr::partner_sets {
	namespace {
		struct entry_t {
			const segment_t*                          m_segment{ };
			const download_t*                         m_download{ };
			entry_t*                                  m_next{ };
			std::atomic< const char* >                m_problem{ };
			std::atomic_bool                          m_downloaded{ };
			std::atomic_bool                          m_ready{ };
			std::unique_ptr< takeover::loaded_run_t > m_pair;
		};

		// the runs that download at once. each one can hold an archive of some 60 MB in the game's memory, and a Drive
		// folder's files come several at once already.
		constexpr std::size_t runs_at_once{ 2 };

		const download_t* download_for( const sources_t& sources, const std::string& id ) {
			for( const auto& download : sources.m_downloads ) {
				if( download.m_run.m_id == id )
					return &download;
			}

			return nullptr;
		}
	}

	class PartnerSets::Loader {
	public:
		explicit Loader( sources_t sources ) : m_sources( std::move( sources ) ) {
		}

		~Loader( );
		bool     start( );
		state_t  state( ) const noexcept;
		entry_t* find( const char* map, std::int32_t visit ) noexcept;
		bool     download( );
		bool     read_ahead( entry_t* entry );
		bool     take( entry_t* entry, recorded_partner::replay_demo_t& blue, recorded_partner::replay_demo_t& orange );
		void     forget( );

		std::atomic_bool m_cancel{ };

	private:
		void work( );
		bool serve_level( );
		void count_missing( );
		bool needed( const download_t& download ) const;
		void fetch_missing( );
		void prepare( entry_t* first );
		void drop_others( const entry_t* first );
		void read( entry_t& entry );

		// one run of m_missing on its way.
		struct transfer_t {
			Loader*     m_loader;
			std::size_t m_index;

			bool progress( std::uint64_t received, std::uint64_t total );
		};

		bool        fetch( std::size_t index );
		bool        finish( std::size_t index );
		const char* keep_problem( const std::string& reason );

		// the list and its lookups stay at fixed addresses until the loader stops.
		sources_t               m_sources;
		std::deque< entry_t >   m_entries;
		std::string             m_folder;
		std::set< std::string > m_problems;  // under m_problems_mutex
		std::mutex              m_problems_mutex;

		// the runs of this download.
		std::vector< const download_t* > m_missing;

		// while runs download, whichever of their threads hears of its transfer first reads the level that is asked for.
		std::mutex m_reading;

		// the screen reads these without waiting for a transfer.
		std::atomic< phase_t > m_phase{ phase_t::checking };
		std::atomic_size_t     m_downloaded{ };
		std::atomic_size_t     m_runs{ };
		std::atomic_size_t     m_finished{ };
		std::atomic_uint64_t   m_bytes{ };
		std::atomic_uint64_t   m_received{ };
		std::atomic_uint64_t   m_total{ };

		// the lock covers requests and the handoff of a replay only.
		std::thread             m_thread;
		std::mutex              m_mutex;
		std::condition_variable m_wake;
		bool                    m_stop{ };
		bool                    m_fetch{ };
		bool                    m_forget{ };
		entry_t*                m_requested{ };
	};

	bool PartnerSets::Loader::start( ) {
		for( const auto& segment : m_sources.m_segments ) {
			const auto* download = download_for( m_sources, segment.m_run_id );
			if( !download || !valid_segment( segment ) || find( segment.m_map.c_str( ), segment.m_visit ) )
				return false;

			auto* previous   = m_entries.empty( ) ? nullptr : &m_entries.back( );
			auto& entry      = m_entries.emplace_back( );
			entry.m_segment  = &segment;
			entry.m_download = download;
			if( previous )
				previous->m_next = &entry;
		}

		try {
			m_thread = std::thread( &Loader::work, this );
		} catch( const std::system_error& ) {
			return false;
		}

		return true;
	}

	PartnerSets::Loader::~Loader( ) {
		if( !m_thread.joinable( ) )
			return;

		{
			const std::lock_guard lock{ m_mutex };
			m_stop   = true;
			m_cancel = true;
		}

		m_wake.notify_one( );
		m_thread.join( );
	}

	entry_t* PartnerSets::Loader::find( const char* map, std::int32_t visit ) noexcept {
		if( !map )
			return nullptr;

		for( auto& entry : m_entries ) {
			if( entry.m_segment->m_visit == visit && entry.m_segment->m_map == map )
				return &entry;
		}

		return nullptr;
	}

	state_t PartnerSets::Loader::state( ) const noexcept {
		state_t result{ };
		result.m_phase      = m_phase;
		result.m_levels     = m_entries.size( );
		result.m_downloaded = m_downloaded;
		result.m_runs       = m_runs;
		result.m_finished   = m_finished;
		result.m_bytes      = m_bytes;
		result.m_received   = m_received;
		result.m_total      = m_total;

		return result;
	}

	bool PartnerSets::Loader::download( ) {
		const std::lock_guard lock{ m_mutex };
		if( m_phase == phase_t::checking || m_phase == phase_t::downloading || !m_runs )
			return false;

		m_cancel   = false;
		m_finished = 0;
		m_phase    = phase_t::downloading;
		m_fetch    = true;
		m_wake.notify_one( );
		return true;
	}

	bool PartnerSets::Loader::read_ahead( entry_t* entry ) {
		if( !entry || !entry->m_downloaded )
			return false;

		const std::lock_guard lock{ m_mutex };
		m_requested = entry;
		m_forget    = false;

		// it is read again, so an earlier try's reason is old.
		if( !entry->m_ready )
			entry->m_problem = nullptr;

		m_wake.notify_one( );
		return true;
	}

	void PartnerSets::Loader::forget( ) {
		const std::lock_guard lock{ m_mutex };
		m_requested = nullptr;
		m_forget    = true;
		m_wake.notify_one( );
	}

	bool PartnerSets::Loader::take( entry_t* entry, recorded_partner::replay_demo_t& blue,
	                                recorded_partner::replay_demo_t& orange ) {
		if( !entry || !entry->m_ready || &blue == &orange )
			return false;

		const std::lock_guard lock{ m_mutex };
		if( !entry->m_ready )
			return false;

		std::swap( blue, entry->m_pair->m_demo );
		std::swap( orange, entry->m_pair->m_other );
		entry->m_ready = false;
		return true;
	}

	// -- on the loader --

	void PartnerSets::Loader::work( ) {
		m_folder = cache_folder( m_sources.m_user_data );
		for( auto& entry : m_entries ) {
			if( m_cancel )
				break;

			if( m_folder.empty( ) )
				entry.m_problem = "The partner folder couldn't be opened";
			else if( cached_pair( m_folder, *entry.m_segment ) ) {
				entry.m_downloaded = true;
				++m_downloaded;
			}
		}

		count_missing( );
		m_phase = phase_t::idle;

		for( ;; ) {
			std::unique_lock lock{ m_mutex };
			m_wake.wait( lock, [ this ] { return m_stop || m_fetch || m_requested || m_forget; } );
			if( m_stop )
				return;

			lock.unlock( );
			if( serve_level( ) )
				continue;

			lock.lock( );
			const bool fetches = std::exchange( m_fetch, false );
			lock.unlock( );

			if( fetches )
				fetch_missing( );
		}
	}

	// a start on an available level comes first, also in the middle of a download. false when nothing was asked, or
	// another thread is at it.
	bool PartnerSets::Loader::serve_level( ) {
		const std::unique_lock reading{ m_reading, std::try_to_lock };
		if( !reading.owns_lock( ) )
			return false;

		std::unique_lock lock{ m_mutex };
		entry_t* const   requested = std::exchange( m_requested, nullptr );
		const bool       forgets   = std::exchange( m_forget, false );
		lock.unlock( );

		if( forgets )
			drop_others( nullptr );
		else if( requested )
			prepare( requested );

		return forgets || requested;
	}

	bool PartnerSets::Loader::needed( const download_t& download ) const {
		for( const auto& entry : m_entries ) {
			if( entry.m_download == &download && !entry.m_downloaded )
				return true;
		}

		return false;
	}

	void PartnerSets::Loader::count_missing( ) {
		std::size_t   count{ };
		std::uint64_t bytes{ };

		for( const auto& download : m_sources.m_downloads ) {
			if( needed( download ) ) {
				++count;
				bytes += download.m_bytes;
			}
		}

		m_runs  = count;
		m_bytes = bytes;
	}

	void PartnerSets::Loader::fetch_missing( ) {
		m_folder = cache_folder( m_sources.m_user_data );
		m_missing.clear( );

		for( const auto& download : m_sources.m_downloads ) {
			if( needed( download ) )
				m_missing.push_back( &download );
		}

		if( !m_cancel )
			run_demos::run_ordered( m_missing.size( ), runs_at_once, member_callback< &Loader::fetch >,
			                        member_callback< &Loader::finish >, this );

		// a cancelled run leaves its progress, which the next download would show until its first bytes come.
		m_received = 0;
		m_total    = 0;

		count_missing( );
		m_phase = m_cancel ? phase_t::cancelled : phase_t::idle;
	}

	// on the loader again, in the list's order. from the count on the next run's progress shows.
	bool PartnerSets::Loader::finish( std::size_t ) {
		m_received = 0;
		m_total    = 0;
		++m_finished;
		serve_level( );

		return !m_cancel;
	}

	// -- on a thread of its own for each run --

	// only the first run that isn't finished shows, so the percentage moves as if they came one at a time.
	bool PartnerSets::Loader::transfer_t::progress( std::uint64_t received, std::uint64_t total ) {
		if( m_index == m_loader->m_finished ) {
			m_loader->m_received = received;
			m_loader->m_total    = total;
		}

		m_loader->serve_level( );

		return !m_loader->m_cancel;
	}

	// false when it was cancelled.
	bool PartnerSets::Loader::fetch( std::size_t index ) {
		const download_t&    download = *m_missing[ index ];
		transfer_t           transfer{ this, index };
		DownloadFolder       staging{ m_folder, download.m_run.m_id };
		run_demos::options_t options{ };
		options.m_user_data         = staging.m_path.c_str( );
		options.m_user_agent        = user_agent( );
		options.m_transport         = m_sources.m_transport;
		options.m_transport_context = m_sources.m_transport_context;
		options.m_cancel            = &m_cancel;
		options.m_progress          = member_callback< &transfer_t::progress >;
		options.m_progress_context  = &transfer;

		auto&      result  = staging.m_result;
		const bool started = !staging.m_path.empty( ) && run_demos::fetch( download.m_run, options, result );
		if( result.m_status == run_demos::status_t::cancelled ) {
			m_cancel = true;
			return false;
		}

		const char* problem = "The partner folder couldn't be opened";
		if( !result.m_problems.empty( ) )
			problem = keep_problem( result.m_problems.front( ).m_reason );
		else if( started )
			problem = "One of this level's demos is missing or couldn't be saved";

		for( auto& entry : m_entries ) {
			if( entry.m_download != &download || entry.m_downloaded || m_cancel )
				continue;

			if( !started || !staging.keep( m_folder, *entry.m_segment, robot_t::blue ) ||
			    !staging.keep( m_folder, *entry.m_segment, robot_t::orange ) ) {
				entry.m_problem = problem;
				continue;
			}

			entry.m_problem    = nullptr;
			entry.m_downloaded = true;
			++m_downloaded;
		}

		return !m_cancel;
	}

	// the reason as the screen can show it from now on.
	const char* PartnerSets::Loader::keep_problem( const std::string& reason ) {
		const std::lock_guard lock{ m_problems_mutex };
		return m_problems.insert( reason ).first->c_str( );
	}

	// -- read ahead --

	// every pair but this level's and the next one's; null for none.
	void PartnerSets::Loader::drop_others( const entry_t* first ) {
		const entry_t* const next = first ? first->m_next : nullptr;

		for( auto& entry : m_entries ) {
			if( &entry == first || &entry == next || !entry.m_pair )
				continue;

			// release the replay after the handoff lock is free.
			std::unique_ptr< takeover::loaded_run_t > old;
			const std::lock_guard                     lock{ m_mutex };
			entry.m_ready = false;
			old           = std::move( entry.m_pair );
		}
	}

	void PartnerSets::Loader::prepare( entry_t* first ) {
		// keep two levels in memory, including across the two loads of Hub 5.
		drop_others( first );

		read( *first );
		if( first->m_next )
			read( *first->m_next );
	}

	void PartnerSets::Loader::read( entry_t& entry ) {
		if( !entry.m_downloaded || entry.m_ready )
			return;

		const auto&          segment = *entry.m_segment;
		const std::string    base    = m_folder + "/" + segment.m_run_id + "/";
		takeover::run_file_t file{ };
		file.m_map               = segment.m_map;
		file.m_user_data         = m_sources.m_user_data;
		file.m_files.m_path      = base + segment.m_blue;
		file.m_files.m_other     = base + segment.m_orange;
		file.m_files.m_game_root = m_sources.m_game_root ? m_sources.m_game_root( ) : std::string{ };
		file.m_files.m_ticks     = segment.m_ticks;
		file.m_robots.m_both     = true;

		// a full run's partner goes back in its run, also on foot.
		file.m_files.m_ways = true;

		auto        pair    = std::make_unique< takeover::loaded_run_t >( );
		const char* problem = takeover::read_run( file, *pair );
		if( !problem && ( pair->m_demo.m_robot != robot_t::blue || pair->m_other.m_robot != robot_t::orange ) )
			problem = "The demos aren't a Blue and Orange pair";

		entry.m_problem = problem;
		if( !problem ) {
			entry.m_pair  = std::move( pair );
			entry.m_ready = true;
		}
	}

	// -- the session and screen --

	PartnerSets::PartnerSets( ) : SelfAdding{ "partner_sets", stage_t::run } {
	}

	PartnerSets::~PartnerSets( ) = default;

	void PartnerSets::install( ) {
		sources_t sources   = amc_sources( );
		sources.m_user_data = client( ).user_data( );
		sources.m_game_root = &Client::game_root;

		if( !install( std::move( sources ) ) )
			fail( "its list of demos is wrong, or it has no thread to read them on" );
	}

	bool PartnerSets::install( sources_t sources ) {
		remove( );

		// a build without a shipped list has no worker and makes no folders.
		if( sources.m_segments.empty( ) )
			return true;

		if( sources.m_user_data.empty( ) )
			return false;

		auto loader = std::make_unique< Loader >( std::move( sources ) );
		if( !loader->start( ) )
			return false;

		m_loader = std::move( loader );
		return true;
	}

	void PartnerSets::remove( ) {
		m_loader.reset( );
	}

	state_t PartnerSets::state( ) const noexcept {
		return m_loader ? m_loader->state( ) : state_t{ };
	}

	bool PartnerSets::download( ) {
		return m_loader && m_loader->download( );
	}

	void PartnerSets::cancel( ) noexcept {
		if( m_loader && m_loader->state( ).m_phase == phase_t::downloading )
			m_loader->m_cancel = true;
	}

	level_t PartnerSets::level( const char* map, std::int32_t visit ) const noexcept {
		const auto* entry = m_loader ? m_loader->find( map, visit ) : nullptr;
		if( !entry )
			return { };

		level_t result{ };
		result.m_segment    = entry->m_segment;
		result.m_run        = &entry->m_download->m_run;
		result.m_downloaded = entry->m_downloaded;
		result.m_ready      = entry->m_ready;
		result.m_problem    = entry->m_problem;

		return result;
	}

	bool PartnerSets::read_ahead( const char* map, std::int32_t visit ) {
		return m_loader && m_loader->read_ahead( m_loader->find( map, visit ) );
	}

	bool PartnerSets::take( const char* map, std::int32_t visit, recorded_partner::replay_demo_t& blue,
	                        recorded_partner::replay_demo_t& orange ) {
		return m_loader && m_loader->take( m_loader->find( map, visit ), blue, orange );
	}

	void PartnerSets::forget( ) {
		if( m_loader )
			m_loader->forget( );
	}
}
