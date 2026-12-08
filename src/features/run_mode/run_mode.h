#pragma once

#include "abi.h"
#include "callback.h"
#include "console_commands.h"
#include "events.h"
#include "feature_table.h"
#include "sdk.h"

#include <cstddef>
#include <cstdint>

// run and practice mode (plan section 1, "Honest"): the run badge that says
// how legal the setup is and why, the p2sr_mode command, and the check every
// practice tool makes before it acts. The badge reads the feature table, the
// native mods and the game's own settings: sv_cheats, host_timescale and
// server plugins such as SAR (the default chosen on #96). Everything on the
// game thread; the frame path reads two cvars every frame and pushes
// nothing unless the badge changed.
namespace p2sr {
	class EngineBridge;
}

namespace p2sr::run_mode {
	// how legal the setup is.
	enum class badge_level_t : std::uint8_t {
		legal,
		unverified,  // nothing changes gameplay, but not everything is approved
		not_legal,   // the game's own settings change gameplay
		practice,    // practice mode is never legal
	};

	// every reason the badge can give, in the order p2sr_status lists them.
	enum class reason_t : std::uint8_t {
		practice,
		cheats,
		timescale,
		game_unknown,
		plugins,
		mods,
		fixes,
		modpacks,  // a modpack is mounted (#464)
		count
	};

	// what the game adds to the badge.
	struct game_setup_t {
		bool m_cheats;     // sv_cheats is non-zero
		bool m_timescale;  // host_timescale isn't 1
		bool m_plugins;    // a server plugin (SAR, say) is loaded
		bool m_unknown;    // sv_cheats or host_timescale couldn't be found, so legality can't be vouched for
	};

	// the badge: a level, the short text the HUD chip and the menu tag show,
	// and one bit per reason. the text is a static string, so a badge is
	// plain data and comparing two costs nothing.
	struct badge_t {
		badge_level_t m_level;
		const char*   m_text;
		std::uint32_t m_reasons;

		bool has( reason_t reason ) const noexcept {
			return ( m_reasons >> static_cast< std::uint32_t >( reason ) & 1u ) != 0;
		}
	};

	bool same_badge( const badge_t& left, const badge_t& right ) noexcept;

	// the class the run badge template (theme/run_badge.rml) gives a level:
	// "legal", "unverified", "not-legal" or "practice".
	const char* level_class( badge_level_t level ) noexcept;

	// the reasons that keep an attempt from being saved or submitted. the
	// unverified fixes and the modpacks awaiting approval only show on the
	// badge: they are part of the client, whose approval is a separate
	// matter (#415).
	constexpr std::uint32_t counting_reasons( std::uint32_t reasons ) noexcept {
		return reasons & ~( ( 1u << static_cast< std::uint32_t >( reason_t::fixes ) ) | ( 1u << static_cast< std::uint32_t >( reason_t::modpacks ) ) );
	}

	// the badge for this mode, these feature values and installs, whether a
	// native mod is loaded, whether a modpack is mounted, whether a display
	// adjustment awaiting approval is on, and the game's settings. an active
	// pending_approval feature (no_viewmodel_shadow, say) makes it "Unverified fixes
	// on", and so does an unverified display adjustment (Render scale below
	// 100% or Intensity other than 1, #497), except the modpacks row:
	// modpacks count only while one is mounted, with their own reason (#464).
	badge_t make_badge( run_mode_t              mode,
	                    const feature_values_t& values,
	                    const feature_flags_t&  available,
	                    bool                    unverified_mods,
	                    bool                    modpacks_mounted,
	                    bool                    display_unverified,
	                    const game_setup_t&     game ) noexcept;

	// the strictest run status of this setup, what Client::run_status( )
	// gives: the feature table's, with the modpacks row counted only while a
	// modpack is mounted, mounted ones counting even while the row waits to
	// take them out, and an unverified display adjustment as pending_approval.
	run_status_t setup_run_status( run_mode_t mode, const feature_values_t& values, const feature_flags_t& available, bool modpacks_mounted, bool display_unverified ) noexcept;

	// one sentence per reason, for p2sr_status and p2sr_mode.
	const char* reason_text( reason_t reason ) noexcept;

	// "run" or "practice"; false for anything else.
	bool parse_mode( const char* text, run_mode_t& mode ) noexcept;

	// every practice tool calls this before it acts: true in practice mode;
	// in run mode it prints the one message that says why the tool is off
	// and how to switch, and returns false.
	bool require_practice( run_mode_t mode, const char* tool );

	class RunMode {
	public:
		// sv_cheats and host_timescale are read this often: every frame, so
		// a setting changed for a moment still marks the running attempt as
		// not counting (#326). each check is two reads of a cvar's value.
		static constexpr std::uint32_t check_interval_frames{ 1 };

		struct sources_t {
			Events*       m_events;                                    // null: no game settings, no p2sr_mode
			EngineBridge* m_engine;                                    // null: the same; the console and plugins come from it
			void ( *m_set_mode )( void* context, run_mode_t mode );    // p2sr_mode switches through the client
			void ( *m_badge )( void* context, const badge_t& badge );  // the badge changed
			void* m_context;
		};

		RunMode( ) = default;
		~RunMode( );
		RunMode( const RunMode& )            = delete;
		RunMode& operator=( const RunMode& ) = delete;

		// listens for the first frame, where it registers p2sr_mode with
		// the engine bridge and starts reading the game's settings, and for
		// map loads, where it asks the bridge about server plugins.
		bool install( const sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// the client's mode or features changed: the badge is computed again
		// and handed to m_badge if it changed.
		void update( run_mode_t mode, const feature_values_t& values, const feature_flags_t& available );

		// whether a native mod is loaded; the client connects the mod loader.
		// null: none is.
		void set_mods_source( bool ( *unverified )( void* context ), void* context );

		// whether the run's category allows sv_cheats right now: Solo
		// Co-op's robot switch needs it, and the rules allow it for that
		// category only (#401). asked only while sv_cheats is on. null: never.
		void set_cheats_source( bool ( *allowed )( void* context ), void* context );

		// the game's sv_cheats and host_timescale. the first frame finds
		// them; tests hand in their own. a null one leaves the badge
		// unverified, since nothing can vouch for it.
		void watch( const con_var_t* cheats, const con_var_t* timescale );

		// the server plugins loaded right now; map loads look again.
		void set_plugins( bool loaded );

		// whether a modpack is mounted right now; the client hands it in
		// whenever the modpacks change.
		void set_modpacks_mounted( bool mounted );

		// whether a display adjustment awaiting approval is on (Render scale
		// below 100%, Intensity other than 1; #497), read every frame with
		// sv_cheats. null: never.
		void set_display_source( bool ( *unverified )( void* context ), void* context );

		const badge_t& badge( ) const noexcept {
			return m_badge;
		}

		// p2sr_mode [run|practice]: arguments counts the command's name.
		// with a mode it switches, then it prints the mode and the badge;
		// anything else prints the usage.
		void mode_command( int arguments, const char* argument, print_fn_t print, void* context );

		// p2sr_status: the badge and every reason, one line each.
		void print_status( print_fn_t print, void* context ) const;

	private:
		static RunMode* m_instance;

		static void P2SR_CDECL ModeCommand( const sdk::CCommand& command );
		static void            on_frame( void* context, const frame_event_t& event );
		static void            on_map_loaded( void* context, const map_loaded_event_t& event );

		// run_mode.cpp
		void connect( );
		void check_variables( );
		void refresh( );

		sources_t        m_sources{ };
		bool             m_installed{ };
		run_mode_t       m_mode{ run_mode_t::run };
		feature_values_t m_values{ };
		feature_flags_t  m_available{ };
		bool ( *m_unverified_mods )( void* context ){ };
		void* m_mods_context{ };
		bool ( *m_cheats_allowed )( void* context ){ };
		void* m_cheats_context{ };
		bool  m_modpacks{ };
		bool ( *m_display_unverified )( void* context ){ };
		void*        m_display_context{ };
		bool         m_display{ };
		game_setup_t m_game{ };
		badge_t      m_badge{ };  // no text yet: the first update always hands one out

		// the console: p2sr_mode and the two settings, found on the first frame.
		bool             m_connected{ };
		const char*      m_problem{ };
		std::uint32_t    m_frames{ };
		const con_var_t* m_cheats{ };
		const con_var_t* m_timescale{ };
	};
}
