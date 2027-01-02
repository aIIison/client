#include "board_submit.h"

#include "board_maps.h"
#include "boards/boards.h"
#include "callback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "clock.h"
#include "cm_maps.h"
#include "console.h"
#include "demos/demos.h"
#include "display_format.h"
#include "find_or_add.h"
#include "leaderboard.h"
#include "run/timer.h"
#include "settings/open_settings.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <cstdio>
#include <utility>

// the setting, the frames that wait for the worker, and the runs as the player sees them.
namespace p2sr::board_submit {
	namespace {
		// how often the clock is looked at: for a run's next try, and for a new key file.
		constexpr float look_every{ 2.0f };

		// "Portal Gun 9.42".
		std::string run_text( const queued_run_t& run ) {
			char time[ 16 ];
			display::format_time( run.m_ticks, time, sizeof( time ) );

			const cm_map_t* chamber = find_cm_map( run.m_map.c_str( ) );

			return ( chamber ? chamber->m_name : run.m_map ) + ( " " + std::string{ time } );
		}

		setting_info_t test_row( ) {
			setting_info_t row{ };
			row.m_name         = BoardSubmit::test_url_setting;
			row.m_owner        = "client";
			row.m_section      = rows_section;
			row.m_label        = "Boards address (tests)";
			row.m_description  = "A game test's fake board on this computer.";
			row.m_type         = setting_type_t::text;
			row.m_default_text = "";

			return row;
		}
	}

	BoardSubmit::BoardSubmit( ) : SelfAdding{ "board_submit", stage_t::menus } {
		needs< boards::Boards >( );

		// the panel is open by the time it says what became of the run.
		after< cm::CmFinishScreen >( );
	}

	void BoardSubmit::set_transport( post_fn_t post, void* context ) noexcept {
		m_post         = post;
		m_post_context = context;
	}

	void BoardSubmit::set_clock( clock_fn_t clock, void* context ) noexcept {
		m_clock         = clock;
		m_clock_context = context;
	}

	void BoardSubmit::install( ) {
		m_installed = add_settings( );

		// nothing goes anywhere before the boards approve the client, except in a test with its fake board.
		m_open = submitting_approved || !m_test_url.empty( );

		// the first frame asks for the files: only then is the game's folder known.
		hear_frames( m_installed );

		if( !m_listening || !add_account_row( ) || !add_submit_row( ) ) {
			fail( "the boards account's rows couldn't be added" );
			return;
		}

		listen< &BoardSubmit::on_finish >( );
	}

	bool BoardSubmit::add_settings( ) {
		m_setting = find_or_add( config( ), submit_setting_info( ) );
		if( m_setting == invalid_setting )
			return false;

		// a fake board counts in a scripted test only, and only on this computer.
		m_test_url.clear( );
		if( !client( ).test_mode( ) )
			return true;

		const setting_id_t url = find_or_add( config( ), test_row( ) );
		if( url != invalid_setting && fake_board( config( ).text( url ) ) )
			m_test_url = config( ).text( url );

		return true;
	}

	// it shows what is so, not what a settings file says.
	bool BoardSubmit::add_submit_row( ) {
		settings::row_tool_t submit{ };
		submit.m_setting = submit_setting;
		submit.m_state   = member_callback< &BoardSubmit::enabled >;
		submit.m_act     = member_callback< &BoardSubmit::toggle >;
		submit.m_context = this;

		return get< settings::OpenSettings >( ).screen( ).set_row_tool( submit );
	}

	void BoardSubmit::remove( ) {
		hear_frames( false );
		m_installed = false;

		std::uint32_t left{ };
		{
			const std::lock_guard lock{ m_mutex };
			left = std::exchange( m_tasks, 0u );
		}

		// what the worker didn't get to any more: a key that was unlinked goes from the disk, and the queue stays true.
		if( left & task_t::write_account )
			write_account_file( m_account );

		if( left & task_t::write_queue )
			write_queue_file( );
	}

	bool BoardSubmit::enabled( ) const {
		return m_installed && m_open && config( ).toggle( m_setting );
	}

	void BoardSubmit::toggle( std::int32_t ) {
		if( !m_installed || !m_open )
			return;

		config( ).set_toggle( m_setting, !enabled( ) );

		// runs that waited may go again.
		ask( 0 );
		changed( );
	}

	const char* BoardSubmit::row_lock( const char* setting ) const {
		if( std::string_view{ setting } != submit_setting )
			return nullptr;

		if( !m_open )
			return approval_note;

		// without an account it can only be switched off.
		return m_row.m_state == link_state_t::linked || enabled( ) ? nullptr : "Link your account first";
	}

	// runs go to the old boards, though the times are read from the new ones, which take none yet. a scripted test never
	// reaches them, and a key never goes anywhere but there.
	std::string BoardSubmit::base_url( ) const {
		return client( ).test_mode( ) ? m_test_url : Leaderboard::old_base_url;
	}

	// -- a finished run --

	void BoardSubmit::on_finish( const timer_finish_event_t& event ) {
		if( event.m_timer != timer_kind_t::challenge_mode )
			return;

		const timer::Timer& timer = get< timer::Timer >( );
		const char*         map   = timer.map( );

		// a demo's finish isn't the player's, and a coop guest's time is the host's.
		const bool finished = timer.state( ) == timer::timer_state_t::finished;
		const bool own      = !client( ).game_state( ).m_demo_playback && !timer.following( );

		run_check_t check{ };
		check.m_finished  = finished && own;
		check.m_practice  = timer.practice( );
		check.m_not_legal = timer.not_legal( );
		check.m_verified  = client( ).run_status( ) == run_status_t::allowed;
		check.m_saved     = timer.saved( );
		check.m_coop      = cm::coop_map( map );

		// is it faster than the time on the boards? they are asked again before it goes.
		chamber_stats_t stats{ };
		const bool      known = store( ).chamber( map, timer::cm_category, stats );
		const auto      board = known ? stats.m_board_pb_ticks : no_time;
		check.m_faster        = board == no_time || event.m_ticks < board;

		// its demo is on its way into the demos folder, or there.
		const demos::Demos& demos = get< demos::Demos >( );
		run_t               run{ map, event.m_ticks, event.m_interval_per_tick, demos.finished_attempt( ), "" };
		if( demos.finished_filed( ) )
			run.m_demo = demos.finished_demo( );

		const char* why = submit( check, run );

		if( why && enabled( ) )
			console_print( "[p2sr] board submit: not submitted: %s\n", why );

		show_state( );
	}

	const char* BoardSubmit::submit( run_check_t check, const run_t& run ) {
		// a run it doesn't take leaves nothing on the panel.
		m_finish_id        = 0;
		m_finish_line[ 0 ] = '\0';

		if( !m_open )
			return approval_note;

		// a key the boards didn't answer about is asked about again, for the next run.
		if( enabled( ) && m_row.m_state == link_state_t::unreached )
			check_again( );

		// what the client knows itself.
		const char*        map_id = boards::board_map_id( run.m_map );
		const std::int64_t score  = ticks_to_centiseconds( run.m_ticks, run.m_interval );

		check.m_enabled   = enabled( );
		check.m_linked    = m_row.m_state == link_state_t::linked;
		check.m_board_map = map_id && score > 0;
		check.m_has_demo  = run.m_attempt != 0;

		if( const char* why = refusal( check ) ) {
			if( check.m_enabled )
				std::snprintf( m_finish_line, sizeof( m_finish_line ), "Not submitted to portal2.sr: %s", why );

			return why;
		}

		// the player sees it from now on. it goes into the queue with its demo.
		queued_run_t queued{ };
		queued.m_id       = static_cast< std::uint64_t >( now( ) ) << 16 | ( ++m_next_number & 0xFFFFu );
		queued.m_map      = run.m_map;
		queued.m_map_id   = map_id;
		queued.m_ticks    = run.m_ticks;
		queued.m_score    = score;
		queued.m_profile  = m_account.m_profile;
		queued.m_attempt  = run.m_attempt;
		queued.m_next_try = now( );
		remember( queued );

		// the panel says so, and its answer later.
		m_finish_id = queued.m_id;
		copy_text( m_finish_line, "Sending it to portal2.sr" );

		if( !run.m_demo.empty( ) )
			demo_filed( run.m_attempt, run.m_demo );

		return nullptr;
	}

	void BoardSubmit::demo_filed( std::uint32_t attempt, const std::string& path ) {
		// is there a run that waits for it? an unlinked account's doesn't any more.
		const auto waits = [ attempt ]( const queued_run_t& run ) {
			return run.m_attempt == attempt && run.m_state == run_state_t::queued;
		};

		const auto run = std::find_if( m_runs.begin( ), m_runs.end( ), waits );
		if( !attempt || run == m_runs.end( ) )
			return;

		run->m_attempt = 0;
		run->m_demo    = path;

		if( path.empty( ) ) {
			run->m_state = run_state_t::failed;
			run->m_note  = "its demo couldn't be saved";
			tell_run( *run );
			changed( );
			return;
		}

		// from here on it waits in the queue, whatever happens to the client.
		{
			const std::lock_guard lock{ m_mutex };
			m_queue.push_back( *run );
		}

		say( nullptr, ( run_text( *run ) + " queued" ).c_str( ) );
		ask( task_t::write_queue );
	}

	const char* BoardSubmit::history_label( const char* map, std::int32_t ticks ) const {
		if( !enabled( ) )
			return nullptr;

		// the last one, when the same time was run twice.
		for( auto run = m_runs.rbegin( ); run != m_runs.rend( ); ++run ) {
			if( run->m_ticks != ticks || run->m_map != map )
				continue;

			switch( run->m_state ) {
			case run_state_t::queued:
				return "sending";
			case run_state_t::submitted:
				return "submitted";
			case run_state_t::rejected:
			case run_state_t::failed:
				return "not sent";
			default:
				return nullptr;
			}
		}

		return nullptr;
	}

	std::size_t BoardSubmit::waiting_runs( ) const noexcept {
		std::size_t count{ };
		for( const queued_run_t& run : m_runs )
			count += run.m_state == run_state_t::queued ? 1 : 0;

		return count;
	}

	// -- the worker, from the game thread --

	// hands the worker what it works with, and wakes it.
	void BoardSubmit::ask( std::uint32_t tasks ) {
		if( !m_installed )
			return;

		bool starts{ };
		{
			const std::lock_guard lock{ m_mutex };

			m_tasks |= tasks;
			m_place.m_base = base_url( );
			m_sends        = enabled( ) && m_row.m_state == link_state_t::linked;

			starts = !m_working.exchange( true );
		}

		if( starts && !get< Leaderboard >( ).run_task( &work, this ) )
			m_working = false;

		hear_frames( true );
	}

	void BoardSubmit::hear_frames( bool on ) {
		if( on == m_listening )
			return;

		constexpr auto listener = member_callback< &BoardSubmit::on_frame >;

		if( !on )
			events( ).remove_listener< frame_event_t >( listener, this );

		m_listening = on && events( ).add_listener< frame_event_t >( listener, this );
	}

	void BoardSubmit::on_frame( const frame_event_t& event ) {
		if( !m_started )
			start( );

		if( m_has_news )
			hear( );

		m_since_look += event.m_frame_time;
		if( m_since_look < look_every )
			return;

		m_since_look = 0.0f;
		look_at_clock( );
	}

	// the first frame: now the engine says where the game is. a scripted test has its own folder for it.
	void BoardSubmit::start( ) {
		m_started = true;
		{
			const std::lock_guard lock{ m_mutex };
			m_place.m_game_folder = client( ).test_mode( ) ? user_file( "game" ) : Client::game_root( );
		}

		ask( task_t::read_files );
	}

	void BoardSubmit::look_at_clock( ) {
		if( m_row.m_state == link_state_t::waiting ) {
			ask( task_t::look_in_downloads );
			return;
		}

		// is a run due?
		const bool         sends    = enabled( ) && m_row.m_state == link_state_t::linked;
		const std::int64_t next_try = sends ? m_next_try.load( ) : 0;

		if( next_try && now( ) >= next_try )
			ask( 0 );

		// with nothing to wait for, no frame comes here any more.
		if( !m_working && !m_has_news && !next_try )
			hear_frames( false );
	}

	// what the worker told since.
	void BoardSubmit::hear( ) {
		std::vector< message_t > news;
		{
			const std::lock_guard lock{ m_mutex };
			news.swap( m_news );
			m_has_news = false;
		}

		for( const message_t& message : news ) {
			switch( message.m_news ) {
			case news_t::account_read:
				hear_account( message );
				break;

			case news_t::sar_key:
			case news_t::downloaded_key:
				hear_key( message );
				break;

			case news_t::key_checked:
				hear_check( message );
				break;

			case news_t::run_read:
			case news_t::run_tried:
				hear_run( message );
				break;
			}
		}

		changed( );
	}

	void BoardSubmit::hear_run( const message_t& message ) {
		remember( message.m_run );

		if( message.m_news == news_t::run_tried )
			tell_run( message.m_run );
	}

	// as many as the queue's file keeps, and every one still to be sent.
	void BoardSubmit::remember( const queued_run_t& run ) {
		for( queued_run_t& known : m_runs ) {
			if( known.m_id == run.m_id ) {
				known = run;
				return;
			}
		}

		m_runs.push_back( run );
		trim_queue( m_runs );
	}

	// a toast for what the player should know, the panel's line, and one in the log.
	void BoardSubmit::tell_run( const queued_run_t& run ) {
		const std::string name = run_text( run );

		std::string toast;
		const char* line{ "" };

		switch( run.m_state ) {
		case run_state_t::queued:
			line = "portal2.sr doesn't answer. The client tries again";
			break;

		case run_state_t::submitted:
			toast = "Submitted to the boards: " + name;
			line  = "Submitted to portal2.sr";
			break;

		case run_state_t::not_pb:
			line = "Not submitted to portal2.sr: your time there is as fast";
			break;

		case run_state_t::rejected:
			toast = "The boards didn't take " + name;
			line  = "portal2.sr didn't take it";
			break;

		default:
			toast = "Couldn't submit " + name + ": " + run.m_note;
			line  = "It couldn't be submitted to portal2.sr";
			break;
		}

		if( run.m_id == m_finish_id )
			copy_text( m_finish_line, line );

		std::string logged = name + " " + state_name( run.m_state );
		if( !run.m_note.empty( ) )
			logged += " (" + run.m_note + ")";

		say( toast.empty( ) ? nullptr : toast.c_str( ), logged.c_str( ) );
	}

	// -- small things --

	void BoardSubmit::say( const char* toast, const char* line ) const {
		if( toast )
			ui( ).toast( toast, toast_t::info );

		console_print( "[p2sr] board submit: %s\n", line );
	}

	void BoardSubmit::changed( ) {
		++m_revision;
		show_state( );
	}

	std::int64_t BoardSubmit::now( ) const {
		return m_clock ? m_clock( m_clock_context ) : unix_time( );
	}

	std::string BoardSubmit::user_file( const char* name ) const {
		return client( ).user_data( ) + "/" + name;
	}

	// the account on the boards, without anything of its key.
	std::string BoardSubmit::status( ) const {
		return std::string{ "board submit: " } + ( enabled( ) ? "on, " : "off, " ) + row( ).state_text( ) + ", " +
		       std::to_string( waiting_runs( ) ) + " waiting";
	}
}
