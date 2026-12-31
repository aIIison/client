#pragma once

#include "callback.h"
#include "component.h"
#include "console_commands.h"
#include "events.h"
#include "feature_table.h"
#include "run/rules.h"
#include "tier1/convar.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

// run and practice mode: the run badge, which says how legal the setup is and why, and the check every practice tool
// makes first. what the attempt or run had is remembered, so one with cheats stays not legal after they are set back.
// game thread only; a frame reads two cvars, the rules' settings only on a change.
namespace p2sr {
	class EngineBridge;
}

namespace p2sr::run_mode {
	// how legal the setup is.
	enum class badge_level_t : std::uint8_t {
		legal,
		unverified,  // nothing changes gameplay, but not everything is approved. the run counts
		not_legal,   // something changes gameplay, or nobody can vouch that nothing does
		practice,    // practice mode is never legal
	};

	// every reason the badge can give, in the order p2sr_status lists them.
	enum class reason_t : std::uint8_t {
		practice,
		cheats,
		timescale,
		cheats_earlier,     // sv_cheats was on earlier in the attempt or run going on
		timescale_earlier,  // host_timescale wasn't 1 earlier in it
		practice_earlier,   // Practice mode was on earlier in it
		game_unknown,
		plugins,
		mods,
		content_mods,  // a content mod that isn't approved is loaded: unverified, the run still counts
		fixes,
		modpacks,            // a modpack Run mode doesn't allow is mounted: unverified, the run still counts
		test_mode,           // started with -p2sr_test, whose commands move and drive players
		development,         // a development command was refused in this run, or on when it began
		rules,               // a setting is outside the rules, now or earlier in the run going on
		development_build,   // the client itself is a development build, whose demos carry the development key
		instant_savestates,  // the session started with instant savestates, which replace the game's allocator
		count
	};

	// a reason's place in a mask of them.
	constexpr std::uint32_t reason_bit( reason_t reason ) noexcept {
		return 1u << static_cast< std::uint32_t >( reason );
	}

	// what an attempt or run had at any point, which marks it also after it was set back.
	struct run_history_t {
		// while a map was played: sv_cheats, a host_timescale other than 1, and one bit per entry of rules[] outside it.
		bool          m_cheats{ };
		bool          m_timescale{ };
		std::uint32_t m_rules{ };

		bool m_practice{ };     // Practice mode was on in it, also between its maps
		bool m_development{ };  // a development command was refused in it, or was on when it or Run mode began
	};

	// what the game adds to the badge.
	struct game_setup_t {
		bool m_cheats;     // sv_cheats is non-zero
		bool m_timescale;  // host_timescale isn't 1
		bool m_plugins;    // a server plugin (SAR, say) is loaded
		bool m_unknown;    // sv_cheats or host_timescale couldn't be found, so legality can't be vouched for

		run_history_t m_history{ };  // of the attempt or run the badge is about: the one going on or just finished

		bool m_test_mode{ };           // -p2sr_test: for the whole session
		bool m_development_build{ };   // the client is a development build: for the whole session
		bool m_instant_savestates{ };  // the session started with instant savestates' hooks: for the whole session
		bool m_restart_possible{ };    // the client can restart the game by itself on this OS
		bool m_content_mods{ };        // a content mod that isn't approved is loaded

		std::uint32_t m_rules{ };  // one bit per entry of rules[] whose value is outside it
	};

	// the one-click restart a screen offers beside its Run/Practice
	// switch: the session's instant savestates can only change at a start.
	enum class restart_offer_t : std::uint8_t {
		none,
		for_runs,      // this session has instant savestates: start again without them
		with_instant,  // it hasn't: start again with them, for that game only
	};

	// the badge: a level, the short text the HUD chip and the menu tag show, one bit per reason, one bit per rules[]
	// entry outside the rules, and one per entry inside them now but outside earlier in the run going on. the text is
	// a static string, so a badge is plain data and comparing two costs nothing.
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

	// the reasons that keep an attempt from being saved or submitted. the others only show on the badge: unverified
	// fixes, content mods and modpacks (the run submits, unverified), test mode (cm::may_upload keeps it off the boards),
	// a development build, which keeps saving, and Practice earlier in the run, which the timers remember themselves.
	constexpr std::uint32_t counting_reasons( std::uint32_t reasons ) noexcept {
		return reasons & ~( reason_bit( reason_t::practice_earlier ) | reason_bit( reason_t::content_mods ) |
		                    reason_bit( reason_t::fixes ) | reason_bit( reason_t::modpacks ) |
		                    reason_bit( reason_t::test_mode ) | reason_bit( reason_t::development_build ) );
	}

	// the badge for this mode, these feature values and installs, the native mods and modpacks loaded, and the game's
	// settings. an active pending_approval feature makes it "Unverified fixes on". unapproved_modpack: one Run mode
	// doesn't allow is mounted, which makes the run unverified, never not legal.
	badge_t make_badge( run_mode_t mode, const feature_values_t& values, const feature_flags_t& available,
	                    bool unverified_mods, bool unapproved_modpack, const game_setup_t& game ) noexcept;

	// the strictest run status of this setup, what Client::run_status( )
	// gives: the strictest status in the feature table (modpacks count by
	// what is mounted, on the badge).
	run_status_t setup_run_status( run_mode_t mode, const feature_values_t& values,
	                               const feature_flags_t& available ) noexcept;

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

	class RunMode : public SelfAdding< RunMode, Component > {
	public:
		// sv_cheats and host_timescale are read this often: every frame, so a setting changed for a moment still marks
		// the running attempt; a check is two reads of a cvar. what a run had stays on the badge until it resets or
		// starts again, a map loads after its end, or the mode switches, which leaves only that Practice was on in it.
		static constexpr std::uint32_t check_interval_frames{ 1 };

		struct sources_t {
			Events*       m_events;  // null: no game settings
			EngineBridge* m_engine;  // null: the same; the console and plugins come from it

			void ( *m_set_mode )( void* context, run_mode_t mode );    // p2sr_mode switches through the client
			void ( *m_badge )( void* context, const badge_t& badge );  // the badge changed
			void* m_context;

			bool ( *m_in_lobby )( void* context ){ };  // the coop lobby is open; null: never
		};

		RunMode( );
		~RunMode( ) override;

		void install( ) override;
		void follow( ) override;
		void first_frame( ) override;  // p2sr_mode

		// -- for the rest of the client (run_mode_client.cpp) --

		bool in_run_mode( ) const;

		// every screen's Play starts in Run mode, whatever the mode was. Practice switches to practice mode, and Continue
		// keeps the mode.
		void play_in_run_mode( );

		// practice for one start: Run mode is back once the player is at the main menu again, or left the coop lobby
		// without a start. practice that is on already stays.
		void practise_until_menu( );

		// and right away, when that start didn't work.
		void end_visit( );

		// a run's timer goes: a challenge mode attempt or a fullgame run, in either mode.
		bool timer_running( ) const;

		// why an attempt or a fullgame run doesn't count, as reason bits. without run mode nothing vouches for one.
		std::uint32_t attempt_not_legal( ) const noexcept;
		std::uint32_t fullgame_not_legal( ) const noexcept;

		// a development command asks before it acts (allow_development); the console says when it may not.
		bool may_develop( const char* command );

		// -- what it is made of, for the tests too --

		// listens for the first frame, where it starts reading the game's settings, for map loads, where it asks the
		// bridge about server plugins, and for the timers' starts and ends, which bound what the badge remembers.
		bool install( const sources_t& sources );
		void remove( ) override;

		bool installed( ) const noexcept {
			return m_installed;
		}

		// the client's mode or features changed: the badge is computed again
		// and handed to m_badge if it changed.
		void update( run_mode_t mode, const feature_values_t& values, const feature_flags_t& available );

		// whether an unverified native mod is loaded, and whether a content mod that isn't approved is; the client
		// connects the mod loader. null: none is.
		void set_mods_source( bool ( *native )( void* context ), bool ( *content )( void* context ), void* context );

		// whether the run's category allows sv_cheats right now: Solo
		// Co-op's robot switch needs it, and the rules allow it for that
		// category only. asked only while sv_cheats is on. null: never.
		void set_cheats_source( bool ( *allowed )( void* context ), void* context );

		// whether load_uncap holds fps_max at 0 right now, which isn't the player's cap. it can hold it into a map's
		// first frame. null: never.
		void set_load_uncap_source( bool ( *lifted )( void* context ), void* context );

		// the game's sv_cheats and host_timescale. the first frame finds
		// them; tests hand in their own. a null one leaves the badge
		// unverified, since nothing can vouch for it.
		void watch( const sdk::ConVar* cheats, const sdk::ConVar* timescale );

		// the server plugins loaded right now; map loads look again.
		void set_plugins( bool loaded );

		// the first modpack mounted right now that Run mode doesn't allow,
		// empty for none; the client hands it in whenever the
		// modpacks change. p2sr_status names it.
		void set_unapproved_modpack( const std::string& name );

		const std::string& unapproved_modpack( ) const noexcept {
			return m_modpack;
		}

		const badge_t& badge( ) const noexcept {
			return m_badge;
		}

		// why the attempt or run of this timer doesn't count, also while the badge is about the other one.
		std::uint32_t not_counting( timer_kind_t timer ) const noexcept {
			return counting_reasons( m_runs[ static_cast< std::size_t >( timer ) ].m_reasons );
		}

		// a game test run (-p2sr_test): not legal for the whole session.
		void set_test_mode( bool test_mode );
		bool test_mode( ) const noexcept {
			return m_game.m_test_mode;
		}

		// the client is a development build (update_check::dev_build): not
		// legal for the whole session, since its demos can't be verified.
		void set_development_build( bool development_build );

		// whether this session started with instant savestates (not legal
		// for the whole session) and whether the client can restart
		// the game itself: together they pick the badge's restart offer.
		void set_instant_savestates( bool session, bool restart_possible );

		// whether a development command's effect is on right now (the
		// debug drawing, coop_spawn_fix's test); asked when Run mode begins
		// and when an attempt starts afresh. null: none is.
		void set_development_source( bool ( *on )( void* context ), void* context );
		bool development_on( ) const;

		// every development command that changes something asks this before it acts: true in practice mode; in run
		// mode it prints one line saying the command is off, marks the badge not legal for the attempt or run going
		// on, and returns false.
		bool allow_development( const char* command, print_fn_t print, void* context );

		// the rules' variables (rules[], null where the game has none and for the tickrate). the first frame finds
		// them and has the engine bridge report every change; tests hand in their own. read now, when each one's start
		// value is kept, and on each change.
		void watch_rules( const sdk::ConVar* const* variables );

		// a console variable was set: read it again when it is one of rules[].
		void variable_changed( const sdk::ConVar* variable );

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
		// run_mode_client.cpp: what the badge judges a run by besides the game's settings, and who shows it.
		void judge_runs( );
		void show_badge( const badge_t& badge );

		// what development commands changed: whether any of it is on, and the end of all of it, their logs too. every
		// override of theirs belongs in both.
		bool commands_left_on( ) const;
		void end_development( );

		void on_frame( const frame_event_t& event );
		void on_map_loaded( const map_loaded_event_t& event );
		void on_timer_start( const timer_start_event_t& event );
		void on_timer_reset( const timer_reset_event_t& event );
		void on_timer_finish( const timer_finish_event_t& event );
		void on_variable( const sdk::ConVar* variable );

		void connect( );
		void check_variables( );
		void check_rules( );
		void remember_rules( );
		void forget_ended( );
		void follow_visit( const game_state_t& state );
		void refresh( );

		// an attempt or run of one of the timers: what it had, and the reasons its badge has.
		struct run_t {
			bool          m_going{ };
			run_history_t m_history{ };
			std::uint32_t m_reasons{ };
		};

		run_t&        run_of( timer_kind_t timer ) noexcept;
		run_history_t new_history( ) const;

		// each setting outside the rules on a line of its own, now or earlier in the run.
		void print_rules( print_fn_t print, void* context ) const;

		sources_t        m_sources{ };
		bool             m_installed{ };
		run_mode_t       m_mode{ run_mode_t::run };
		feature_values_t m_values{ };
		feature_flags_t  m_available{ };
		bool ( *m_unverified_mods )( void* context ){ };
		bool ( *m_unapproved_content )( void* context ){ };
		void* m_mods_context{ };
		bool ( *m_cheats_allowed )( void* context ){ };
		void* m_cheats_context{ };
		bool ( *m_load_uncapped )( void* context ){ };
		void* m_load_uncap_context{ };
		bool ( *m_development_on )( void* context ){ };
		void*        m_development_context{ };
		std::string  m_modpack;
		game_setup_t m_game{ };
		badge_t      m_badge{ };  // no text yet: the first update always hands one out

		// practice that goes with one start (practise_until_menu).
		enum class visit_t : std::uint8_t {
			none,
			begins,  // still at the menu the start came from
			away,    // in a map, or in the lobby
			back,    // at the menu for a frame, which can also be on the way to the next map
		};

		visit_t m_visit{ };
		bool    m_playing{ };  // a map is in play, not loading: only then is a setting remembered

		// one for each timer_kind_t: a full game run can stay open while challenge mode attempts come and go.
		std::array< run_t, 2 > m_runs{ };
		bool                   m_challenge{ };  // a challenge mode map: the badge is about the attempt, not the run

		// the game's two settings, found on the first frame.
		bool               m_connected{ };
		std::uint32_t      m_frames{ };
		const sdk::ConVar* m_cheats{ };
		const sdk::ConVar* m_timescale{ };

		// the rules' variables, their values as last read and as first read.
		std::array< const sdk::ConVar*, rule_count > m_rule_variables{ };
		std::array< float, rule_count >              m_rule_values{ };
		std::array< float, rule_count >              m_rule_starts{ };
		bool                                         m_tick_known{ };  // m_rule_values holds the tickrate
	};
}
