#include "bridge/engine_bridge.h"
#include "config.h"
#include "practice/practice.h"
#include "practice/practice_rows.h"
#include "practice_support.h"
#include "private_member.h"
#include "takeover/takeover.h"
#include "tests.h"

#include <string>
#include <type_traits>

namespace p2sr::tests {
	namespace {
		using namespace practice;

		void ( *g_set_phase )( takeover::Takeover& takeover, int phase ){ };

		// a client in a start with instant savestates.
		struct savestates_rig_t : practice_rig_t {
			bool start( ) {
				set_savestates( true );

				return practice_rig_t::start( "sp_a1_intro3" );
			}
		};

		// refused in Run mode, where the savestates row is off whatever it is set to; in practice a
		// load needs a save.
		bool saves_in_practice( practice_rig_t& rig ) {
			if( feature_info( Savestates::which( ) ).m_default != 1 )
				return false;

			// nothing in run mode.
			rig.savestate( "save", "2" );
			rig.savestate( "load", "2" );
			if( rig.asked_savestate( ) != "" )
				return false;

			// no load before a save, then both reach the game.
			rig.set_mode( run_mode_t::practice );
			rig.m_state.m_challenge_mode = true;
			rig.savestate( "load", "2" );
			if( rig.asked_savestate( ) != "" || !rig.said( "isn't saved on this map" ) )
				return false;

			rig.savestate( "save", "2" );
			if( !rig.do_savestate( "save 2" ) )
				return false;

			rig.savestate( "load", "2" );
			return rig.do_savestate( "load 2" );
		}

		// online coop without the coop link refuses; test_coop_savestates.cpp has it with one.
		bool refuses_online_coop( practice_rig_t& rig ) {
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.savestate( "save", "2" );
			rig.savestate( "load", "2" );

			return rig.asked_savestate( ) == "" && rig.said( "the coop link couldn't start" );
		}

		// split screen has both players here.
		bool works_in_splitscreen( practice_rig_t& rig ) {
			rig.m_game.m_partner = coop_partner_t::splitscreen;
			rig.savestate( "save", "2" );
			if( !rig.do_savestate( "save 2" ) )
				return false;

			rig.savestate( "load", "2" );
			return rig.do_savestate( "load 2" );
		}

		// instant savestates go to the game, also in challenge mode and split screen, never in online coop
		// without the link; while the game can't do them a save says why.
		bool test_practice_instant_savestates( ) {
			savestates_rig_t rig;
			if( !rig.start( ) || !saves_in_practice( rig ) || !refuses_online_coop( rig ) || !works_in_splitscreen( rig ) )
				return false;

			rig.m_state.m_coop_role     = coop_role_t::none;
			rig.m_game.m_has_savestates = false;
			rig.savestate( "save", "2" );

			return rig.said( rig.m_client.client( ).game( ).instant_savestates_problem( ) );
		}

		// while a takeover's run plays the player, neither a savestate nor a bookmark is saved or loaded.
		bool test_practice_run_plays( ) {
			savestates_rig_t rig;
			if( !rig.start( ) )
				return false;

			rig.m_state.m_player = player_at( 5, 6, 7 );
			rig.set_mode( run_mode_t::practice );

			// one of each is there to load.
			rig.m_practice.action( "save_savestate" );
			rig.m_practice.action( "save_bookmark" );
			if( !rig.do_savestate( "save 1" ) )
				return false;

			// each of the four is refused, with its reason.
			constexpr int hurrying{ 3 };  // what Takeover's private phases count for a run that plays fast
			auto&         takeover = rig.m_client.get< takeover::Takeover >( );
			g_set_phase( takeover, hurrying );

			const struct {
				const char* m_action;
				const char* m_toast;
			} refused[]{
			    { "save_savestate", "savestates: wait until the takeover gives you the controls\n" },
			    { "load_savestate", "savestates: wait until the takeover gives you the controls\n" },
			    { "save_bookmark", "bookmarks: wait until the takeover gives you the controls\n" },
			    { "load_bookmark", "bookmarks: wait until the takeover gives you the controls\n" },
			};

			rig.new_toasts( );
			for( const auto& [ action, toast ] : refused ) {
				rig.m_practice.action( action );
				if( rig.new_toasts( ) != toast )
					return false;
			}

			if( rig.asked_savestate( ) != "" || rig.moved_to( ) != 0 )
				return false;

			// the player has the controls.
			g_set_phase( takeover, 0 );
			rig.m_practice.action( "save_savestate" );
			if( !rig.do_savestate( "save 1" ) )
				return false;

			rig.m_practice.action( "load_savestate" );
			rig.m_practice.action( "load_bookmark" );

			return rig.do_savestate( "load 1" ) && rig.moved_to( ) == 5;
		}

		// the binds' actions: slot 2 from the setting.
		bool binds_use_slot( practice_rig_t& rig ) {
			Config& config = rig.m_client.config( );
			if( !config.set_integer( config.find( savestate_slot_setting ), 2 ) )
				return false;

			if( !rig.m_practice.action( "save_savestate" ) || !rig.do_savestate( "save 2" ) )
				return false;

			return rig.m_practice.action( "load_savestate" ) && rig.do_savestate( "load 2" );
		}

		// savestates are instant ones or none: a start without them says what they need, and run mode and a
		// switched-off row refuse first.
		bool test_practice_savestates( ) {
			savestates_rig_t rig;
			if( !rig.start( ) )
				return false;

			rig.savestate( "save", "2" );
			if( rig.asked_savestate( ) != "" )
				return false;

			// a start without them.
			const char* const needs = "savestates need instant savestates, which only Practice mode's restart brings";
			rig.set_mode( run_mode_t::practice );
			rig.new_toasts( );

			rig.set_savestates( false );
			rig.savestate( "save", "2" );
			rig.savestate( "load", "2" );
			if( !rig.m_practice.action( "save_savestate" ) || rig.asked_savestate( ) != "" || !rig.said( needs ) ||
			    !starts_with( rig.new_toasts( ), needs ) )
				return false;

			// the row off.
			rig.set_savestates( true );
			rig.m_client.client( ).set_feature( Savestates::which( ), 0 );
			rig.savestate( "save", "2" );
			if( rig.asked_savestate( ) != "" || !rig.said( "Can't use savestates. The tool is switched off" ) )
				return false;

			// a slot there isn't.
			rig.m_client.client( ).set_feature( Savestates::which( ), 1 );
			rig.savestate( "save", "0" );
			if( rig.asked_savestate( ) != "" || !rig.said( "the slot is a number from 1 to 9" ) )
				return false;

			return binds_use_slot( rig );
		}

		constexpr test_t tests[]{
		    { "practice tools savestates", test_practice_savestates },
		    { "practice instant savestates", test_practice_instant_savestates },
		    { "practice while a run plays", test_practice_run_plays },
		};
	}

	// what the takeover does now. the type of its phase is private too, so only this can name both.
	template < auto phase >
	struct takeover_phase_t {
		static void set( takeover::Takeover& takeover, int value ) {
			takeover.*phase = static_cast< std::remove_reference_t< decltype( takeover.*phase ) > >( value );
		}

		static inline const bool filled_in = ( g_set_phase = &set, true );
	};
	template struct takeover_phase_t< &takeover::Takeover::m_phase >;

	// practice save tests go here, in this file only.
	const add_tests_t add{ tests };
}
