#pragma once

#include "events.h"

#include <cstdint>
#include <string>

// single-player demos start aligned (#545). Single-player Portal 2 runs its
// ticks in pairs, one rendered frame for two ticks (sv_alternateticks). A
// demo that starts playing on the other tick of a pair than its recording
// did shows every frame between two of the recorded ones, so playback looks
// laggy and stutters. The fix, as SourceAutoRecord's sar_demo_remove_broken
// does it (docs/re/demo_playback.md, "Starting a demo aligned"): a couple of
// ticks in, the demo goes back to tick 1; once that skip is done, when the
// playback tick has the parity of the demo's first packet tick,
// sv_alternateticks is 0 for one tick, which shifts the pairs, and goes back
// as soon as the parity flips, or after start_hold_frames frames without a
// flip, when the demo starts unaligned. Meanwhile the demo's own console commands are
// held, and nothing treats the demo as started (the timer, the CM HUD, the
// playback controls, test captures) until the fix is done. Coop demos
// (one tick a frame there, measured for #715; demo_timing.h evens those out) and a game whose sv_alternateticks is 0 are left
// alone. sv_alternateticks always goes back to its value from before.
//
// a seek (any demo_gototick, back, ahead or a frame step) can land on the
// other tick of a pair again (#646). from then on the fix watches the
// playback tick: when the demo runs on in pairs of the wrong parity, the
// ticks are held for a tick again, the demo's commands with them. Nothing
// else waits for that; the demo has started long since.
namespace p2sr::demos {
	// ---- the fix's steps, pure so the tests can drive them ----------------------

	// frames without playback (loading ones not counted) before the fix
	// gives up: before the demo first plays, and once it played (a reload,
	// as the timer's watch_start_frames and watch_gap_frames).
	inline constexpr std::uint32_t start_wait_frames{ 300 };
	inline constexpr std::uint32_t start_gap_frames{ 60 };
	// frames after asking for the skip back before taking it as done without
	// a reload having shown.
	inline constexpr std::uint32_t start_reload_frames{ 30 };
	// frames on one tick (a paused demo) before the fix goes on without
	// waiting for the tick to move.
	inline constexpr std::uint32_t start_still_frames{ 30 };
	// frames held without the parity flipping before the fix lets go and
	// the demo starts unaligned. at a few frames a second every frame ran an
	// even number of ticks (mostly 12) whatever sv_alternateticks was (#568),
	// so the held tick never showed; at a normal rate the parity flips on
	// the next frame.
	inline constexpr std::uint32_t start_hold_frames{ 30 };
	// console commands act a frame or two late, so at 60 frames a second a
	// hold can last two ticks and change nothing. after the start, or a seek,
	// it is tried this often, letting go after another number of frames each
	// time.
	inline constexpr std::uint32_t start_tries{ 8 };
	// ticks past the first packet tick before the skip back, as SAR does.
	inline constexpr std::int32_t start_skip_after{ 2 };

	enum class start_phase_t : std::uint8_t {
		off,       // nothing to align
		waiting,   // the demo loads and plays its first ticks
		skipping,  // the skip back to tick 1 is asked for; its reload hasn't shown yet
		settling,  // the demo plays again; waiting for the skip to end
		aligning,  // sv_alternateticks is 0 until the tick's parity flips
		playing,   // started; held again when a seek left it on the wrong tick
		jumping,   // a jump of the playback controls: held until it runs on aligned (#1130)
	};

	// what the fix asks for after a frame.
	enum class start_action_t : std::uint8_t {
		none,
		skip,       // demo_resume; demo_gototick 1
		hold,       // sv_alternateticks 0
		release,    // sv_alternateticks back to its value from before
		finish,     // aligned (or as aligned as it gets): the demo counts as started
		unaligned,  // held for start_hold_frames without a flip: let go, the demo counts as started
		realigned,  // aligned again after a seek
		landed,     // a jump runs on aligned: sv_alternateticks back
		abandon,    // the demo stopped or never played: nothing more to do
	};

	// what the fix sees each frame.
	struct start_frame_t {
		bool         m_playing;   // a demo plays and no map loads
		bool         m_loading;   // a map loads (the demo's own, or its reload)
		bool         m_skipping;  // the demo player skips ahead to a tick
		std::int32_t m_tick;      // the demo's playback tick, while playing
	};

	struct start_fix_t {
		start_phase_t m_phase{ start_phase_t::off };
		std::int32_t  m_first_tick{ };  // the demo's first packet tick
		std::int32_t  m_last_tick{ -1 };
		std::uint32_t m_idle{ };    // frames without playback, loading ones not counted
		std::uint32_t m_frames{ };  // frames since the skip was asked for, then since the hold
		std::uint32_t m_still{ };   // frames on the same tick
		bool          m_seen{ };    // the demo played
		bool          m_again{ };   // the demo started before: this is for a seek
		std::uint32_t m_tries{ };   // holds since the start or the last seek
		std::int32_t  m_target{ };  // the tick a jump goes to
	};

	// a new demo to align, whose first packet tick is first_tick.
	void begin_start_fix( start_fix_t& fix, std::int32_t first_tick ) noexcept;

	// one frame of the fix. a seek of someone else's (a reload, or a skip)
	// before the skip back takes its place; one while sv_alternateticks is
	// held releases it and checks the parity again once playback is back.
	// later, a pair (an even number of ticks) that ends on the wrong parity
	// is what starts a hold, so a paused demo and its frame steps never do.
	start_action_t start_fix_step( start_fix_t& fix, const start_frame_t& frame ) noexcept;

	// ---- jumps that land aligned (#1130) -------------------------------------------

	// where a jump lands in a demo that plays its ticks in pairs depends on
	// how the engine's frames fall around the skip, not only on its target
	// (docs/re/demo_playback.md, "Jumps that land aligned"). so a jump of
	// the playback controls (a seek, a skip, a frame step, back to the start)
	// holds sv_alternateticks at 0 from the moment it's asked for: the demo
	// then plays one tick a frame from the tick it lands on, and the hold
	// lets go in time for the next of those ticks to be an aligned one (the
	// command acts a frame late). the pairs after it are the right way round.

	// the parity of the ticks the controls aim a jump at: the first packet
	// tick's, so a paused jump shows the tick the demo plays on from.
	std::int32_t aligned_parity( std::int32_t first_tick ) noexcept;

	// the tick a jump to target lands on: target kept inside the demo (0 to
	// total; total 0 is unknown and leaves only the lower bound) and, with a
	// parity (0 even, 1 odd; -1 any), moved to the nearest tick of it in the
	// jump's direction: up going forward (direction > 0), down going back or
	// nowhere. at an end the nearest tick of the parity inside the demo.
	std::int32_t aligned_tick( std::int32_t target, std::int32_t direction, std::int32_t parity, std::int32_t total ) noexcept;

	// a jump to target starts, in a demo the fix started (or is aligning
	// again after a seek): true when it should hold; false while the start
	// is still being aligned or no fix runs.
	bool begin_jump( start_fix_t& fix, std::int32_t target ) noexcept;

	// ---- the feature --------------------------------------------------------------

	// what the engine bridge provides (engine_demo_player.h).
	class StartFixEngine {
	public:
		virtual ~StartFixEngine( ) = default;

		// the demo player is there to drive.
		virtual bool         ready( )                    = 0;
		virtual std::int32_t playback_tick( )            = 0;
		virtual bool         skipping( )                 = 0;
		virtual void         block_commands( bool held ) = 0;
		// sv_alternateticks as text; "" when it can't be read.
		virtual std::string alternate_ticks( )              = 0;
		virtual bool        run( const char* command_line ) = 0;
	};

	struct demo_start_sources_t {
		Events*         m_events;
		StartFixEngine* m_engine;  // null: every demo starts as it is

		// the demo counts as started: tick is its playback tick on this frame
		// (0 for a demo that wasn't aligned: it counts from its first frame).
		// called from play( ) for those, else from a frame listener that runs
		// before the timer's, so the timer bases on the same frame.
		void ( *m_started )( void* context, const char* path, std::int32_t tick );
		void* m_context;
	};

	class DemoStart {
	public:
		DemoStart( ) = default;
		~DemoStart( );
		DemoStart( const DemoStart& )            = delete;
		DemoStart& operator=( const DemoStart& ) = delete;

		// false without events or room for the frame listener. install it
		// before the timer, so started( ) reaches the timer on the frame the
		// fix ends.
		bool install( const demo_start_sources_t& sources );
		// a fix running ends: sv_alternateticks back, the demo's commands free.
		void remove( );

		// the client plays the demo at path (it was just asked for): a
		// single-player one starts aligned, any other at once. a fix still
		// running for the demo before ends first. while no fix runs, the
		// frame listener is one branch.
		void play( const char* path );

		// the parity the playing demo's jumps land on (aligned_parity); -1
		// for a demo that doesn't play its ticks in pairs, or none.
		std::int32_t seek_parity( ) const noexcept {
			return m_fix.m_phase != start_phase_t::off ? aligned_parity( m_fix.m_first_tick ) : -1;
		}

		// a jump of the playback controls to tick is about to run: held to
		// one tick a frame until it runs on an aligned tick (begin_jump).
		void jump( std::int32_t tick );

		// a demo is being aligned and doesn't count as started yet.
		bool starting( ) const noexcept {
			return m_fix.m_phase != start_phase_t::off && m_fix.m_phase != start_phase_t::playing && !m_fix.m_again;
		}

	private:
		// ends the fix: sv_alternateticks back, the demo's commands free.
		void end( );
		void release( );
		void block( bool held );
		void started( std::int32_t tick );
		void act( start_action_t action, std::int32_t tick );

		static void on_frame( void* context, const frame_event_t& event );
		static void on_shutdown( void* context, const client_shutdown_event_t& event );

		demo_start_sources_t m_sources{ };
		start_fix_t          m_fix{ };
		std::string          m_path;
		std::string          m_prior;       // sv_alternateticks before the fix
		bool                 m_held{ };     // sv_alternateticks is 0 because of the fix
		bool                 m_blocked{ };  // the demo's console commands are held
	};
}
