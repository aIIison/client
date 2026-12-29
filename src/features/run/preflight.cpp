#include "preflight.h"

#include "text.h"

#include <cstdio>

// turns the run badge's reasons into the check's lines: what is wrong, what it means and what fixes it.
namespace p2sr::preflight {
	namespace {
		using run_mode::reason_t;

		// fills the lines in order, dropping what doesn't fit.
		class LineWriter {
		public:
			LineWriter( line_t* lines, std::size_t capacity ) noexcept
			    : m_lines( lines ), m_capacity( lines ? capacity : 0 ) {
			}

			line_t* add( fix_t fix, bool counts, const char* title, const char* note, const char* button ) noexcept {
				if( m_count >= m_capacity )
					return nullptr;

				// a line about no feature and no rule, which holds a start.
				line_t& line   = m_lines[ m_count ];
				line           = { };
				line.m_index   = static_cast< std::int32_t >( m_count );
				line.m_fix     = static_cast< std::int32_t >( fix );
				line.m_feature = -1;
				line.m_rule    = -1;
				line.m_counts  = counts;
				line.m_can_fix = fix != fix_t::none;
				line.m_holds   = true;

				// its words.
				copy_text( line.m_title, title );
				copy_text( line.m_note, note );
				copy_text( line.m_button, button );
				++m_count;

				return &line;
			}

			std::size_t count( ) const noexcept {
				return m_count;
			}

		private:
			line_t*     m_lines;
			std::size_t m_capacity;
			std::size_t m_count{ };
		};

		constexpr const char* next_start   = "Next start";
		constexpr const char* next_attempt = "Next attempt";

		// a line without a button: what clears it, and when.
		void wait( line_t* line, const char* note, const char* when ) noexcept {
			if( !line )
				return;

			line->m_can_fix = false;
			copy_text( line->m_note, note );
			copy_text( line->m_when, when );
		}

		// a line about the run so far. the next attempt starts without it, so it
		// holds a start only when that start doesn't clear it (stays).
		void add_earlier( LineWriter& writer, const char* title, const char* note, bool stays ) noexcept {
			line_t* line = writer.add( fix_t::none, true, title, "", "" );
			wait( line, note, next_attempt );

			if( line )
				line->m_holds = stays;
		}

		// "Unverified fixes on" is any active pending row.
		void add_fixes( const setup_t& setup, LineWriter& writer ) {
			const std::size_t before = writer.count( );

			for( std::size_t index = 0; index < feature_count( ); ++index ) {
				const auto which = static_cast< feature_t >( index );

				if( feature_rows( )[ index ].m_run_status != run_status_t::pending_approval )
					continue;

				if( !feature_active( which, setup.m_values[ index ], setup.m_available[ index ], setup.m_mode ) )
					continue;

				line_t* line = writer.add( fix_t::feature_off, false, feature_rows( )[ index ].m_name,
				                           "Verifiers haven't approved it yet. Times still count.", "Turn off" );
				if( line )
					line->m_feature = static_cast< std::int32_t >( index );
			}

			// the badge saw something this can't name: say so rather than nothing.
			if( writer.count( ) == before )
				writer.add( fix_t::none, false, "Unverified fixes on",
				            "Something verifiers haven't approved yet is on. Times still count.", "" );
		}

		// one line per setting outside the rules: its button sets the value fix_value gives. the tickrate is a
		// launch option, and a setting outside earlier in the run keeps marking it: those wait.
		void add_rules( const setup_t& setup, LineWriter& writer ) {
			for( std::size_t index = 0; index < run_mode::rule_count; ++index ) {
				const bool now     = ( setup.m_badge.m_rules >> index & 1u ) != 0;
				const bool earlier = ( setup.m_badge.m_rules_earlier >> index & 1u ) != 0;
				if( !now && !earlier )
					continue;

				// what the rules allow, and what the button would set.
				const run_mode::rule_t& rule  = run_mode::rules[ index ];
				const float             start = setup.m_rule_starts[ index ];
				const float             to    = run_mode::fix_value( rule, setup.m_rule_values[ index ], start );
				char                    allowed[ 32 ];
				char                    title[ 48 ];
				char                    note[ 160 ];
				char                    button[ 32 ];
				run_mode::allowed_text( rule, start, allowed, sizeof( allowed ) );

				// set back already: only a new attempt clears it.
				if( earlier ) {
					std::snprintf( title, sizeof( title ), "%s changed in this run", rule.m_name );
					add_earlier( writer, title,
					             "It was outside the rules during this run, so the run doesn't count even with it back "
					             "now. Start a new attempt.",
					             setup.m_run_goes_on );
					continue;
				}

				// the tickrate: only the next start clears it.
				if( !run_mode::fixable( rule ) ) {
					std::snprintf( note, sizeof( note ),
					               "The game runs at %g ticks a second; the rules keep it at %s. Start the game "
					               "without -tickrate.",
					               static_cast< double >( setup.m_rule_values[ index ] ), allowed );
					wait( writer.add( fix_t::none, true, "Tickrate changed", "", "" ), note, next_start );
					continue;
				}

				// else a line with a button.
				switch( rule.m_kind ) {
				case run_mode::rule_kind_t::finite:
					std::snprintf( title, sizeof( title ), "%s isn't a number", rule.m_name );
					std::snprintf( note, sizeof( note ),
					               "The rules ban NaN and infinite values, so no attempt counts." );
					break;
				case run_mode::rule_kind_t::game:
					std::snprintf( title, sizeof( title ), "%s was changed", rule.m_name );
					std::snprintf( note, sizeof( note ),
					               "The rules ban changing it from the game's %s, so no attempt counts.", allowed );
					break;
				case run_mode::rule_kind_t::range:
				case run_mode::rule_kind_t::tickrate:
					std::snprintf( title, sizeof( title ), "%s is outside the rules", rule.m_name );
					std::snprintf( note, sizeof( note ), "The rules allow %s, so no attempt counts.", allowed );
					break;
				}

				std::snprintf( button, sizeof( button ), "Set to %g", static_cast< double >( to ) );

				if( line_t* line = writer.add( fix_t::rule_value, true, title, note, button ) ) {
					line->m_rule  = static_cast< std::int32_t >( index );
					line->m_value = to;
				}
			}
		}

		// what the player set in the game: the mode, cheats and the speed.
		void add_game_settings( const setup_t& setup, LineWriter& writer ) {
			const run_mode::badge_t& badge = setup.m_badge;
			if( badge.has( reason_t::practice ) )
				writer.add( fix_t::run_mode, true, "Practice mode",
				            "Practice tools work, and no attempt is saved, counts as a PB or goes to the boards.",
				            "Switch to Run" );

			if( badge.has( reason_t::cheats ) )
				writer.add( fix_t::cheats, true, "Cheats are on", "The game's sv_cheats is on, so no attempt counts.",
				            "Turn cheats off" );

			if( badge.has( reason_t::timescale ) )
				writer.add( fix_t::timescale, true, "Game speed changed",
				            "The game's host_timescale isn't 1, so no attempt counts.", "Set to 1" );

			// settings already set back, and Practice, still mark the attempt or run they were on in.
			if( badge.has( reason_t::cheats_earlier ) )
				add_earlier( writer, "Cheats were on",
				             "sv_cheats was on during this run, so it doesn't count even with cheats off now. Start a "
				             "new attempt.",
				             setup.m_run_goes_on || setup.m_session_marked );

			if( badge.has( reason_t::timescale_earlier ) )
				add_earlier(
				    writer, "Game speed was changed",
				    "host_timescale wasn't 1 during this run, so it doesn't count even at 1 now. Start a new attempt.",
				    setup.m_run_goes_on );

			if( badge.has( reason_t::practice_earlier ) )
				add_earlier( writer, "Practice was on",
				             "Practice mode was on during this run, so it doesn't count even in Run mode now. Start a "
				             "new attempt.",
				             setup.m_run_goes_on );
		}

		// what the game loaded: its settings out of reach, and plugins.
		void add_loaded( const setup_t& setup, LineWriter& writer ) {
			const run_mode::badge_t& badge = setup.m_badge;
			if( badge.has( reason_t::game_unknown ) )
				wait( writer.add( fix_t::none, true, "Game settings can't be read", "", "" ),
				      "The client can't read sv_cheats or the timescale, so it can't vouch for a run. Restart the game "
				      "to read them again.",
				      next_start );

			if( badge.has( reason_t::plugins ) )
				wait( writer.add( fix_t::none, true, "A server plugin is loaded", "", "" ),
				      "A plugin such as SourceAutoRecord runs in the game, so no attempt counts. Start the game "
				      "without it.",
				      next_start );
		}

		// mods switch off for the next start; until then the line waits. only a native one keeps a run from counting.
		void add_mods( const setup_t& setup, LineWriter& writer ) {
			const bool native = setup.m_badge.has( reason_t::mods );
			if( !native && !setup.m_badge.has( reason_t::content_mods ) )
				return;

			const char* note = native ? "A native mod runs code verifiers haven't checked, so no attempt counts."
			                          : "A content mod's files aren't on the approved list. The run shows as "
			                            "unverified. Times still count.";
			line_t*     line = writer.add( fix_t::mods_off, native, "Unverified mods loaded", note, "Turn them off" );

			if( setup.m_mods_next_off )
				wait( line, "Switched off: they stay loaded until the next start.", next_start );
		}

		// a modpack Run mode doesn't allow, mounted: the run is unverified but
		// still counts.
		void add_modpack( const setup_t& setup, LineWriter& writer ) {
			const char* name = setup.m_modpack[ 0 ] ? setup.m_modpack : "A modpack";
			char        note[ 224 ];
			std::snprintf( note, sizeof( note ),
			               "%s changes files outside the allowed textures and isn't approved. The run shows as "
			               "unverified. Times still count.",
			               name );
			line_t* line = writer.add( fix_t::modpacks_off, false, "Unverified modpack loaded", note, "Turn it off" );

			// switched off already, but its sounds stay for this map.
			if( setup.m_modpacks_leaving ) {
				std::snprintf( note, sizeof( note ),
				               "%s changes files outside the allowed textures and isn't approved. Its sounds come out "
				               "when you leave the map.",
				               name );
				wait( line, note, "Leaving the map" );
			}
		}

		// how the game was started: as a test, by a development build, with
		// instant savestates.
		void add_session( const setup_t& setup, LineWriter& writer ) {
			const run_mode::badge_t& badge = setup.m_badge;

			// a game test's session: nothing to fix, and no start waits for it.
			if( badge.has( reason_t::test_mode ) ) {
				line_t* line = writer.add( fix_t::none, false, "Test mode", "", "" );
				wait(
				    line,
				    "The game was started for a scripted test, whose commands move and drive players. Nothing goes to "
				    "the boards.",
				    next_start );

				if( line )
					line->m_holds = false;
			}

			// a development build's demos can't be verified: nothing to fix here.
			if( badge.has( reason_t::development_build ) ) {
				line_t* line = writer.add( fix_t::none, false, "Development build", "", "" );
				wait(
				    line,
				    "This is a development build, whose demos carry the development key verifiers don't accept. Use a "
				    "release build for runs.",
				    next_start );

				if( line )
					line->m_holds = false;
			}

			// instant savestates replaced the game's allocator as it started: only
			// a start without them clears it.
			if( badge.has( reason_t::instant_savestates ) ) {
				line_t* line =
				    writer.add( fix_t::restart, true, "Instant savestates on",
				                "The game started with instant savestates, which replace its memory allocator, "
				                "so no attempt counts. Restarting brings you back here without them.",
				                "Restart for runs" );

				if( badge.m_restart != run_mode::restart_offer_t::for_runs )
					wait( line,
					      "The game started with instant savestates, which replace its memory allocator, so no attempt "
					      "counts. Close the game and start it again: the next start asks, and Start for runs leaves "
					      "them off.",
					      next_start );
			}
		}
	}

	std::size_t build_lines( const setup_t& setup, line_t* lines, std::size_t capacity ) noexcept {
		LineWriter               writer( lines, capacity );
		const run_mode::badge_t& badge = setup.m_badge;

		// what the player set, then what the game loaded.
		add_game_settings( setup, writer );
		add_loaded( setup, writer );
		add_mods( setup, writer );

		if( badge.has( reason_t::modpacks ) )
			add_modpack( setup, writer );

		// what was done in the run.
		if( badge.has( reason_t::development ) )
			add_earlier( writer, "Development command used",
			             "A development command was used in Run mode, or was still on when it began, so this run "
			             "doesn't count. Start a new attempt.",
			             setup.m_run_goes_on || setup.m_development_on );

		if( badge.has( reason_t::rules ) )
			add_rules( setup, writer );

		// how the game was started, and the fixes that wait for approval.
		add_session( setup, writer );

		if( badge.has( reason_t::fixes ) )
			add_fixes( setup, writer );

		return writer.count( );
	}

	// FNV-1a over each line's title, which names its problem; never 0.
	std::uint64_t problem_key( const line_t* lines, std::size_t count ) noexcept {
		if( !lines || !count )
			return 0;

		constexpr std::uint64_t fnv_offset{ 14695981039346656037ull };
		constexpr std::uint64_t fnv_prime{ 1099511628211ull };

		std::uint64_t key = fnv_offset;

		for( std::size_t index = 0; index < count; ++index ) {
			if( !lines[ index ].m_holds )
				continue;

			// its title.
			for( const char* at = lines[ index ].m_title; *at; ++at ) {
				key ^= static_cast< unsigned char >( *at );
				key *= fnv_prime;
			}

			// a line's end, so two titles never run together.
			key ^= 0xFFu;
			key *= fnv_prime;
		}

		// only lines that don't hold: none.
		if( key == fnv_offset )
			return 0;

		return key ? key : 1;
	}

	bool check_first( run_mode_t mode, std::uint64_t problems, std::uint64_t& accepted ) noexcept {
		if( mode != run_mode_t::run )
			return false;

		// nothing wrong: what was accepted before is asked again.
		if( !problems ) {
			accepted = 0;
			return false;
		}

		return problems != accepted;
	}
}
