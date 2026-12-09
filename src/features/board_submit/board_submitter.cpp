#include "board_submit.h"

#include "board.h"
#include "board_maps.h"
#include "clock.h"
#include "cm_maps.h"
#include "display_format.h"
#include "events.h"
#include "files.h"
#include "http_body.h"
#include "leaderboard.h"
#include "shell.h"
#include "text.h"
#include "ticks.h"
#include "version.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <utility>

namespace p2sr::board_submit {
	namespace {
		namespace fs = std::filesystem;

		// the boards answer a form with a short row; anything bigger isn't theirs.
		constexpr std::size_t max_answer{ 256 * 1024 };
		// a challenge mode demo is a few MB at most.
		constexpr std::size_t max_demo{ 64 * 1024 * 1024 };
		// the finished demo moves into the demos folder on the demos' worker
		// (Demos::finish): the first try waits this long for it, in seconds,
		// and a demo that still can't be read is tried again as soon.
		constexpr std::int64_t  demo_settle{ 2 };
		constexpr std::uint32_t demo_tries{ 3 };
		constexpr std::uint32_t request_timeout_ms{ 30000 };

		std::string user_file( const std::string& folder, const char* name ) {
			return ( fs::u8path( folder ) / name ).u8string( );
		}

		os::http_response_t system_post( void*, const os::http_post_t& post ) {
			return os::http_post( post );
		}

		// "Chamber name 9.42" for the toasts and the log.
		std::string run_text( const std::string& map, std::int32_t ticks ) {
			char time[ 16 ];
			display::format_time( ticks, time, sizeof( time ) );
			const cm_map_t* chamber = find_cm_map( map.c_str( ) );

			return std::string{ chamber ? chamber->m_name : map.c_str( ) } + " " + time;
		}
	}

	BoardSubmit::~BoardSubmit( ) {
		remove( );
	}

	bool BoardSubmit::install( const sources_t& sources ) {
		remove( );
		m_sources   = sources;
		m_user_data = sources.m_user_data ? sources.m_user_data : "";
		m_state     = link_state_t::loading;
		m_hint.clear( );
		m_seen.clear( );
		m_finish_id        = 0;
		m_finish_line[ 0 ] = '\0';
		{
			const std::lock_guard lock{ m_mutex };
			m_account       = { };
			m_loaded        = false;
			m_account_dirty = false;
			m_check_key     = false;
			m_key_refused   = false;
			m_queue_dirty   = false;
			m_task_queued   = false;
			m_queue.clear( );
			m_messages.clear( );
		}
		m_busy.store( false, std::memory_order_relaxed );
		m_has_messages.store( false, std::memory_order_relaxed );
		m_next_due.store( 0, std::memory_order_relaxed );
		m_pending.store( 0, std::memory_order_relaxed );

		Config* config = sources.m_config;
		if( !config || m_user_data.empty( ) || !sources.m_leaderboard || !sources.m_events )
			return false;

		m_setting = config->find( setting_name );
		if( m_setting == invalid_setting ) {
			setting_info_t info{ };
			info.m_name        = setting_name;
			info.m_owner       = "client";
			info.m_section     = section;
			info.m_label       = "Submit runs to the boards";
			info.m_description = "Send each run that counts and beats your time on the boards, with its demo, under your linked account.";
			info.m_type        = setting_type_t::toggle;
			info.m_default     = 0.0;
			info.m_maximum     = 1.0;
			m_setting          = config->add( info );
		}
		if( m_setting == invalid_setting )
			return false;

		// the fake server only counts in a scripted test, and only on 127.0.0.1.
		m_test_url.clear( );
		if( sources.m_test_mode ) {
			setting_id_t url = config->find( test_url_setting );
			if( url == invalid_setting ) {
				setting_info_t test{ };
				test.m_name         = test_url_setting;
				test.m_owner        = "client";
				test.m_section      = section;
				test.m_label        = "Boards address (tests)";
				test.m_description  = "Where a game test's runs are submitted: its fake server on 127.0.0.1.";
				test.m_type         = setting_type_t::text;
				test.m_default_text = "";
				url                 = config->add( test );
			}
			if( url != invalid_setting && test_server( config->text( url ) ) )
				m_test_url = config->text( url );
		}

		m_installed = true;
		// the account and the queue are read on the worker.
		kick( );

		return true;
	}

	void BoardSubmit::remove( ) {
		listen( false );
		m_installed = false;
	}

	bool BoardSubmit::enabled( ) const {
		return m_installed && m_sources.m_config && m_sources.m_config->toggle( m_setting );
	}

	std::string BoardSubmit::base_url( ) const {
		if( m_sources.m_test_mode )
			return m_test_url;

		const Config* config = m_sources.m_config;
		if( !config )
			return { };

		// the key only ever goes over https outside a test.
		const setting_id_t base = config->find( base_url_setting );
		const char*        url  = base != invalid_setting ? config->text( base ) : "";

		return std::strncmp( url, "https://", 8 ) == 0 && !host_of( url ).empty( ) ? std::string{ url } : std::string{ };
	}

	const char* BoardSubmit::button_label( ) const noexcept {
		switch( m_state ) {
		case link_state_t::waiting:
			return "Paste key";
		case link_state_t::checking:
		case link_state_t::linked:
			return "Unlink";
		case link_state_t::refused:
			return "Link again";
		default:
			return "Link account";
		}
	}

	bool BoardSubmit::press( ) {
		switch( m_state ) {
		case link_state_t::waiting:
			return paste_key( );
		case link_state_t::checking:
		case link_state_t::linked:
			unlink( );
			return true;
		default:
			return open_key_page( );
		}
	}

	bool BoardSubmit::open_key_page( ) {
		if( !m_installed )
			return false;

		const std::string page = key_page_url( base_url( ).c_str( ) );
		if( page.empty( ) ) {
			say( "The boards' address isn't set, so no key can be made.", "[p2sr] board submit: no boards address to link with" );
			return false;
		}

		const bool opened = m_sources.m_open_url ? m_sources.m_open_url( m_sources.m_context, page.c_str( ) ) : os::open_url( page.c_str( ) );
		if( !opened ) {
			const std::string toast = "The browser couldn't be opened. Make your key at " + page + ", copy it, then press Paste key.";
			say( toast.c_str( ), "[p2sr] board submit: the browser couldn't be opened" );
		} else {
			say( "Make a key on the boards' page and copy it, then press Paste key in Settings.", "[p2sr] board submit: the key page is open" );
		}
		set_state( link_state_t::waiting );

		return true;
	}

	bool BoardSubmit::paste_key( ) {
		if( !m_installed )
			return false;

		std::string text;
		const bool  pasted = m_sources.m_paste ? m_sources.m_paste( m_sources.m_context, text ) : os::paste_text( text );
		if( !pasted || text.empty( ) ) {
			say( "The clipboard holds no text. Copy your key on the boards' page, then press Paste key.", "[p2sr] board submit: nothing to paste" );
			return false;
		}

		return link_text( text );
	}

	bool BoardSubmit::link_text( const std::string& text ) {
		if( !m_installed )
			return false;

		const std::string host = host_of( base_url( ).c_str( ) );
		std::string       key;
		if( host.empty( ) || !key_from_text( text, host, key ) ) {
			say( "That isn't a key. Copy the key the boards made (letters and digits only), then press Paste key.", "[p2sr] board submit: the pasted text holds no key" );
			return false;
		}

		{
			const std::lock_guard lock{ m_mutex };
			m_account       = { host, key };
			m_account_dirty = true;
			m_check_key     = true;
			m_key_refused   = false;
		}
		m_hint = key_hint( key );
		set_state( link_state_t::checking );
		kick( );

		return true;
	}

	void BoardSubmit::unlink( ) {
		if( !m_installed )
			return;

		// runs waiting for this account never go under another one.
		{
			const std::lock_guard lock{ m_mutex };
			m_account       = { };
			m_account_dirty = true;
			m_check_key     = false;
			m_key_refused   = false;
			for( entry_t& entry : m_queue ) {
				if( entry.m_state != entry_state_t::queued )
					continue;
				entry.m_state = entry_state_t::failed;
				entry.m_note  = "the account was unlinked";
				m_queue_dirty = true;
			}
		}
		for( seen_t& seen : m_seen ) {
			if( seen.m_state == entry_state_t::queued )
				seen.m_state = entry_state_t::failed;
		}
		if( m_finish_id && !m_seen.empty( ) && m_seen.back( ).m_id == m_finish_id && m_seen.back( ).m_state == entry_state_t::failed )
			set_finish_line( "Not submitted: the account was unlinked", true );
		m_hint.clear( );
		say( "Account unlinked. The key is gone from this computer; remove it on the boards to stop it working there.", "[p2sr] board submit: account unlinked" );
		set_state( link_state_t::unlinked );
		kick( );
	}

	bool BoardSubmit::row_state( setting_id_t setting, char* note, std::size_t size, bool& locked ) const {
		if( !m_installed || setting != m_setting || setting == invalid_setting )
			return false;

		// without a working key the switch only turns off.
		const bool on = enabled( );
		locked        = false;
		switch( m_state ) {
		case link_state_t::loading:
			copy_text( note, size, "" );
			break;
		case link_state_t::unlinked:
			copy_text( note, size, "No account linked: press Link account above" );
			locked = !on;
			break;
		case link_state_t::waiting:
			copy_text( note, size, "Make a key on the boards' page and copy it, then press Paste key" );
			locked = !on;
			break;
		case link_state_t::checking:
			std::snprintf( note, size, "Checking the key %s with the boards", m_hint.c_str( ) );
			break;
		case link_state_t::linked:
			std::snprintf( note, size, "Linked with the key %s", m_hint.c_str( ) );
			break;
		case link_state_t::refused:
			std::snprintf( note, size, "The boards didn't accept the key %s: make a new one and link again", m_hint.c_str( ) );
			locked = !on;
			break;
		}

		return true;
	}

	bool BoardSubmit::submit( const run_check_t& check, const run_t& run, const char*& why ) {
		why = nullptr;
		if( !m_installed )
			return false;

		run_check_t checked   = check;
		checked.m_enabled     = enabled( );
		checked.m_linked      = m_state == link_state_t::linked || m_state == link_state_t::checking;
		checked.m_test_mode   = m_sources.m_test_mode;
		checked.m_test_server = !m_test_url.empty( );
		const char* map_id    = run.m_map ? boards::board_map_id( run.m_map ) : nullptr;
		checked.m_board_map   = checked.m_board_map && map_id;
		checked.m_demo        = checked.m_demo && run.m_demo && run.m_demo[ 0 ];

		const std::int64_t score = run.m_ticks > 0 ? ticks_to_centiseconds( run.m_ticks, run.m_interval ) : 0;
		why                      = refusal( checked );
		if( !why && score <= 0 )
			why = "the time is empty";
		m_finish_id = 0;
		if( why ) {
			char line[ 96 ];
			std::snprintf( line, sizeof( line ), "Not submitted: %s", why );
			// with the setting off the panel says nothing about it.
			set_finish_line( checked.m_enabled ? line : "" );
			return false;
		}

		const std::int64_t now = this->now( );
		entry_t            entry;
		entry.m_id       = ( static_cast< std::uint64_t >( now ) << 16 ) | ( m_next_id++ & 0xFFFFu );
		entry.m_map      = run.m_map;
		entry.m_map_id   = map_id;
		entry.m_ticks    = run.m_ticks;
		entry.m_score    = score;
		entry.m_demo     = run.m_demo;
		entry.m_created  = now;
		entry.m_next_try = now + demo_settle;
		{
			const std::lock_guard lock{ m_mutex };
			m_queue.push_back( entry );
			m_queue_dirty = true;
		}
		if( m_seen.size( ) >= max_kept * 2 && m_seen.front( ).m_state != entry_state_t::queued )
			m_seen.erase( m_seen.begin( ) );
		m_seen.push_back( { entry.m_id, entry.m_map, entry.m_ticks, entry_state_t::queued } );
		m_finish_id = entry.m_id;
		set_finish_line( "Sending to the boards" );
		if( m_sources.m_log ) {
			const std::string line = "[p2sr] board submit: " + run_text( entry.m_map, entry.m_ticks ) + " queued";
			m_sources.m_log( m_sources.m_context, line.c_str( ) );
		}
		kick( );

		return true;
	}

	const char* BoardSubmit::history_label( const char* map, std::int32_t ticks ) const noexcept {
		if( !map )
			return nullptr;

		for( auto seen = m_seen.rbegin( ); seen != m_seen.rend( ); ++seen ) {
			if( seen->m_ticks != ticks || seen->m_map != map )
				continue;
			switch( seen->m_state ) {
			case entry_state_t::queued:
				return "sending";
			case entry_state_t::submitted:
				return "submitted";
			case entry_state_t::rejected:
			case entry_state_t::failed:
				return "not sent";
			default:
				return nullptr;
			}
		}

		return nullptr;
	}

	std::size_t BoardSubmit::waiting( ) const noexcept {
		std::size_t count = 0;
		for( const seen_t& seen : m_seen )
			count += seen.m_state == entry_state_t::queued;

		return count;
	}

	// ---- the game thread's side ----------------------------------------------------

	void BoardSubmit::kick( ) {
		if( !m_installed || !m_sources.m_leaderboard )
			return;

		const std::string base = base_url( );
		bool              start{ };
		{
			const std::lock_guard lock{ m_mutex };
			m_base = base;
			start  = !m_task_queued;
			if( start )
				m_task_queued = true;
		}
		if( start ) {
			m_busy.store( true, std::memory_order_relaxed );
			if( !m_sources.m_leaderboard->run_task( &work, this ) ) {
				const std::lock_guard lock{ m_mutex };
				m_task_queued = false;
				m_busy.store( false, std::memory_order_relaxed );
			}
		}
		listen( true );
	}

	void BoardSubmit::listen( bool on ) {
		if( on == m_listening || !m_sources.m_events )
			return;

		if( on )
			m_listening = m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		else {
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
			m_listening = false;
		}
	}

	// while nothing is sent or waits, no frame reaches this.
	void BoardSubmit::on_frame( void* context, const frame_event_t& event ) {
		auto& self = *static_cast< BoardSubmit* >( context );
		if( self.m_has_messages.load( std::memory_order_acquire ) )
			self.deliver( );

		// a run waiting to be tried again: the clock is asked once a second.
		self.m_since_check += event.m_frame_time;
		if( self.m_since_check < 1.0f )
			return;

		self.m_since_check     = 0.0f;
		const std::int64_t due = self.m_next_due.load( std::memory_order_relaxed );
		if( due && self.now( ) >= due && !self.m_busy.load( std::memory_order_relaxed ) )
			self.kick( );
		if( !self.m_busy.load( std::memory_order_relaxed ) && !self.m_has_messages.load( std::memory_order_acquire ) && self.m_pending.load( std::memory_order_relaxed ) == 0 )
			self.listen( false );
	}

	void BoardSubmit::set_state( link_state_t state ) {
		m_state = state;
		changed( );
	}

	void BoardSubmit::set_finish_line( const char* text, bool problem ) {
		copy_text( m_finish_line, text ? text : "" );
		m_finish_problem = problem;
	}

	void BoardSubmit::say( const char* toast, const char* line ) const {
		if( toast && m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, toast );
		if( line && m_sources.m_log )
			m_sources.m_log( m_sources.m_context, line );
	}

	void BoardSubmit::changed( ) {
		++m_revision;
		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_context );
	}

	std::int64_t BoardSubmit::now( ) const {
		return m_sources.m_clock ? m_sources.m_clock( m_sources.m_clock_context ) : unix_time( );
	}

	void BoardSubmit::deliver( ) {
		std::vector< message_t > messages;
		{
			const std::lock_guard lock{ m_mutex };
			messages.swap( m_messages );
			m_has_messages.store( false, std::memory_order_release );
		}

		for( const message_t& message : messages ) {
			if( message.m_link ) {
				// the file read at start-up doesn't undo what the player did since.
				if( message.m_quiet && m_state != link_state_t::loading )
					continue;
				m_hint  = message.m_note;
				m_state = message.m_state;
				if( message.m_quiet )
					continue;
				if( message.m_state == link_state_t::refused )
					say( "The boards didn't accept this key. Make a new one on their page and link again.", "[p2sr] board submit: the boards refused the key" );
				else if( message.m_reached )
					say( "Account linked. Runs that count go to the boards from now on.", "[p2sr] board submit: account linked" );
				else
					say( "Key saved. The boards couldn't be reached to check it; runs go once they can.", "[p2sr] board submit: key saved, the boards weren't reached" );
				continue;
			}

			seen_t* seen{ };
			for( seen_t& each : m_seen ) {
				if( each.m_id == message.m_id )
					seen = &each;
			}
			if( !seen ) {
				// as many as the queue file keeps, and every one still waiting.
				if( m_seen.size( ) >= max_kept * 2 && m_seen.front( ).m_state != entry_state_t::queued )
					m_seen.erase( m_seen.begin( ) );
				m_seen.push_back( { message.m_id, message.m_map, message.m_ticks, message.m_entry_state } );
				seen = &m_seen.back( );
			}
			seen->m_state = message.m_entry_state;
			if( message.m_quiet )
				continue;

			const std::string run = run_text( message.m_map, message.m_ticks );
			std::string       toast;
			const char*       finish{ };
			bool              problem{ };
			switch( message.m_entry_state ) {
			case entry_state_t::queued:
				finish  = "Couldn't reach the boards yet; trying again";
				problem = true;
				break;
			case entry_state_t::submitted:
				toast  = "Submitted to the boards: " + run;
				finish = "Submitted to the boards";
				break;
			case entry_state_t::not_pb:
				finish = "Not submitted: your time on the boards is as fast";
				break;
			case entry_state_t::rejected:
				toast   = "The boards refused " + run + ": " + message.m_note;
				finish  = "The boards refused it";
				problem = true;
				break;
			case entry_state_t::failed:
				toast   = "Couldn't submit " + run + ": " + message.m_note;
				finish  = "Couldn't be submitted to the boards";
				problem = true;
				break;
			}
			if( message.m_id == m_finish_id && finish )
				set_finish_line( finish, problem );

			const std::string line = "[p2sr] board submit: " + run + " " + state_name( message.m_entry_state ) + ( message.m_note.empty( ) ? "" : " (" + message.m_note + ")" ) +
			                         ( message.m_entry_state == entry_state_t::queued ? ", try " + std::to_string( message.m_tries + 1 ) : "" );
			say( toast.empty( ) ? nullptr : toast.c_str( ), line.c_str( ) );
		}
		changed( );
	}

	// ---- the worker -------------------------------------------------------------------

	void BoardSubmit::work( void* context, const std::atomic_bool& cancel ) {
		auto& self = *static_cast< BoardSubmit* >( context );
		self.load( );
		for( ;; ) {
			if( cancel.load( std::memory_order_relaxed ) )
				break;

			// the account file follows the account at once: a key is never
			// kept anywhere once it is unlinked.
			account_t account;
			bool      write_account_file{ };
			{
				const std::lock_guard lock{ self.m_mutex };
				write_account_file   = self.m_account_dirty;
				account              = self.m_account;
				self.m_account_dirty = false;
			}
			if( write_account_file ) {
				const std::string path = user_file( self.m_user_data, account_file );
				if( account.m_key.empty( ) ) {
					std::error_code ignored;
					fs::remove( fs::u8path( path ), ignored );
				} else {
					write_file( path, write_account( account ) );
				}
			}

			self.check_key( cancel );
			const bool sent = self.send_one( cancel );
			self.save( );
			if( sent )
				continue;

			// done unless the game thread asked for more meanwhile.
			const std::lock_guard lock{ self.m_mutex };
			if( self.m_account_dirty || self.m_check_key )
				continue;

			std::int64_t  due{ };
			std::uint32_t pending{ };
			for( const entry_t& entry : self.m_queue ) {
				if( entry.m_state != entry_state_t::queued )
					continue;
				++pending;
				due = due == 0 || entry.m_next_try < due ? entry.m_next_try : due;
			}
			// runs for a refused key wait for the next link.
			if( self.m_key_refused || self.m_account.m_key.empty( ) )
				due = 0;
			self.m_next_due.store( due, std::memory_order_relaxed );
			self.m_pending.store( pending, std::memory_order_relaxed );
			self.m_task_queued = false;
			self.m_busy.store( false, std::memory_order_relaxed );
			return;
		}

		const std::lock_guard lock{ self.m_mutex };
		self.m_task_queued = false;
		self.m_busy.store( false, std::memory_order_relaxed );
	}

	void BoardSubmit::load( ) {
		{
			const std::lock_guard lock{ m_mutex };
			if( m_loaded )
				return;
		}

		account_t   account;
		std::string text;
		if( read_file( user_file( m_user_data, account_file ), text ) )
			read_account( text, account );

		std::vector< entry_t > entries;
		const std::string      queue_path = user_file( m_user_data, queue_file );
		text.clear( );
		if( read_file( queue_path, text ) && !read_queue( text, entries ) )
			move_aside( queue_path );

		const std::lock_guard lock{ m_mutex };
		// a key pasted before the file was read wins over it.
		if( !m_account_dirty )
			m_account = account;
		// runs offered before the file was read come after its own.
		entries.insert( entries.end( ), m_queue.begin( ), m_queue.end( ) );
		m_queue  = std::move( entries );
		m_loaded = true;

		if( !m_account_dirty ) {
			message_t message{ };
			message.m_link  = true;
			message.m_quiet = true;
			message.m_state = m_account.m_key.empty( ) ? link_state_t::unlinked : link_state_t::linked;
			message.m_note  = key_hint( m_account.m_key );
			m_messages.push_back( std::move( message ) );
		}
		for( const entry_t& entry : m_queue ) {
			message_t message{ };
			message.m_quiet       = true;
			message.m_id          = entry.m_id;
			message.m_map         = entry.m_map;
			message.m_ticks       = entry.m_ticks;
			message.m_entry_state = entry.m_state;
			m_messages.push_back( std::move( message ) );
		}
		m_has_messages.store( true, std::memory_order_release );
	}

	void BoardSubmit::check_key( const std::atomic_bool& cancel ) {
		account_t   account;
		std::string base;
		{
			const std::lock_guard lock{ m_mutex };
			if( !m_check_key )
				return;
			m_check_key = false;
			account     = m_account;
			base        = m_base;
		}
		if( account.m_key.empty( ) )
			return;

		message_t message{ };
		message.m_link  = true;
		message.m_note  = key_hint( account.m_key );
		message.m_state = link_state_t::refused;
		if( host_of( base.c_str( ) ) == account.m_host ) {
			std::string               body;
			const os::http_response_t response = post( leaderboard::api_v2_url( base.c_str( ), "validate-user" ), account.m_key, nullptr, 0, body, cancel );
			std::string               profile;
			switch( outcome( response ) ) {
			case outcome_t::ok:
				message.m_reached = true;
				message.m_state   = parse_user( body, profile ) ? link_state_t::linked : link_state_t::refused;
				break;
			case outcome_t::retry:
				// unchecked, it is kept: the next run's PB check asks again.
				message.m_state = link_state_t::linked;
				break;
			case outcome_t::refused:
				message.m_reached = true;
				break;
			}
		}

		const std::lock_guard lock{ m_mutex };
		// unlinked or linked again meanwhile: this answer is old.
		if( m_account.m_key != account.m_key )
			return;
		m_key_refused = message.m_state == link_state_t::refused;
		m_messages.push_back( std::move( message ) );
		m_has_messages.store( true, std::memory_order_release );
	}

	bool BoardSubmit::send_one( const std::atomic_bool& cancel ) {
		entry_t     entry;
		account_t   account;
		std::string base;
		{
			const std::lock_guard lock{ m_mutex };
			if( m_key_refused || m_account.m_key.empty( ) || host_of( m_base.c_str( ) ) != m_account.m_host )
				return false;

			const std::int64_t now   = this->now( );
			const entry_t*     found = nullptr;
			for( const entry_t& each : m_queue ) {
				if( each.m_state == entry_state_t::queued && each.m_next_try <= now ) {
					found = &each;
					break;
				}
			}
			if( !found )
				return false;
			entry   = *found;
			account = m_account;
			base    = m_base;
		}

		// what became of it; a failed try waits, and fails after max_tries.
		bool       key_refused{ };
		const auto retry = [ & ]( std::uint32_t limit, const char* note, std::int64_t delay ) {
			++entry.m_tries;
			entry.m_note = note;
			if( entry.m_tries >= limit )
				entry.m_state = entry_state_t::failed;
			else
				entry.m_next_try = now( ) + delay;
		};

		std::string demo;
		bool        stopped{ };
		if( !read_file( entry.m_demo, demo, max_demo ) )
			retry( demo_tries, "its demo couldn't be read", demo_settle );
		else if( !leaderboard::demo_header_valid( demo.data( ), demo.size( ) ) ) {
			entry.m_state = entry_state_t::failed;
			entry.m_note  = "its demo isn't a demo";
		} else {
			// the boards' own PB decides, just before the post: a run that got
			// in on a try whose answer was lost isn't sent twice.
			const form_part_t   map_part{ "mapId", nullptr, entry.m_map_id.c_str( ), entry.m_map_id.size( ) };
			std::string         body;
			os::http_response_t response = post( leaderboard::api_v2_url( base.c_str( ), "current-pb" ), account.m_key, &map_part, 1, body, cancel );
			std::int64_t        pb{ -1 };
			const outcome_t     pb_outcome = outcome( response );
			if( response.m_status == os::http_status_t::cancelled )
				stopped = true;
			else if( pb_outcome == outcome_t::retry )
				retry( max_tries, "the boards couldn't be reached", retry_delay( entry.m_tries + 1 ) );
			else if( pb_outcome == outcome_t::refused )
				key_refused = true;
			else if( !parse_current_pb( body, pb ) )
				retry( max_tries, "the boards' PB answer wasn't understood", retry_delay( entry.m_tries + 1 ) );
			else if( pb >= 0 && entry.m_score >= pb ) {
				entry.m_state = entry_state_t::not_pb;
				entry.m_note  = "the boards have " + std::to_string( pb ) + " cs";
			} else {
				const std::string score     = std::to_string( entry.m_score );
				const std::string file_name = base_name( entry.m_demo );
				const form_part_t parts[]{ map_part, { "score", nullptr, score.c_str( ), score.size( ) }, { "demoFile", file_name.c_str( ), demo.data( ), demo.size( ) } };
				const outcome_t   sent = outcome( response = post( leaderboard::api_v2_url( base.c_str( ), "auto-submit" ), account.m_key, parts, 3, body, cancel ) );
				if( response.m_status == os::http_status_t::cancelled )
					stopped = true;
				else if( sent == outcome_t::ok ) {
					entry.m_state        = entry_state_t::submitted;
					entry.m_changelog_id = parse_submitted( body );
					entry.m_note.clear( );
				} else if( sent == outcome_t::retry ) {
					retry( max_tries, "the boards couldn't be reached", retry_delay( entry.m_tries + 1 ) );
				} else {
					entry.m_state = entry_state_t::rejected;
					entry.m_note  = "http " + std::to_string( response.m_code );
				}
			}
		}

		const std::lock_guard lock{ m_mutex };
		// the worker stops: the run stays as it was, for the next start.
		if( stopped )
			return false;
		// the key stopped working: runs wait for the next link.
		if( key_refused ) {
			if( m_account.m_key == account.m_key ) {
				m_key_refused = true;
				message_t message{ };
				message.m_link    = true;
				message.m_reached = true;
				message.m_state   = link_state_t::refused;
				message.m_note    = key_hint( account.m_key );
				m_messages.push_back( std::move( message ) );
				m_has_messages.store( true, std::memory_order_release );
			}
			return false;
		}

		for( entry_t& each : m_queue ) {
			// unlinked meanwhile: that already settled it.
			if( each.m_id != entry.m_id || each.m_state != entry_state_t::queued )
				continue;
			each          = entry;
			m_queue_dirty = true;

			message_t message{ };
			message.m_id          = entry.m_id;
			message.m_map         = entry.m_map;
			message.m_ticks       = entry.m_ticks;
			message.m_entry_state = entry.m_state;
			message.m_tries       = entry.m_tries;
			message.m_note        = entry.m_note;
			m_messages.push_back( std::move( message ) );
			m_has_messages.store( true, std::memory_order_release );
			break;
		}

		return true;
	}

	os::http_response_t BoardSubmit::post( const std::string& url, const std::string& key, const form_part_t* parts, std::size_t count, std::string& body, const std::atomic_bool& cancel ) const {
		body.clear( );
		std::vector< form_part_t > form;
		form.reserve( count + 1 );
		form.push_back( { "auth_hash", nullptr, key.c_str( ), key.size( ) } );
		for( std::size_t part = 0; part < count; ++part )
			form.push_back( parts[ part ] );

		const std::string boundary     = form_boundary( static_cast< std::uint64_t >( now( ) ) * 2654435761u ^ reinterpret_cast< std::uintptr_t >( this ), form.data( ), form.size( ) );
		const std::string content_type = form_content_type( boundary );
		const std::string payload      = form_body( boundary, form.data( ), form.size( ) );

		http_body_t     received{ max_answer };
		os::http_post_t request{ };
		request.m_request.m_url          = url.c_str( );
		request.m_request.m_user_agent   = user_agent( );
		request.m_request.m_timeout_ms   = request_timeout_ms;
		request.m_request.m_sink         = &http_body_sink;
		request.m_request.m_sink_context = &received;
		request.m_request.m_cancel       = &cancel;
		request.m_content_type           = content_type.c_str( );
		request.m_body                   = payload.data( );
		request.m_body_size              = payload.size( );

		os::http_response_t response = m_sources.m_post ? m_sources.m_post( m_sources.m_post_context, request ) : system_post( nullptr, request );
		body                         = std::move( received.m_text );

		return response;
	}

	void BoardSubmit::save( ) {
		std::string text;
		{
			const std::lock_guard lock{ m_mutex };
			if( !m_queue_dirty )
				return;
			trim_queue( m_queue );
			text          = write_queue( m_queue );
			m_queue_dirty = false;
		}
		write_file( user_file( m_user_data, queue_file ), text );
	}
}
