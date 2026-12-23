#include "game_options/key_board.h"
#include "game_options/key_editor.h"
#include "game_options/key_map.h"
#include "game_options_test_support.h"
#include "game_state.h"
#include "keyboard_layout_sdl.h"
#include "settings/keyboard.h"
#include "settings/settings_keys.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui_backend.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// the key map: which job of a key wins in which place, and its edits with their Undo.
namespace p2sr::tests {
	namespace {
		using custom_actions::action_t;
		using custom_actions::CustomActions;
		using custom_actions::mode_t;
		using custom_actions::step_kind_t;
		using game_options::job_kind_t;
		using game_options::key_face_t;
		using game_options::KeyEditor;
		using game_options::KeyMap;
		using game_options::map_filter_t;
		using game_options::map_place_t;

		namespace only_in = settings::only_in;

		// says which check failed.
		struct named_checks_t {
			bool m_passed{ true };

			void operator( )( bool passed, const char* what ) {
				if( !passed )
					std::printf( "\n  %s\n", what );

				m_passed = m_passed && passed;
			}
		};

		std::int32_t key( const char* name ) {
			return settings::key_named( name );
		}

		// a made-up game with a runner's keys, and the custom actions with the player somewhere.
		struct bench_t {
			fake_game_t      m_game;
			CustomActions    m_actions;
			GameOptionsModel m_model;
			settings::here_t m_here;
			std::string      m_ran;   // "+duck;-duck;", without the keys' codes
			std::string      m_last;  // the last command as it was sent: "-duck 16"
			bool             m_playing{ true };

			bench_t( ) {
				m_game.m_binds = { { key( "w" ), "+forward" },
				                   { key( "f" ), "p2sr_viewsnap reset" },
				                   { key( "SPACE" ), "+jump" },
				                   { key( "q" ), "+attack; +use" } };

				custom_actions::targets_t targets{ };
				targets.m_context = this;
				targets.m_command = &record;
				targets.m_here    = []( void* context ) -> const settings::here_t& {
                    return static_cast< bench_t* >( context )->m_here;
				};
				targets.m_playing = []( void* context ) { return static_cast< bench_t* >( context )->m_playing; };
				m_actions.set_targets( targets );

				sources_t sources = m_game.sources( );
				sources.m_actions = &m_actions;
				m_model.set_sources( sources );
				m_model.refresh( );
			}

			static bool record( void* context, const char* command ) {
				bench_t& bench = *static_cast< bench_t* >( context );
				bench.m_last   = command;
				bench.m_ran += bench.m_last.substr( 0, bench.m_last.find( ' ' ) ) + ";";

				return true;
			}

			// the player goes somewhere.
			void go( settings::condition_t where, const char* map ) {
				m_here.m_possible = where;
				m_here.m_map      = map;
				m_actions.place_changed( );
			}

			void challenge_mode( ) {
				go( only_in::single_player | only_in::challenge_mode, "sp_a1_intro4" );
			}

			void fullgame( ) {
				go( only_in::single_player | only_in::fullgame, "sp_a1_intro4" );
			}

			// a key goes down or up: whether the game didn't see it.
			bool move( const char* name, bool pressed ) {
				std::vector< std::uint32_t > ran;
				return m_actions.key_event( key( name ), pressed, ran );
			}

			// what the actions ran since the last call.
			bool ran( const char* expected ) {
				const bool same = m_ran == expected;
				if( !same )
					std::printf( "\n  ran %s, not %s\n", m_ran.c_str( ), expected );

				m_ran.clear( );
				return same;
			}

			std::string bound( const char* name ) {
				return m_game.m_binds[ key( name ) ];
			}
		};

		// what a key says: "Blue portal", its tag after a slash, with ! for a warning and * for a lit key.
		bool says( const bench_t& bench, const char* name, map_place_t place, const char* expected ) {
			const KeyMap      map{ bench.m_model };
			const key_face_t  shown = map.face( key( name ), place );
			const std::string text  = shown.m_job + "/" + shown.m_tag + ( shown.m_warning ? "!" : "" ) +
			                         ( shown.m_lit ? "*" : "" );
			if( text != expected )
				std::printf( "\n  %s says %s, not %s\n", name, text.c_str( ), expected );

			return text == expected;
		}

		// a job for challenge mode wins over the bind there and leaves it alone elsewhere; the game's bind never
		// changes.
		bool test_place_wins( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			named_checks_t expect;

			expect( editor.give( key( "f" ), "+duck", map_place_t::challenge_mode, false ), "given" );
			expect( bench.bound( "f" ) == "p2sr_viewsnap reset", "the bind stays" );

			// there the action takes the press and its release.
			bench.challenge_mode( );
			expect( bench.move( "f", true ), "taken in challenge mode" );
			expect( bench.move( "f", false ), "its release too" );
			expect( bench.ran( "+duck;-duck;" ), "ducked" );
			expect( bench.m_last == "-duck " + std::to_string( key( "f" ) ), "with its key's code" );

			// elsewhere the key is the game's.
			bench.fullgame( );
			expect( !bench.move( "f", true ) && !bench.move( "f", false ), "the game's in full game" );
			expect( bench.ran( "" ), "nothing ran" );

			// nor does it run in a menu.
			bench.challenge_mode( );
			bench.m_playing = false;
			expect( !bench.move( "f", true ), "not in a menu" );

			return expect.m_passed;
		}

		// a key that is down while the place changes ends where it began: the action's, or the game's.
		bool test_held_over_a_change( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			named_checks_t expect;

			editor.give( key( "f" ), "+duck", map_place_t::challenge_mode, false );

			// pressed there, let go elsewhere.
			bench.challenge_mode( );
			expect( bench.move( "f", true ), "taken" );
			bench.fullgame( );
			expect( bench.move( "f", false ), "its release still isn't the game's" );
			expect( bench.ran( "+duck;-duck;" ), "let go elsewhere" );

			// pressed elsewhere, let go there.
			expect( !bench.move( "f", true ), "the game's" );
			bench.challenge_mode( );
			expect( !bench.move( "f", false ), "its release is the game's" );
			expect( bench.ran( "" ), "the action never ran" );

			// a toggle ends as the player leaves.
			editor.set_mode( key( "f" ), 1, mode_t::toggle );
			bench.move( "f", true );
			bench.move( "f", false );
			expect( bench.ran( "+duck;" ), "toggled on" );
			bench.fullgame( );
			expect( bench.ran( "-duck;" ), "off elsewhere" );

			// a key taken off its action while it is down still ends it.
			editor.set_mode( key( "f" ), 1, mode_t::press );
			bench.challenge_mode( );
			bench.move( "f", true );
			editor.clear( key( "f" ), map_place_t::challenge_mode );
			bench.move( "f", false );
			expect( bench.ran( "+duck;-duck;" ), "ended after it lost its key" );

			return expect.m_passed;
		}

		// an action of the player's with one step, a place and a key.
		std::uint32_t add_action( bench_t& bench, const char* name, const char* command, const settings::place_t& place,
		                          const char* on ) {
			CustomActions&      actions = bench.m_actions;
			const std::uint32_t id      = actions.add( name );

			actions.add_step( id, { step_kind_t::game_action, command, "" } );
			actions.set_condition( id, place.m_where );
			actions.set_maps( id, place.m_maps );
			actions.add_key( id, key( on ) );

			return id;
		}

		// the closest place wins, the newest of equals; one that runs too takes nothing from the key.
		bool test_ruling( ) {
			bench_t        bench;
			named_checks_t expect;

			const std::uint32_t coop   = add_action( bench, "a", "+duck", { only_in::coop, {} }, "f" );
			const std::uint32_t orange = add_action( bench, "b", "+jump", { only_in::coop | only_in::orange, {} },
			                                         "f" );
			const std::uint32_t map    = add_action( bench, "c", "+use", { 0, { "mp_coop_doors" } }, "f" );
			const std::uint32_t newer  = add_action( bench, "d", "+back", { only_in::coop, {} }, "f" );

			const auto winner = [ & ]( settings::condition_t where, const char* map_name ) {
				return custom_actions::rule_key( bench.m_actions.actions( ), key( "f" ), { where, map_name } );
			};
			using ids_t = std::vector< std::uint32_t >;

			expect( winner( only_in::coop | only_in::blue, "mp_coop_race_2" ).m_actions == ids_t{ newer }, "newest" );
			expect( winner( only_in::coop | only_in::orange, "mp_coop_race_2" ).m_actions == ids_t{ orange },
			        "colour" );
			expect( winner( only_in::coop | only_in::orange, "mp_coop_doors" ).m_actions == ids_t{ map }, "map" );
			expect( winner( only_in::single_player, "sp_a1_intro4" ).m_actions.empty( ), "elsewhere" );

			// run too: with the winner, and alone without holding the key back.
			bench.m_actions.set_runs_too( coop, true );
			const auto both = winner( only_in::coop | only_in::blue, "mp_coop_race_2" );
			expect( both.m_actions == ids_t{ newer, coop } && both.m_stays_off, "beside the winner" );

			bench.m_actions.erase( newer );
			const auto alone = winner( only_in::coop | only_in::blue, "mp_coop_race_2" );
			expect( alone.m_actions == ids_t{ coop } && !alone.m_stays_off, "beside the bind" );

			return expect.m_passed;
		}

		// what the keys say, place by place.
		bool test_faces( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			KeyMap         map{ bench.m_model };
			named_checks_t expect;

			const auto everywhere = map_place_t::everywhere;
			const auto cm         = map_place_t::challenge_mode;

			editor.give( key( "f" ), "p2sr_restart", cm, false );
			editor.give( key( "k" ), "+duck", cm, false );

			// everywhere: the usual job with what is only somewhere counted, or the one place's job with its tag.
			expect( says( bench, "w", everywhere, "Forward/" ), "forward" );
			expect( says( bench, "f", everywhere, "Reset mouse/+1" ), "one more elsewhere" );
			expect( says( bench, "k", everywhere, "Duck/CM" ), "only there" );
			expect( says( bench, "q", everywhere, "Blue portal/2!" ), "two at once" );
			expect( says( bench, "j", everywhere, "/" ), "nothing" );

			// in the place: what differs is lit.
			expect( says( bench, "w", cm, "Forward/" ), "forward there" );
			expect( says( bench, "f", cm, "Restart/*" ), "restart there" );
			expect( says( bench, "k", cm, "Duck/*" ), "duck there" );
			expect( says( bench, "k", map_place_t::coop, "/" ), "nothing in coop" );
			expect( map.differing( cm ) == 2 && map.differing( map_place_t::coop ) == 0, "counts" );

			// a job made here goes by its command: its name, its colour, and no row of its own in the list.
			expect( map.face( key( "f" ), cm ).m_kind == job_kind_t::runs, "a run's colour" );
			for( const game_options::map_action_t& action : map.actions( everywhere, map_filter_t::all ) ) {
				if( action.m_name.m_label == "Duck" )
					expect( action.m_command == "+duck" && action.m_keys.size( ) == 1, "duck once" );
			}

			// the filters.
			editor.give( key( "j" ), "+jump", everywhere, false );
			const auto twice = map.actions( everywhere, map_filter_t::used_twice );
			expect( twice.size( ) == 1 && twice[ 0 ].m_command == "+jump", "jump on two keys" );
			for( const game_options::map_action_t& action : map.actions( everywhere, map_filter_t::no_key ) )
				expect( action.m_keys.empty( ), "no key yet" );

			return expect.m_passed;
		}

		// everything the bench holds, to compare before and after.
		std::string everything( bench_t& bench ) {
			std::string text;
			for( const auto& [ code, bind ] : bench.m_game.m_binds )
				text += bind.empty( ) ? "" : std::to_string( code ) + "=" + bind + "\n";

			return text + custom_actions::actions_text( bench.m_actions.actions( ) );
		}

		// two keys change sides, everywhere or in one place, and each edit goes back with one Undo.
		bool test_swap( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			named_checks_t expect;

			const auto cm = map_place_t::challenge_mode;
			editor.give( key( "f" ), "+duck", cm, false );
			const std::string before = everything( bench );

			// everywhere: the binds and the jobs for places.
			expect( editor.swap( key( "f" ), key( "w" ), map_place_t::everywhere ), "swapped" );
			expect( bench.bound( "w" ) == "p2sr_viewsnap reset" && bench.bound( "f" ) == "+forward", "binds" );
			expect( says( bench, "w", cm, "Duck/*" ) && says( bench, "f", cm, "Forward/" ), "places" );
			expect( bench.m_model.undo( ) && everything( bench ) == before, "undone" );

			// in challenge mode only: the binds stay, and each key does the other's job there.
			expect( editor.swap( key( "f" ), key( "w" ), cm ), "swapped there" );
			expect( bench.bound( "w" ) == "+forward" && bench.bound( "f" ) == "p2sr_viewsnap reset", "binds stay" );
			expect( says( bench, "w", cm, "Duck/*" ) && says( bench, "f", cm, "Forward/*" ), "there" );

			// and back again: no job is left over that does what the key does anyway.
			expect( editor.swap( key( "f" ), key( "w" ), cm ), "swapped back" );
			expect( says( bench, "w", cm, "Forward/" ) && says( bench, "f", cm, "Duck/*" ), "as before" );
			expect( bench.m_actions.actions( ).size( ) == 1, "nothing left over" );
			expect( bench.m_model.undo( ) && bench.m_model.undo( ) && everything( bench ) == before, "both undone" );

			// onto a free key it moves, and leaves nothing behind there.
			expect( editor.swap( key( "f" ), key( "k" ), cm ), "moved" );
			expect( says( bench, "k", cm, "Duck/*" ) && says( bench, "f", cm, "Nothing/*" ), "moved there" );
			bench.challenge_mode( );
			expect( bench.move( "f", true ), "nothing happens on it there" );
			expect( bench.m_model.undo( ) && everything( bench ) == before, "move undone" );

			// Escape takes no job.
			expect( !editor.swap( key( "f" ), settings::key_escape, cm ), "not Escape" );

			return expect.m_passed;
		}

		// giving, changing, removing and clearing; every one goes back with one Undo.
		bool test_edits( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			named_checks_t expect;

			const auto        cm    = map_place_t::challenge_mode;
			const std::string start = everything( bench );

			// instead of what it does, or beside it.
			expect( editor.give( key( "w" ), "+duck", map_place_t::everywhere, false ), "given" );
			expect( bench.bound( "w" ) == "+duck", "instead" );
			expect( editor.give( key( "w" ), "+use", map_place_t::everywhere, true ), "added" );
			expect( bench.bound( "w" ) == "+duck; +use", "beside" );
			expect( editor.change( key( "w" ), 0, "+jump", map_place_t::everywhere ), "changed" );
			expect( bench.bound( "w" ) == "+use; +jump", "the other job stays" );
			expect( editor.remove( key( "w" ), 0, map_place_t::everywhere ) && bench.bound( "w" ) == "+jump",
			        "removed" );

			// two at once in a place: the second runs beside the first.
			expect( editor.give( key( "f" ), "+duck", cm, false ) && editor.give( key( "f" ), "+use", cm, true ),
			        "two there" );
			expect( says( bench, "f", cm, "Duck/2!*" ), "both run there" );

			// what it does anyway needs no job there.
			expect( editor.give( key( "f" ), "p2sr_viewsnap reset", cm, false ), "the usual one" );
			expect( says( bench, "f", cm, "Reset mouse/" ) && bench.m_actions.actions( ).empty( ), "none left" );

			// cleared there: the usual job is held back, and comes back with a second Clear.
			expect( editor.clear( key( "f" ), cm ) && says( bench, "f", cm, "Nothing/*" ), "held back" );
			expect( editor.clear( key( "f" ), cm ) && says( bench, "f", cm, "Reset mouse/" ), "back" );

			// cleared everywhere: nothing is left of it anywhere.
			editor.give( key( "f" ), "+duck", cm, false );
			expect( editor.clear( key( "f" ), map_place_t::everywhere ), "cleared" );
			expect( says( bench, "f", map_place_t::everywhere, "/" ) && says( bench, "f", cm, "/" ), "empty" );

			// all the way back.
			while( bench.m_model.can_undo( ) )
				bench.m_model.undo( );
			expect( everything( bench ) == start, "all undone" );

			return expect.m_passed;
		}

		// a job for challenge mode and full game that is edited under one of them does the same as before in the other.
		bool test_shared_places( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			named_checks_t expect;

			const auto cm   = map_place_t::challenge_mode;
			const auto full = map_place_t::fullgame;

			const std::uint32_t both = add_action( bench, "Duck", "+duck",
			                                       { only_in::challenge_mode | only_in::fullgame, {} }, "f" );
			bench.m_model.relist( );
			const std::string start = everything( bench );

			const auto undone = [ & ]( const char* what ) {
				expect( bench.m_model.undo( ) && everything( bench ) == start, what );
			};

			// given, changed, cleared and removed there.
			expect( editor.give( key( "f" ), "+use", cm, false ), "given" );
			expect( says( bench, "f", cm, "Use/*" ) && says( bench, "f", full, "Duck/*" ), "Duck in full game" );
			undone( "give undone" );

			expect( editor.change( key( "f" ), 1, "+use", cm ), "changed" );
			expect( says( bench, "f", cm, "Use/*" ) && says( bench, "f", full, "Duck/*" ), "changed there only" );
			undone( "change undone" );

			expect( editor.clear( key( "f" ), cm ), "cleared" );
			expect( says( bench, "f", cm, "Reset mouse/" ) && says( bench, "f", full, "Duck/*" ),
			        "cleared there only" );
			undone( "clear undone" );

			expect( editor.remove( key( "f" ), 1, cm ), "removed" );
			expect( says( bench, "f", cm, "Reset mouse/" ) && says( bench, "f", full, "Duck/*" ),
			        "removed there only" );
			undone( "remove undone" );

			// moved to another key.
			expect( editor.swap( key( "f" ), key( "k" ), cm ), "moved" );
			expect( says( bench, "k", cm, "Duck/*" ) && says( bench, "f", full, "Duck/*" ), "a copy on K" );
			expect( says( bench, "f", cm, "Nothing/*" ) && says( bench, "k", full, "/" ), "K only there" );
			undone( "move undone" );

			// with a second key the action stays as it is there.
			bench.m_actions.add_key( both, key( "j" ) );
			bench.m_model.relist( );
			expect( editor.clear( key( "f" ), cm ), "cleared with J" );
			expect( says( bench, "j", cm, "Duck/*" ) && says( bench, "f", full, "Duck/*" ), "J in both" );

			return expect.m_passed;
		}

		// Change under Everywhere puts the new job where the old one was, whatever that place is.
		bool test_change_everywhere( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			named_checks_t expect;

			const auto everywhere = map_place_t::everywhere;
			editor.give( key( "k" ), "+duck", everywhere, false );
			editor.give( key( "k" ), "+use", map_place_t::challenge_mode, false );

			expect( editor.change( key( "k" ), 1, "+jump", everywhere ), "changed" );
			expect( bench.bound( "k" ) == "+duck", "the bind stays" );
			expect( says( bench, "k", map_place_t::challenge_mode, "Jump/*" ), "jumps in challenge mode" );
			expect( says( bench, "k", map_place_t::fullgame, "Duck/" ), "and only there" );

			// on some maps for one colour.
			const settings::place_t place{ only_in::orange, { "mp_coop_doors" } };
			editor.set_place( key( "k" ), 1, place );
			expect( editor.change( key( "k" ), 1, "+use", everywhere ), "changed on its map" );

			const settings::place_t& kept = bench.m_actions.actions( ).back( ).m_place;
			expect( kept.m_where == place.m_where && kept.m_maps == place.m_maps, "the same place" );

			return expect.m_passed;
		}

		// a press that runs two of the game's actions in a run is pointed out; one with another command isn't.
		bool test_several_actions( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			KeyMap         map{ bench.m_model };
			named_checks_t expect;

			const auto everywhere = map_place_t::everywhere;
			const auto cm         = map_place_t::challenge_mode;

			expect( map.several_actions( key( "q" ), everywhere ), "two in its bind" );
			expect( !map.several_actions( key( "w" ), everywhere ), "one" );

			editor.give( key( "w" ), "p2sr_restart", everywhere, true );
			expect( !map.several_actions( key( "w" ), everywhere ), "a restart is none" );

			// in one place, which Everywhere counts too.
			editor.give( key( "f" ), "+duck", cm, false );
			expect( !map.several_actions( key( "f" ), cm ), "one there" );
			editor.give( key( "f" ), "+use", cm, true );
			expect( map.several_actions( key( "f" ), cm ) && map.several_actions( key( "f" ), everywhere ),
			        "two there" );
			expect( !map.several_actions( key( "f" ), map_place_t::fullgame ), "none elsewhere" );

			// practice has no such rule.
			editor.give( key( "k" ), "+duck", map_place_t::practice, false );
			editor.give( key( "k" ), "+use", map_place_t::practice, true );
			expect( !map.several_actions( key( "k" ), map_place_t::practice ), "not in practice" );

			return expect.m_passed;
		}

		// a key is the game's in a running level, also while its start is held, but not under a menu or a chat box.
		bool test_game_takes_keys( ) {
			using custom_actions::game_takes_keys;

			named_checks_t expect;
			game_state_t   state{ };
			expect( !game_takes_keys( state, { } ), "no level" );

			copy_text( state.m_map, "mp_coop_doors" );
			expect( game_takes_keys( state, { } ), "a level" );
			expect( !game_takes_keys( state, { false, true, false } ), "a menu that doesn't pause" );
			expect( !game_takes_keys( state, { false, false, true } ), "the game's chat box" );

			state.m_loading = true;
			expect( !game_takes_keys( state, { } ), "loading" );
			expect( game_takes_keys( state, { true, false, false } ), "a held start" );

			state.m_loading = false;
			state.m_paused  = true;
			expect( !game_takes_keys( state, { } ), "paused" );

			state.m_paused        = false;
			state.m_demo_playback = true;
			expect( !game_takes_keys( state, { } ), "a demo" );

			return expect.m_passed;
		}

		// the player's own action: its keys follow its place, and it is never deleted for having none.
		bool test_own_actions( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			CustomActions& actions = bench.m_actions;
			named_checks_t expect;

			// everywhere it is a bind.
			const std::uint32_t id = actions.add( "Crouch zoom" );
			actions.add_step( id, { step_kind_t::game_action, "+duck", "" } );
			actions.set_mode( id, mode_t::hold );
			bench.m_model.relist( );
			const std::string bind = custom_actions::action_bind( id );
			expect( editor.give( key( "k" ), bind, map_place_t::everywhere, false ), "given" );
			expect( bench.bound( "k" ) == bind, "a bind" );

			// with a place it has the key itself, and gives it back.
			const std::string before = everything( bench );
			expect( editor.set_place( key( "k" ), 0, { only_in::coop, {} } ), "placed" );
			expect( bench.bound( "k" ).empty( ) && actions.find( id )->m_keys.size( ) == 1, "its own key" );
			expect( bench.m_model.undo( ) && everything( bench ) == before, "undone" );
			editor.set_place( key( "k" ), 0, { only_in::coop, {} } );
			expect( editor.set_place( key( "k" ), 0, { } ) && bench.bound( "k" ) == bind, "a bind again" );

			// in use everywhere, another place gets a copy of it.
			expect( editor.give( key( "j" ), bind, map_place_t::challenge_mode, false ), "in challenge mode too" );
			expect( actions.actions( ).size( ) == 2 && bench.bound( "k" ) == bind, "a copy" );

			// taken off its keys it stays in the list.
			editor.clear( key( "k" ), map_place_t::everywhere );
			editor.clear( key( "j" ), map_place_t::everywhere );
			expect( actions.actions( ).size( ) == 2, "both stay" );

			return expect.m_passed;
		}

		// an edit that can't be finished changes nothing.
		bool test_full_list( ) {
			bench_t        bench;
			KeyEditor      editor{ bench.m_model };
			named_checks_t expect;

			editor.give( key( "f" ), "+duck", map_place_t::challenge_mode, false );
			while( bench.m_actions.actions( ).size( ) < CustomActions::max_actions )
				bench.m_actions.add( bench.m_actions.free_name( "Mine" ).c_str( ) );

			const std::string before = everything( bench );
			expect( !editor.swap( key( "w" ), key( "q" ), map_place_t::challenge_mode ), "refused" );
			expect( everything( bench ) == before, "nothing changed" );

			// one made here for another takes its place in the list, and Undo changes them back.
			expect( editor.give( key( "f" ), "+use", map_place_t::challenge_mode, false ), "changed" );
			expect( bench.m_model.undo( ) && everything( bench ) == before, "changed back" );

			// with no room for the old one the edit stays, and Undo works once there is.
			editor.clear( key( "f" ), map_place_t::challenge_mode );
			const std::uint32_t late = bench.m_actions.add( "Late" );
			expect( !bench.m_model.undo( ) && bench.m_model.can_undo( ), "no room" );
			bench.m_actions.erase( late );
			expect( bench.m_model.undo( ) && everything( bench ) == before, "room again" );

			return expect.m_passed;
		}

		// the places of the own keys, the maps and runs too are kept in the file.
		bool test_kept( ) {
			bench_t bench;
			add_action( bench, "a", "+duck", { only_in::coop, { "mp_coop_doors" } }, "f" );
			bench.m_actions.set_runs_too( bench.m_actions.actions( )[ 0 ].m_id, true );

			std::vector< action_t > read;
			const std::string       text = custom_actions::actions_text( bench.m_actions.actions( ) );

			return custom_actions::parse_actions( text.c_str( ), read ) && read == bench.m_actions.actions( );
		}

		// a German layout as Windows gives it: Z and Y change places, and the signs are elsewhere.
		std::vector< os::layout_key_t > german_layout( ) {
			std::vector< os::layout_key_t > keys;
			const auto&                     us = settings::keyboard( );

			for( std::size_t index = 0; index < os::typing_place_count; ++index ) {
				os::layout_key_t key{ };
				key.m_place      = os::typing_places[ index ];
				key.m_game_place = key.m_place;
				key.m_ui_place   = key.m_place;
				copy_text( key.m_label, us[ index ].m_label );

				if( key.m_place == 0x15 || key.m_place == 0x2C ) {
					key.m_game_place = key.m_place == 0x15 ? 0x2C : 0x15;
					key.m_ui_place   = key.m_game_place;
					copy_text( key.m_label, key.m_place == 0x15 ? "Z" : "Y" );
				}

				// ^ is the game's backslash, and nothing is its backquote; the UI calls the key with \u00D6 so.
				if( key.m_place == 0x29 ) {
					key.m_game_place = 0x2B;
					key.m_ui_place   = 0x2B;
					copy_text( key.m_label, "^" );
				}
				if( key.m_place == 0x27 ) {
					key.m_ui_place = 0x29;
					copy_text( key.m_label, "\xC3\x96" );
				}
				if( key.m_place == 0x2B )
					copy_text( key.m_label, "#" );
				if( key.m_place == 0x56 ) {
					key.m_game_place = 0;
					key.m_ui_place   = 0;
					copy_text( key.m_label, "<" );
				}

				keys.push_back( key );
			}

			return keys;
		}

		const game_options::board_key_t* labelled( const std::vector< game_options::board_key_t >& keys,
		                                           const char*                                     label ) {
			for( const game_options::board_key_t& found : keys ) {
				if( found.m_label == label && found.m_part == game_options::board_part_t::keyboard )
					return &found;
			}

			return nullptr;
		}

		bool test_layout( ) {
			named_checks_t expect;

			const std::vector< os::layout_key_t > german = german_layout( );
			settings::set_keyboard( german.data( ), german.size( ) );

			// each key is where the layout has it, with the code the game sees.
			const auto keys = game_options::board_keys( );
			const auto z    = labelled( keys, "Z" );
			const auto t    = labelled( keys, "T" );
			const auto less = labelled( keys, "<" );
			expect( z && z->m_code == key( "z" ), "Z's code" );
			expect( z && t && z->m_top == t->m_top && z->m_left > t->m_left, "Z beside T" );
			expect( less && less->m_code == settings::key_none, "the extra key" );

			// its name, and the code of the key the UI calls `.
			const std::string name = settings::key_display_name( key( "\\" ) );
			expect( name == "^", "^" );
			expect( settings::typed_key( key( "`" ) ) == key( "SEMICOLON" ), "\xC3\x96" );

			settings::set_keyboard( nullptr, 0 );
			expect( settings::typed_key( key( "`" ) ) == key( "`" ), "US again" );

			return expect.m_passed;
		}

		// what each scancode types on a French keyboard and a German one, as SDL2 says it; a German one's ^ and its
		// accent wait for the next key, which SDL gives as the scancode with bit 30 set.
		struct typed_t {
			std::int32_t m_scancode;
			std::int32_t m_keycode;
		};

		// clang-format off
		constexpr typed_t french_keys[]{
		    { 53, 0xB2 }, { 30, '&' }, { 31, 0xE9 }, { 32, '"' }, { 33, '\'' }, { 34, '(' }, { 35, '-' }, { 36, 0xE8 },
		    { 37, '_' }, { 38, 0xE7 }, { 39, 0xE0 }, { 45, ')' }, { 20, 'a' }, { 26, 'z' }, { 47, '^' }, { 48, '$' },
		    { 49, '*' }, { 4, 'q' }, { 51, 'm' }, { 52, 0xF9 }, { 100, '<' }, { 29, 'w' }, { 16, ',' }, { 54, ';' },
		    { 55, ':' }, { 56, '!' },
		};
		constexpr typed_t german_keys[]{
		    { 53, 53 | 1 << 30 }, { 45, 0xDF }, { 46, 46 | 1 << 30 }, { 28, 'z' }, { 47, 0xFC }, { 48, '+' }, { 49, '#' },
		    { 51, 0xF6 }, { 52, 0xE4 }, { 100, '<' }, { 29, 'y' }, { 56, '-' },
		};
		// clang-format on

		// a US keyboard's, but for a layout's own.
		template < std::size_t size >
		std::int32_t typed_on( const typed_t ( &keys )[ size ], std::int32_t scancode ) {
			for( const typed_t& key : keys ) {
				if( key.m_scancode == scancode )
					return key.m_keycode;
			}

			if( scancode >= 4 && scancode <= 29 )
				return 'a' + scancode - 4;
			if( scancode >= 30 && scancode <= 39 )
				return "1234567890"[ scancode - 30 ];

			return scancode >= 45 && scancode <= 56 ? "-=[]\\\\;'`,./"[ scancode - 45 ] : 0;
		}

		std::int32_t french( std::int32_t scancode ) {
			return typed_on( french_keys, scancode );
		}

		std::int32_t german( std::int32_t scancode ) {
			return typed_on( german_keys, scancode );
		}

		// as a layout: what it types then says which scancode a place has.
		std::int32_t scancode_itself( std::int32_t scancode ) {
			return scancode;
		}

		// the settings' keyboard as the client has it on Linux.
		os::sdl_layout_t use_sdl_layout( os::key_from_scancode_fn_t typed ) {
			const os::sdl_layout_t layout = os::read_sdl_layout( typed );
			os::layout_key_t       keys[ os::typing_place_count ];

			settings::set_keyboard( keys, os::layout_keys( layout, keys, os::typing_place_count ) );

			return layout;
		}

		// the code a press ends up as when the player sets a key with it.
		std::int32_t captured( const os::sdl_layout_t& layout, std::int32_t scancode,
		                       os::key_from_scancode_fn_t typed ) {
			const os::key_t pressed = os::key_from_press( layout, scancode, typed( scancode ) );

			return settings::typed_key( settings::key_from_ui( rml_key( pressed ) ) );
		}

		// on Linux the game goes by a key's place, and the names by what it types there.
		bool test_sdl_layout( ) {
			named_checks_t         expect;
			const os::sdl_layout_t places = os::read_sdl_layout( &scancode_itself );

			// each key sets the one in its place, whichever keyboard it is.
			for( const os::key_from_scancode_fn_t typed : { &french, &german } ) {
				const os::sdl_layout_t layout = use_sdl_layout( typed );

				for( std::size_t index = 0; index < os::typing_place_count; ++index ) {
					const std::int32_t code     = settings::keyboard( )[ index ].m_code;
					const std::int32_t scancode = places.m_typed[ index ];
					const std::string  name     = "scancode " + std::to_string( scancode );

					expect( code == settings::key_none || captured( layout, scancode, typed ) == code, name.c_str( ) );
				}
			}

			// a German one: Z is the game's Y, and the accents have their US names.
			const std::string sharp_s = settings::key_display_name( key( "-" ) );
			const std::string accent  = settings::key_display_name( key( "=" ) );
			expect( std::string{ settings::key_display_name( key( "y" ) ) } == "Z", "Z" );
			expect( sharp_s == "\xC3\x9F" && accent == "=", "sharp s and the accent" );

			// a French one: A is the game's Q, and the digits are digits.
			const os::sdl_layout_t layout = use_sdl_layout( &french );
			expect( std::string{ settings::key_display_name( key( "q" ) ) } == "A", "A" );
			expect( std::string{ settings::key_display_name( key( "4" ) ) } == "4", "4" );
			expect( std::string{ settings::key_display_name( key( "m" ) ) } == ",", "the comma" );

			// after a switch to a US keyboard its letters are what they type, for the shortcuts.
			expect( os::key_from_press( layout, 20, 'q' ) == os::key_t::q, "another layout" );

			settings::set_keyboard( nullptr, 0 );

			return expect.m_passed;
		}

		// no two keys overlap, every key a job can go on is there, and the arrows reach each one.
		bool test_board( ) {
			using game_options::board_part_t;

			named_checks_t expect;
			const auto     keys = game_options::board_keys( );

			for( std::size_t one = 0; one < keys.size( ); ++one ) {
				for( std::size_t two = one + 1; two < keys.size( ); ++two ) {
					const auto& left  = keys[ one ];
					const auto& right = keys[ two ];
					const bool  both  = left.m_part != board_part_t::keyboard && right.m_part != board_part_t::keyboard;

					// the number pad and the mouse take turns.
					if( both && left.m_part != right.m_part )
						continue;

					const bool apart = left.m_left + left.m_width <= right.m_left ||
					                   right.m_left + right.m_width <= left.m_left ||
					                   left.m_top + left.m_height <= right.m_top ||
					                   right.m_top + right.m_height <= left.m_top;
					expect( apart, ( left.m_label + " over " + right.m_label ).c_str( ) );
				}
			}

			for( std::int32_t code = 1; code <= settings::key_last; ++code ) {
				const auto  is    = [ code ]( const game_options::board_key_t& found ) { return found.m_code == code; };
				const char* known = settings::engine_key_name( code );

				// Caps Lock and the other locks also have a code for their light.
				if( known && !std::strstr( known, "TOGGLE" ) )
					expect( std::any_of( keys.begin( ), keys.end( ), is ), known );
			}

			// from Escape, right and down far enough reach everything that shows.
			std::vector< std::size_t > reached{ 0 };
			for( std::size_t index = 0; index < reached.size( ); ++index ) {
				constexpr std::int32_t ways[][ 2 ]{ { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };

				for( const auto& way : ways ) {
					const std::size_t next = game_options::next_key( keys, reached[ index ], way[ 0 ], way[ 1 ],
					                                                 board_part_t::number_pad );
					if( std::find( reached.begin( ), reached.end( ), next ) == reached.end( ) )
						reached.push_back( next );
				}
			}

			const auto pad = []( const game_options::board_key_t& found ) {
				return found.m_part == board_part_t::number_pad;
			};
			const auto shown = keys.size( ) -
			                   static_cast< std::size_t >( std::count_if( keys.begin( ), keys.end( ), pad ) );
			expect( reached.size( ) == shown, "every key by the arrows" );

			return expect.m_passed;
		}

		constexpr test_t tests[]{
		    { "key map a place's job wins there", test_place_wins },
		    { "key map a key held over a change of place", test_held_over_a_change },
		    { "key map which job wins", test_ruling },
		    { "key map what the keys say", test_faces },
		    { "key map swaps", test_swap },
		    { "key map edits", test_edits },
		    { "key map a job for two places", test_shared_places },
		    { "key map change under everywhere", test_change_everywhere },
		    { "key map several game actions", test_several_actions },
		    { "key map when the game takes keys", test_game_takes_keys },
		    { "key map the player's own actions", test_own_actions },
		    { "key map a full list", test_full_list },
		    { "key map kept in the file", test_kept },
		    { "key map a German layout", test_layout },
		    { "key map a French and a German layout on Linux", test_sdl_layout },
		    { "key map the picture", test_board },
		};
	}

	test_table_t key_map_tests( ) noexcept {
		return make_table( tests );
	}
}
