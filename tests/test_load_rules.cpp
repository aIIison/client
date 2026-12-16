#include "config.h"
#include "load_rules/load_rules.h"
#include "tests.h"

#include <map>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace load_rules;
		using custom_actions::step_kind_t;
		namespace only_in = settings::only_in;

		// the rows a rule may set, as a map of values; "practice_row" is a
		// practice_only feature's, "slow_walk" affects gameplay, and
		// "locked" refuses every write, as a locked row does.
		struct bench_t {
			Config                               config;
			LoadRules                            rules;
			std::map< std::string, std::string > values{ { "fps_max", "300" }, { "volume", "1" }, { "practice_row", "0" }, { "slow_walk", "0" }, { "locked", "5" } };

			bool start( ) {
				targets_t targets{ };
				targets.m_context = this;
				targets.m_read    = []( void* context, const step_t& step, std::string& value ) {
                    auto&      self  = *static_cast< bench_t* >( context );
                    const auto found = self.values.find( step.m_row );
                    if( found == self.values.end( ) )
                        return false;
                    value = found->second;
                    return true;
				};
				targets.m_write = []( void* context, const step_t& step, const char* value ) {
					auto& self = *static_cast< bench_t* >( context );
					if( !self.values.count( step.m_row ) || step.m_row == "locked" )
						return false;
					self.values[ step.m_row ] = value;
					return true;
				};
				targets.m_row_rule = []( void*, const step_t& step ) {
					return step.m_row == "practice_row" ? row_rule_t::practice_only : step.m_row == "slow_walk" ? row_rule_t::gameplay
					                                                                                            : row_rule_t::free;
				};
				rules.set_targets( targets );
				return rules.install( config );
			}
		};

		rule_t make_rule( std::vector< std::string > maps, const char* row, const char* value, settings::condition_t where = only_in::anywhere, const char* category = "" ) {
			rule_t rule;
			rule.m_maps     = std::move( maps );
			rule.m_where    = where;
			rule.m_category = category;
			rule.m_step     = { step_kind_t::option, row, value };
			return rule;
		}

		// a load in Run mode: single player fullgame on a map.
		load_t run_load( const char* map, const char* category = "sp" ) {
			load_t load;
			load.m_map      = map;
			load.m_possible = only_in::single_player | only_in::fullgame;
			load.m_category = category;
			return load;
		}

		bool test_matching( ) {
			const rule_t on_map  = make_rule( { "sp_a2_bts6", "SP_A3_00" }, "fps_max", "60" );
			const rule_t in_coop = make_rule( { }, "fps_max", "60", only_in::coop );
			const rule_t in_cm   = make_rule( { }, "fps_max", "60", only_in::challenge_mode | only_in::practice );
			const rule_t in_sla  = make_rule( { }, "fps_max", "60", only_in::anywhere, "sp_sla" );

			load_t cm   = run_load( "sp_a1_intro3" );
			cm.m_possible = only_in::single_player | only_in::challenge_mode;
			load_t coop   = run_load( "mp_coop_doors" );
			coop.m_possible = only_in::coop | only_in::blue | only_in::orange | only_in::fullgame;

			return targets( on_map, run_load( "sp_a2_bts6" ) ) && targets( on_map, run_load( "sp_a3_00" ) ) && !targets( on_map, run_load( "sp_a1_intro1" ) ) &&
			       targets( in_coop, coop ) && !targets( in_coop, run_load( "sp_a1_intro1" ) ) && targets( in_cm, cm ) && !targets( in_cm, run_load( "sp_a1_intro1" ) ) &&
			       targets( in_sla, run_load( "sp_a1_intro1", "sp_sla" ) ) && !targets( in_sla, run_load( "sp_a1_intro1", "sp" ) ) && !targets( in_sla, cm );
		}

		bool test_order( ) {
			// a later rule on the same row wins; one that doesn't target the load doesn't count.
			const std::vector< rule_t > rules{ make_rule( { }, "fps_max", "60" ), make_rule( { }, "volume", "0.5" ), make_rule( { "sp_a2_bts6" }, "fps_max", "30" ),
				                               make_rule( { "sp_a3_00" }, "fps_max", "120" ) };
			const std::vector< step_t > bts6  = load_values( rules, run_load( "sp_a2_bts6" ), nullptr, nullptr );
			const std::vector< step_t > other = load_values( rules, run_load( "sp_a1_intro1" ), nullptr, nullptr );
			return bts6.size( ) == 2 && bts6[ 0 ].m_row == "fps_max" && bts6[ 0 ].m_value == "30" && bts6[ 1 ].m_row == "volume" && other.size( ) == 2 && other[ 0 ].m_value == "60";
		}

		bool test_restore( ) {
			bench_t bench;
			if( !bench.start( ) )
				return false;

			bool       ok     = true;
			const auto expect = [ &ok ]( bool value ) {
				ok = ok && value;
			};
			const std::uint32_t first  = bench.rules.add( make_rule( { "sp_a2_bts6" }, "fps_max", "30" ) );
			const std::uint32_t second = bench.rules.add( make_rule( { "sp_a2_bts6", "sp_a3_00" }, "volume", "0.2" ) );
			expect( first != 0 && second != 0 );

			// the map's rules go in; on the next map the one that doesn't target it goes back.
			expect( bench.rules.load( run_load( "sp_a2_bts6" ) ) == 2 );
			expect( bench.values[ "fps_max" ] == "30" && bench.values[ "volume" ] == "0.2" );
			expect( bench.rules.load( run_load( "sp_a3_00" ) ) == 1 );
			expect( bench.values[ "fps_max" ] == "300" && bench.values[ "volume" ] == "0.2" );
			expect( bench.rules.load( run_load( "sp_a3_01" ) ) == 0 );
			expect( bench.values[ "volume" ] == "1" && bench.rules.held( ).empty( ) );

			// a crash on the rule's map: the next start puts the value back.
			expect( bench.rules.load( run_load( "sp_a2_bts6" ) ) == 2 );
			{
				LoadRules next;
				next.set_targets( { &bench, [ ]( void* context, const step_t& step, std::string& value ) {
					                   value = static_cast< bench_t* >( context )->values[ step.m_row ];
					                   return true; },
				                    [ ]( void* context, const step_t& step, const char* value ) {
					                    static_cast< bench_t* >( context )->values[ step.m_row ] = value;
					                    return true; },
				                    nullptr, nullptr } );
				bench.rules.remove( );
				expect( next.install( bench.config ) && next.rules( ).size( ) == 2 && next.held( ).size( ) == 2 );
				next.restore_all( );
				expect( bench.values[ "fps_max" ] == "300" && bench.values[ "volume" ] == "1" && next.held( ).empty( ) );
			}

			// an edit in a level applies at once; a deleted rule's row goes back.
			expect( bench.rules.install( bench.config ) );
			expect( bench.rules.load( run_load( "sp_a2_bts6" ) ) == 2 );
			expect( bench.rules.set_value( first, "45" ) && bench.values[ "fps_max" ] == "45" );
			expect( bench.rules.erase( first ) && bench.values[ "fps_max" ] == "300" );
			// order: a rule moved last wins.
			const std::uint32_t third = bench.rules.add( make_rule( { }, "volume", "0.7" ) );
			expect( bench.values[ "volume" ] == "0.7" );
			expect( bench.rules.move( third, -1 ) && bench.values[ "volume" ] == "0.2" );
			bench.rules.restore_all( );
			expect( bench.values[ "volume" ] == "1" );
			return ok;
		}

		bool test_run_mode( ) {
			bench_t bench;
			if( !bench.start( ) )
				return false;

			bench.rules.add( make_rule( { }, "practice_row", "1" ) );
			bench.rules.add( make_rule( { }, "slow_walk", "1" ) );
			bench.rules.add( make_rule( { }, "locked", "9" ) );

			// a fullgame run in Run mode: neither the practice row nor the gameplay one.
			bool ok = bench.rules.load( run_load( "sp_a1_intro1" ) ) == 0 && bench.values[ "practice_row" ] == "0" && bench.values[ "slow_walk" ] == "0" && bench.values[ "locked" ] == "5";

			// challenge mode lets the gameplay row change at a load, not the practice row.
			load_t cm     = run_load( "sp_a1_intro1" );
			cm.m_possible = only_in::single_player | only_in::challenge_mode;
			cm.m_gameplay_free = true;
			ok                 = ok && bench.rules.load( cm ) == 1 && bench.values[ "slow_walk" ] == "1" && bench.values[ "practice_row" ] == "0";

			// Practice mode: both; back in Run mode both go back.
			load_t practice          = cm;
			practice.m_possible      = only_in::single_player | only_in::practice;
			practice.m_practice      = true;
			ok                       = ok && bench.rules.reload( practice ) == 2 && bench.values[ "practice_row" ] == "1";
			ok                       = ok && bench.rules.reload( run_load( "sp_a1_intro1" ) ) == 0 && bench.values[ "practice_row" ] == "0" && bench.values[ "slow_walk" ] == "0";
			return ok && bench.rules.held( ).empty( );
		}

		bool test_storage( ) {
			std::vector< rule_t > rules{ make_rule( { "SP_A2_BTS6", "sp_a2_bts6", " sp_a3_00 " }, "fps_max", "30", only_in::coop | only_in::orange, "coop_amc" ) };
			rules[ 0 ].m_id = 7;
			std::vector< rule_t > parsed;
			const bool            read = parse_rules( rules_text( rules ).c_str( ) , parsed );
			// a rule with no row, a game action or a repeated id is skipped.
			std::vector< rule_t > skipped;
			const bool            rest = parse_rules( R"([{ "id": 1, "step": { "kind": "game_action", "row": "+duck", "value": "" } }, { "id": 2, "step": { "kind": "option", "row": "", "value": "1" } },
				{ "id": 3, "step": { "kind": "setting", "row": "hud", "value": "1" } }, { "id": 3, "step": { "kind": "setting", "row": "hud", "value": "0" } }])",
			                                          skipped );
			return read && parsed.size( ) == 1 && parsed[ 0 ].m_id == 7 && parsed[ 0 ].m_maps == std::vector< std::string >{ "sp_a2_bts6", "sp_a3_00" } && parsed[ 0 ].m_where == ( only_in::coop | only_in::orange ) &&
			       parsed[ 0 ].m_category == "coop_amc" && parsed[ 0 ].m_step.m_row == "fps_max" && parsed[ 0 ].m_step.m_value == "30" && rest && skipped.size( ) == 1 && skipped[ 0 ].m_id == 3 &&
			       !parse_rules( "{}", skipped );
		}

		constexpr test_t tests[]{
		    { "load rules matching", &test_matching },
		    { "load rules order", &test_order },
		    { "load rules restore", &test_restore },
		    { "load rules run mode", &test_run_mode },
		    { "load rules storage", &test_storage },
		};
	}

	test_table_t load_rules_tests( ) noexcept {
		return make_table( tests );
	}
}
