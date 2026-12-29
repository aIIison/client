#include "demo_start.h"

#include "callback.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client/part_callbacks.h"
#include "console.h"
#include "demo_files/demo_positions.h"
#include "demos.h"
#include "engine_demo_player.h"
#include "watched_run.h"

#include <algorithm>
#include <climits>
#include <iterator>

// starts single-player demos aligned, and keeps them aligned through seeks and jumps.
namespace p2sr::demos {
	namespace {
		// more ticks than this between two frames is a seek.
		constexpr std::int32_t seek_jump{ 60 };

		// when each try of a hold lets go: after this many frames, or (0) once the parity flips.
		constexpr std::uint32_t release_after[]{ 0, 2, 3, 1 };

		bool odd( std::int32_t tick ) noexcept {
			return ( static_cast< std::uint32_t >( tick ) & 1u ) != 0;
		}
	}

	// -- jumps --

	std::int32_t aligned_parity( std::int32_t first_tick ) noexcept {
		return odd( first_tick ) ? 1 : 0;
	}

	std::int32_t aligned_tick( std::int32_t target, std::int32_t direction, std::int32_t parity,
	                           std::int32_t total ) noexcept {
		// inside the demo.
		const std::int32_t last = total > 0 ? total : INT32_MAX - 1;
		std::int32_t       tick = std::clamp( target, 0, last );

		if( parity < 0 || odd( tick ) == ( parity != 0 ) )
			return tick;

		// the next one of the parity, or at an end the nearest inside.
		tick += direction > 0 ? 1 : -1;

		if( tick < 0 )
			return 1;

		return tick > last ? std::max( last - 1, 0 ) : tick;
	}

	bool begin_jump( start_fix_t& fix, std::int32_t target ) noexcept {
		const bool realigning = fix.m_phase == start_phase_t::aligning && fix.m_again;
		const bool started    = fix.m_phase == start_phase_t::playing || fix.m_phase == start_phase_t::jumping;

		if( !started && !realigning )
			return false;

		fix.m_phase  = start_phase_t::jumping;
		fix.m_again  = true;
		fix.m_target = target;
		fix.m_frames = 0;
		fix.m_tries  = 0;

		return true;
	}

	// -- the fix, a function per phase --

	void begin_start_fix( start_fix_t& fix, std::int32_t first_tick ) noexcept {
		fix              = { };
		fix.m_phase      = start_phase_t::waiting;
		fix.m_first_tick = first_tick;
	}

	namespace {
		// no playback: a load (the demo's own, a reload after a skip back, someone's seek back), or the demo stopped.
		start_action_t while_not_playing( start_fix_t& fix, bool loading ) noexcept {
			// it stopped for good.
			if( !loading && ++fix.m_idle > ( fix.m_seen ? start_gap_frames : start_wait_frames ) ) {
				const bool started = fix.m_again || fix.m_phase == start_phase_t::playing;
				fix.m_phase        = start_phase_t::off;

				return started ? start_action_t::none : start_action_t::abandon;
			}

			fix.m_last_tick = -1;
			fix.m_still     = 0;
			fix.m_tries     = 0;

			// a hold ends, and the parity is checked again afterwards.
			if( fix.m_phase == start_phase_t::aligning ) {
				fix.m_phase = fix.m_again ? start_phase_t::playing : start_phase_t::settling;
				return start_action_t::release;
			}

			// the skip back's reload, or someone's seek back that takes its place.
			if( fix.m_phase == start_phase_t::skipping || ( fix.m_phase == start_phase_t::waiting && fix.m_seen ) )
				fix.m_phase = start_phase_t::settling;

			return start_action_t::none;
		}

		start_action_t while_waiting( start_fix_t& fix, const start_frame_t& frame ) noexcept {
			// someone's seek ahead takes the skip back's place.
			if( frame.m_skipping ) {
				fix.m_phase = start_phase_t::settling;
				return start_action_t::none;
			}

			// a couple of ticks in, or a demo paused before them.
			if( frame.m_tick > fix.m_first_tick + start_skip_after || fix.m_still >= start_still_frames ) {
				fix.m_phase  = start_phase_t::skipping;
				fix.m_frames = 0;
				return start_action_t::skip;
			}

			return start_action_t::none;
		}

		// the skip shows as a skip, or (more often) as a reload; one that shows neither is done too.
		start_action_t while_skipping( start_fix_t& fix, bool skipping ) noexcept {
			if( skipping || ++fix.m_frames > start_reload_frames )
				fix.m_phase = start_phase_t::settling;

			return start_action_t::none;
		}

		start_action_t while_settling( start_fix_t& fix, bool skipping, bool wrong ) noexcept {
			if( skipping )
				return start_action_t::none;

			// on the first packet's parity the pairs are the wrong way round: one tick on its own shifts them.
			if( wrong ) {
				fix.m_phase  = start_phase_t::aligning;
				fix.m_still  = 0;
				fix.m_frames = 0;
				return start_action_t::hold;
			}

			fix.m_phase = start_phase_t::playing;

			return start_action_t::finish;
		}

		// after the start: whether the hold helped shows once the demo runs on.
		start_action_t while_realigning( start_fix_t& fix, bool skipping, bool wrong ) noexcept {
			// a seek, a paused demo or a hold that took too long ends the try.
			const bool given_up = skipping || fix.m_still >= start_still_frames || fix.m_frames >= start_hold_frames;

			// each try lets go after another number of frames.
			const std::uint32_t let_go = release_after[ ( fix.m_tries - 1 ) % std::size( release_after ) ];
			const bool          hold   = let_go ? fix.m_frames < let_go : wrong;

			if( !given_up && hold )
				return start_action_t::none;

			fix.m_phase = start_phase_t::playing;

			return start_action_t::release;
		}

		start_action_t while_aligning( start_fix_t& fix, bool skipping, bool wrong ) noexcept {
			++fix.m_frames;

			if( fix.m_again )
				return while_realigning( fix, skipping, wrong );

			// a seek while held: back to normal ticks, then check again.
			if( skipping ) {
				fix.m_phase = start_phase_t::settling;
				return start_action_t::release;
			}

			// the parity flipped (aligned), or the demo is paused (checked again once it runs on).
			if( !wrong || fix.m_still >= start_still_frames ) {
				fix.m_phase = start_phase_t::playing;
				return start_action_t::finish;
			}

			// frames too long for the held tick to show.
			if( fix.m_frames >= start_hold_frames ) {
				fix.m_phase = start_phase_t::playing;
				fix.m_tries = start_tries;
				return start_action_t::unaligned;
			}

			return start_action_t::none;
		}

		// moved: the ticks since the last frame; wrong: on the first packet's parity, where the pairs are the wrong
		// way round.
		start_action_t while_playing( start_fix_t& fix, bool skipping, std::int32_t moved, bool wrong ) noexcept {
			// a seek: most are over within a frame and only show as a jump.
			if( skipping || moved < 0 || moved > seek_jump ) {
				fix.m_tries = 0;
				return start_action_t::none;
			}

			// only a pair says which way round they are.
			if( moved == 0 || odd( moved ) )
				return start_action_t::none;

			if( wrong && fix.m_tries < start_tries ) {
				fix.m_phase  = start_phase_t::aligning;
				fix.m_again  = true;
				fix.m_still  = 0;
				fix.m_frames = 0;
				++fix.m_tries;
				return start_action_t::hold;
			}

			if( !wrong && fix.m_again ) {
				fix.m_again = false;
				return start_action_t::realigned;
			}

			return start_action_t::none;
		}

		start_action_t while_jumping( start_fix_t& fix, const start_frame_t& frame, std::int32_t moved,
		                              bool wrong ) noexcept {
			if( frame.m_skipping )
				return start_action_t::none;

			// on the target? a reload starts there, a skip ahead stops there.
			if( frame.m_tick >= fix.m_target && frame.m_tick <= fix.m_target + seek_jump ) {
				// let go on a held single tick onto the wrong parity: the command acts a frame late, so that frame
				// still plays one tick, onto an aligned one, and the pairs run on from it. paused, it stays held.
				if( moved != 1 || !wrong )
					return start_action_t::none;

				fix.m_phase = start_phase_t::playing;
				fix.m_again = false;
				return start_action_t::landed;
			}

			// never got there (the jump didn't run): let go after a while.
			if( fix.m_still == 0 && ++fix.m_frames > start_hold_frames ) {
				fix.m_phase = start_phase_t::playing;
				fix.m_again = false;
				return start_action_t::release;
			}

			return start_action_t::none;
		}
	}

	start_action_t start_fix_step( start_fix_t& fix, const start_frame_t& frame ) noexcept {
		if( fix.m_phase == start_phase_t::off )
			return start_action_t::none;

		if( !frame.m_playing )
			return while_not_playing( fix, frame.m_loading );

		// how far the demo went since the last frame, and onto which tick of a pair.
		const std::int32_t moved = fix.m_last_tick < 0 ? 0 : frame.m_tick - fix.m_last_tick;
		const bool         wrong = odd( frame.m_tick ) == odd( fix.m_first_tick );

		fix.m_idle      = 0;
		fix.m_seen      = true;
		fix.m_still     = frame.m_tick == fix.m_last_tick ? fix.m_still + 1 : 0;
		fix.m_last_tick = frame.m_tick;

		switch( fix.m_phase ) {
		case start_phase_t::waiting:
			return while_waiting( fix, frame );

		case start_phase_t::skipping:
			return while_skipping( fix, frame.m_skipping );

		case start_phase_t::settling:
			return while_settling( fix, frame.m_skipping, wrong );

		case start_phase_t::aligning:
			return while_aligning( fix, frame.m_skipping, wrong );

		case start_phase_t::playing:
			return while_playing( fix, frame.m_skipping, moved, wrong );

		case start_phase_t::jumping:
			return while_jumping( fix, frame, moved, wrong );

		default:
			return start_action_t::none;
		}
	}

	// -- the feature --

	// it is in before the timer, so the timer follows the demo from the frame it is aligned.
	DemoStart::DemoStart( ) : SelfAdding{ "demo_start", stage_t::demos } {
		needs< EngineStartFix >( );
	}

	DemoStart::~DemoStart( ) {
		remove( );
	}

	// a demo counts as started once its start is aligned; the watched run goes on from there.
	void DemoStart::install( ) {
		demo_start_sources_t sources{ };
		sources.m_context = &client( );
		sources.m_events  = &events( );
		sources.m_engine  = &get< EngineStartFix >( );
		sources.m_started = component_callback< &WatchedRun::watch >;

		if( !install( sources ) )
			fail( "there is no room for its listeners" );
	}

	bool DemoStart::install( const demo_start_sources_t& sources ) {
		remove( );

		if( !sources.m_events )
			return false;

		Events& events = *sources.m_events;

		if( !events.add_listener< frame_event_t >( member_callback< &DemoStart::on_frame >, this ) )
			return false;

		// the game's shutdown takes the bridge's hooks out right after client_shutdown, so a fix still running ends
		// there, while its console still runs the command that puts sv_alternateticks back.
		if( !events.add_listener< client_shutdown_event_t >( member_callback< &DemoStart::on_shutdown >, this ) ) {
			events.remove_listener< frame_event_t >( member_callback< &DemoStart::on_frame >, this );
			return false;
		}

		m_sources = sources;

		return true;
	}

	void DemoStart::remove( ) {
		end( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_sources = { };
	}

	void DemoStart::play( const char* path ) {
		// the demo before this one is gone.
		end( );

		if( !path || !m_sources.m_events )
			return;

		// only a game that runs its ticks in pairs has something to align.
		StartFixEngine*   engine = m_sources.m_engine;
		const std::string prior  = engine && engine->ready( ) ? engine->alternate_ticks( ) : std::string( );
		const bool        pairs  = !prior.empty( ) && prior != "0";

		// and only in a single-player demo.
		sdk::demoheader_t header{ };
		std::int32_t      first_tick = -1;
		const bool        single     = pairs && read_header( path, header ) && !cm::coop_map( header.mapname );

		if( !single || !first_packet_tick_file( path, first_tick ) ) {
			if( m_sources.m_started )
				m_sources.m_started( m_sources.m_context, path, 0 );

			return;
		}

		// align it, with its own console commands held until it starts.
		m_path  = path;
		m_prior = prior;
		begin_start_fix( m_fix, first_tick );
		block( true );
		console_detail( "[p2sr] demo: aligning the start of %s (first packet tick %d)\n", header.mapname,
		                static_cast< int >( first_tick ) );
	}

	void DemoStart::jump( std::int32_t tick ) {
		if( !m_sources.m_engine || !begin_jump( m_fix, tick ) || m_held )
			return;

		act( start_action_t::hold, tick );
	}

	void DemoStart::on_frame( const frame_event_t& event ) {
		if( m_fix.m_phase == start_phase_t::off )
			return;

		// where is the demo?
		StartFixEngine*     engine  = m_sources.m_engine;
		const game_state_t& state   = *event.m_state;
		const bool          playing = state.m_demo_playback && !state.m_loading && engine->ready( );
		const std::int32_t  tick    = playing ? engine->playback_tick( ) : 0;

		// a coop demo the header didn't give away: left as it is.
		if( playing && state.m_coop_role != coop_role_t::none ) {
			const bool was_starting = starting( );
			end( );

			if( was_starting )
				started( tick );

			return;
		}

		start_frame_t frame{ };
		frame.m_playing  = playing;
		frame.m_loading  = state.m_loading;
		frame.m_skipping = playing && engine->skipping( );
		frame.m_tick     = tick;

		act( start_fix_step( m_fix, frame ), tick );
	}

	// does what a frame of the fix asks for.
	void DemoStart::act( start_action_t action, std::int32_t tick ) {
		StartFixEngine* engine = m_sources.m_engine;

		switch( action ) {
		case start_action_t::skip:
			engine->run( "demo_resume; demo_gototick 1" );
			break;

		case start_action_t::hold:
			m_held = true;
			block( true );
			engine->run( "sv_alternateticks 0" );
			break;

		case start_action_t::release:
			release( );
			block( starting( ) );
			break;

		case start_action_t::finish:
			console_detail( "[p2sr] demo: started aligned at tick %d\n", static_cast< int >( tick ) );
			started( tick );
			break;

		case start_action_t::landed:
			release( );
			block( false );
			console_detail( "[p2sr] demo: jumped to tick %d, aligned from the next\n", static_cast< int >( tick ) );
			break;

		case start_action_t::realigned:
			console_detail( "[p2sr] demo: aligned again by tick %d\n", static_cast< int >( tick ) );
			break;

		case start_action_t::unaligned:
			console_detail( "[p2sr] demo: started unaligned at tick %d: the held tick didn't show in %u frames\n",
			                static_cast< int >( tick ), static_cast< unsigned >( start_hold_frames ) );
			started( tick );
			break;

		case start_action_t::abandon:
			end( );
			console_detail( "[p2sr] demo: stopped before its start was aligned\n" );
			break;

		default:
			break;
		}
	}

	void DemoStart::started( std::int32_t tick ) {
		release( );
		block( false );

		if( m_sources.m_started )
			m_sources.m_started( m_sources.m_context, m_path.c_str( ), tick );
	}

	void DemoStart::end( ) {
		// the step already turned the phase off for an abandon, so what's left to undo is tracked on its own.
		m_fix = { };
		release( );
		block( false );
	}

	void DemoStart::release( ) {
		if( !m_held )
			return;

		m_held = false;

		if( m_sources.m_engine ) {
			const std::string line = "sv_alternateticks " + m_prior;
			m_sources.m_engine->run( line.c_str( ) );
		}
	}

	void DemoStart::block( bool held ) {
		if( held == m_blocked )
			return;

		m_blocked = held;

		if( m_sources.m_engine )
			m_sources.m_engine->block_commands( held );
	}

	void DemoStart::on_shutdown( const client_shutdown_event_t& ) {
		end( );
	}
}
