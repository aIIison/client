#pragma once

#include "abi.h"
#include "callback.h"
#include "console_commands.h"
#include "events.h"
#include "feature_table.h"
#include "run_mode/rules.h"
#include "sdk.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

// run and practice mode (plan section 1, "Honest"): the run badge that says
// how legal the setup is and why, the p2sr_mode command, and the check every
// practice tool makes before it acts. The badge reads the feature table, the
// native mods and the game's own settings: sv_cheats, host_timescale and
// server plugins such as SAR (the default chosen on #96). sv_cheats and
// host_timescale are remembered for the attempt or run going on: one that
// had them stays not legal after they are set back (#911). It also says when
// the client runs as a game test, when a development command was used, and
// when a console variable is outside the rules' command list (#978, rules.h).
// Everything on the game thread; the frame path reads two cvars every frame
// and pushes nothing unless the badge changed. The rules' variables are read
// only when one changes and when Run mode starts.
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
		cheats_earlier,     // sv_cheats was on earlier in the attempt or run going on
		timescale_earlier,  // host_timescale wasn't 1 earlier in it
		game_unknown,
		plugins,
		mods,
		fixes,
		modpacks,            // a modpack the moderators haven't approved is mounted: pending approval (#464, #1013, #1110)
		test_mode,           // started with -p2sr_test, whose commands move and drive players (#978)
		development,         // a development command was refused in this run, or on when it began (#978)
		rules,               // a setting is outside the rules, now or earlier in the run going on (#978, #992)
		development_build,   // the client itself is a development build, whose demos carry the development key (#1055)
		instant_savestates,  // the session started with instant savestates, which replace the game's allocator (#1019)
		count
	};

	// what the game adds to the badge.
	struct game_setup_t {
		bool m_cheats;     // sv_cheats is non-zero
		bool m_timescale;  // host_timescale isn't 1
		bool m_plugins;    // a server plugin (SAR, say) is loaded
		bool m_unknown;    // sv_cheats or host_timescale couldn't be found, so legality can't be vouched for

		// what the attempt or run going on (or the one just finished) had at
		// any point while a map was played.
		bool m_cheats_seen{ };
		bool m_timescale_seen{ };

		bool          m_test_mode{ };           // -p2sr_test: for the whole session
		bool          m_development_build{ };   // the client is a development build: for the whole session (#1055)
		bool          m_instant_savestates{ };  // the session started with instant savestates' hooks: for the whole session (#1019)
		bool          m_instant_next{ };        // the setting asks for them at the next start
		bool          m_restart_possible{ };    // the client can restart the game by itself on this OS
		bool          m_development{ };         // a development command was refused, or was on when Run mode began
		std::uint32_t m_rules{ };               // one bit per entry of rules[] whose value is outside it
		// one bit per entry of rules[] that was outside it at some point while
		// a map was played in the attempt or run going on (#992).
		std::uint32_t m_rules_seen{ };
	};

	// the one-click restart (#1019) a screen offers beside its Run/Practice
	// switch: the session's instant savestates can only change at a start.
	enum class restart_offer_t : std::uint8_t {
		none,
		for_runs,      // this session has instant savestates: start again without them
		with_instant,  // it hasn't, and the setting asks for them: start again with them
	};

	// the badge: a level, the short text the HUD chip and the menu tag show,
	// one bit per reason, one bit per rules[] entry outside the rules, and one
	// per entry inside them now but outside earlier in the run going on. the
	// text is a static string, so a badge is plain data and comparing two
	// costs nothing.
	struct badge_t {
		badge_level_t   m_level;
		const char*     m_text;
		std::uint32_t   m_reasons;
		std::uint32_t   m_rules{ };
		std::uint32_t   m_rules_earlier{ };
		restart_offer_t m_restart{ };

		bool has( reason_t reason ) const noexcept {
			return ( m_reasons >> static_cast< std::uint32_t >( reason ) & 1u ) != 0;
		}
	};

	bool same_badge( const badge_t& left, const badge_t& right ) noexcept;

	// the class the run badge template (theme/run_badge.rml) gives a level:
	// "legal", "unverified", "not-legal" or "practice".
	const char* level_class( badge_level_t level ) noexcept;

	// the reasons that keep an attempt from being saved or submitted. the
	// unverified fixes only show on the badge: they are part of the client,
	// whose approval is a separate matter (#415). test mode only shows too:
	// its attempts never reach the boards anyway (cm::may_upload), and the
	// game tests keep saving theirs in their own user data. a development
	// build only shows too: its attempts keep saving for whoever builds it
	// (#1055). a modpack that isn't approved is pending approval like the
	// fixes, and only shows too (#1110).
	constexpr std::uint32_t counting_reasons( std::uint32_t reasons ) noexcept {
		return reasons & ~( ( 1u << static_cast< std::uint32_t >( reason_t::fixes ) ) | ( 1u << static_cast< std::uint32_t >( reason_t::test_mode ) ) |
		                    ( 1u << static_cast< std::uint32_t >( reason_t::development_build ) ) | ( 1u << static_cast< std::uint32_t >( reason_t::modpacks ) ) );
	}

	// the badge for this mode, these feature values and installs, whether a
	// native mod is loaded, whether a modpack that isn't approved is
	// mounted, and the game's settings. an active pending_approval feature
	// makes it "Unverified fixes on", except the modpacks row: modpacks count
	// only by what is mounted (#464): one that isn't approved marks the run
	// pending approval, named on its own (#1110); approved ones leave it
	// legal.
	badge_t make_badge( run_mode_t              mode,
	                    const feature_values_t& values,
	                    const feature_flags_t&  available,
	                    bool                    unverified_mods,
	                    bool                    unapproved_modpack,
	                    const game_setup_t&     game ) noexcept;

	// the strictest run status of this setup, what Client::run_status( )
	// gives: the feature table's without the modpacks row, and at least
	// pending_approval in Run mode while a modpack that isn't approved is
	// mounted (#1110).
	run_status_t setup_run_status( run_mode_t mode, const feature_values_t& values, const feature_flags_t& available, bool unapproved_modpack ) noexcept;

	// one sentence per reason, for p2sr_status and p2sr_mode.
	const char* reason_text( reason_t reason ) noexcept;

	// a rule's own game value: for a game rule, start (its value when the
	// client first read it) when that lies in [m_min, m_max], else m_value.
	// NaN for start: none was read.
	float game_value( const rule_t& rule, float start ) noexcept;

	// whether value is inside a rule's limits; start as for game_value. a
	// game rule takes its game value and the list's own (m_value).
	bool inside_rule( const rule_t& rule, float value, float start ) noexcept;

	// the allowed value nearest to value: a limit, a whole number for a rule
	// of whole numbers, or the game's own value.
	float nearest_allowed( const rule_t& rule, float value, float start ) noexcept;

	// what the pre-run check sets a value outside the rules to: the rule's
	// best value for a run where it has one, else nearest_allowed( ).
	float fix_value( const rule_t& rule, float value, float start ) noexcept;

	// whether the pre-run check can put it right: everything read from the
	// console, not the tickrate (a launch option).
	bool fixable( const rule_t& rule ) noexcept;

	// a rule's allowed values as the rules give them: "30–999", "0 or 1",
	// "2", "any number", or the game's own value.
	void allowed_text( const rule_t& rule, float start, char* out, std::size_t size ) noexcept;

	// the reason for a rule broken: "fps_max is outside the rules (allowed
	// 30–999)", "rate was changed from the game's 30000 (the rules ban
	// changing it)".
	void rule_text( const rule_t& rule, float start, char* out, std::size_t size ) noexcept;

	// the bit of each rules[] entry whose value is outside it; values and
	// starts hold one value per entry, and a setting the game hasn't (known
	// false) counts as inside.
	std::uint32_t rules_broken( const float* values, const bool* known, const float* starts ) noexcept;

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
		// what an attempt or run had stays on the badge until it resets or
		// starts again, a map loads outside a run, or the mode switches.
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
		// the engine bridge and starts reading the game's settings, for map
		// loads, where it asks the bridge about server plugins, and for the
		// timers' starts and ends, which bound what the badge remembers.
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

		// the first modpack mounted right now that isn't approved, empty for
		// none (#1013); the client hands it in whenever the modpacks change.
		// p2sr_status names it.
		void set_unapproved_modpack( const std::string& name );

		const std::string& unapproved_modpack( ) const noexcept {
			return m_modpack;
		}

		const badge_t& badge( ) const noexcept {
			return m_badge;
		}

		// a game test run (-p2sr_test): not legal for the whole session.
		void set_test_mode( bool test_mode );
		bool test_mode( ) const noexcept {
			return m_game.m_test_mode;
		}

		// the client is a development build (update_check::is_dev_build): not
		// legal for the whole session, since its demos can't be verified (#1055).
		void set_development_build( bool development_build );

		// whether this session started with instant savestates (not legal
		// for the whole session, #1019), whether the setting asks for them at
		// the next start, and whether the client can restart the game itself:
		// together they pick the badge's restart offer.
		void set_instant_savestates( bool session, bool next_start, bool restart_possible );

		// whether a development command's effect is on right now (the
		// debug drawing, coop_spawn_fix's test); asked when Run mode begins
		// and when an attempt starts afresh. null: none is.
		void set_development_source( bool ( *on )( void* context ), void* context );

		// every development command that changes something asks this before
		// it acts (#978): true in practice mode; in run mode it prints one
		// line saying the command is off, marks the badge not legal for the
		// attempt or run going on, and returns false.
		bool allow_development( const char* command, print_fn_t print, void* context );

		// the rules' variables (rules[], null where the game has none and
		// for the tickrate). the first frame finds them and has the engine
		// bridge report every change; tests hand in their own. read now, when
		// each one's start value is kept, and on each change.
		void watch_rules( const con_var_t* const* variables );
		// a console variable was set: read it again when it is one of rules[].
		void variable_changed( const con_var_t* variable );
		// the game's seconds per tick, as a map comes in; 0 or less: unknown.
		void set_tick_interval( float interval );
		// the value of a rules[] entry as last read; 0 when unknown.
		float rule_value( std::size_t index ) const noexcept {
			return index < rule_count ? m_rule_values[ index ] : 0.0f;
		}
		// the value a rules[] entry had when watch_rules( ) first read it;
		// NaN when unknown.
		float rule_start( std::size_t index ) const noexcept {
			return index < rule_count ? m_rule_starts[ index ] : ( std::numeric_limits< float >::quiet_NaN )( );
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
		static void            on_timer_start( void* context, const timer_start_event_t& event );
		static void            on_timer_reset( void* context, const timer_reset_event_t& event );
		static void            on_timer_finish( void* context, const timer_finish_event_t& event );
		static void            on_variable( void* context, const con_var_t* variable );

		// run_mode.cpp
		void connect( );
		void check_variables( );
		void check_rules( );
		void remember_rules( );
		void forget( );
		void refresh( );
		bool development_on( ) const;

		sources_t        m_sources{ };
		bool             m_installed{ };
		run_mode_t       m_mode{ run_mode_t::run };
		feature_values_t m_values{ };
		feature_flags_t  m_available{ };
		bool ( *m_unverified_mods )( void* context ){ };
		void* m_mods_context{ };
		bool ( *m_cheats_allowed )( void* context ){ };
		void* m_cheats_context{ };
		bool ( *m_development_on )( void* context ){ };
		void*        m_development_context{ };
		std::string  m_modpack;
		game_setup_t m_game{ };
		badge_t      m_badge{ };    // no text yet: the first update always hands one out
		std::uint8_t m_running{ };  // one bit per timer_kind_t with an attempt or run going
		bool         m_playing{ };  // a map is in play, not loading: only then is a setting remembered

		// the console: p2sr_mode and the two settings, found on the first frame.
		bool             m_connected{ };
		const char*      m_problem{ };
		std::uint32_t    m_frames{ };
		const con_var_t* m_cheats{ };
		const con_var_t* m_timescale{ };

		// the rules' variables, their values as last read and as first read.
		std::array< const con_var_t*, rule_count > m_rule_variables{ };
		std::array< float, rule_count >            m_rule_values{ };
		std::array< float, rule_count >            m_rule_starts{ };
		bool                                       m_tick_known{ };  // m_rule_values holds the tickrate
	};
}
