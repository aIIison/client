#include "replay.h"

#include "console.h"
#include "demo_files/demo_lag.h"
#include "demos/demos.h"
#include "falls.h"
#include "press_ticks.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>

// what the run's player did to the world, and the same done in our game
// when it didn't happen there on its own (docs/recorded_partner.md,
// "The run's outcomes").
namespace p2sr::recorded_partner {
	namespace {
		constexpr float flight_ticks_per_second{ 60.0f };
		// a flight's speed is taken over this many ticks of its packets.
		constexpr std::int32_t flight_speed_ticks{ 6 };
		// our object is looked for this near where we saw it, in units: it
		// moves on before the console line runs.
		constexpr float object_reach{ 32.0f };

		// p2sr_o is the prop_portal of that index. the console splits a line at
		// semicolons, so the walk is a function calling itself; Portal 2's
		// VScript has no EntIndexToHScript.
		std::string find_portal_script( std::int32_t index ) {
			return R"({::p2sr_f<-function(p,i){return(!p||p.entindex()==i)?p:p2sr_f(Entities.FindByClassname(p,"prop_portal"),i)}} )"
			       R"({::p2sr_o<-p2sr_f(Entities.FindByClassname(null,"prop_portal"),)" +
			       std::to_string( index ) + ")} ";
		}

		partner_outcome_t make_outcome( std::int32_t tick, outcome_kind_t kind, std::int32_t entity, const char* name,
		                                const vector_t& position ) {
			partner_outcome_t outcome{ };
			outcome.m_tick   = tick;
			outcome.m_kind   = kind;
			outcome.m_entity = entity;
			copy_text( outcome.m_name, sizeof( outcome.m_name ), name );
			outcome.m_position = position;

			return outcome;
		}

		// the tick of the player's use (a command pressing it that the one before
		// didn't) that something changed after: the nearest to the tick before, up
		// to use_lead earlier; -1 for none. a guest's must have run by the packet
		// that shows the change, whatever its own tick.
		std::int32_t use_tick( const replay_demo_t& demo, std::int32_t changed ) noexcept {
			const auto    shown = demos::packet_showing( demo.m_packets, changed );
			std::int32_t  found{ -1 };
			std::uint32_t before{ };

			for( const demos::demo_usercmd_t& one : demo.m_commands ) {
				const bool pressed = ( one.m_command.m_buttons & ~before & button_use ) != 0;
				before             = one.m_command.m_buttons;

				if( !pressed || ( shown == demo.m_packets.end( ) ? one.m_tick > changed
				                                                 : one.m_command.m_number > shown->m_acknowledged ) )
					continue;

				const std::int32_t ran = ran_on( demo, one );

				if( ran >= changed - use_lead &&
				    ( found < 0 || std::abs( ran - changed + 1 ) <= std::abs( found - changed + 1 ) ) )
					found = ran;
			}

			return found;
		}

		// a name or class the console line can hold: no quotes, and no
		// separators of an output.
		bool plain( const char* text ) noexcept {
			return text[ 0 ] && !std::strpbrk( text, "\":,;{}" );
		}

		// the VScript expression for our entity of an outcome: the button
		// named as in the run nearest its place, or the object or unnamed
		// button of class nearest at.
		bool find_script( const partner_outcome_t& outcome, const char* class_name, const vector_t& at, char* text,
		                  std::size_t size ) {
			int written{ };

			if( outcome.m_kind == outcome_kind_t::pickup || outcome.m_kind == outcome_kind_t::drop ||
			    !outcome.m_name[ 0 ] ) {
				if( !class_name || !plain( class_name ) )
					return false;

				written = std::snprintf( text, size,
				                         R"(Entities.FindByClassnameNearest("%s",Vector(%.2f,%.2f,%.2f),%.0f))",
				                         class_name, static_cast< double >( at.m_x ), static_cast< double >( at.m_y ),
				                         static_cast< double >( at.m_z ), static_cast< double >( object_reach ) );
			} else {
				if( !plain( outcome.m_name ) )
					return false;

				written = std::snprintf( text, size, R"(Entities.FindByNameNearest("%s",Vector(%.2f,%.2f,%.2f),64))",
				                         outcome.m_name, static_cast< double >( outcome.m_position.m_x ),
				                         static_cast< double >( outcome.m_position.m_y ),
				                         static_cast< double >( outcome.m_position.m_z ) );
			}

			return written > 0 && static_cast< std::size_t >( written ) < size;
		}

		// its name in the log: the entity's, else what it is.
		const char* label( const partner_outcome_t& outcome ) noexcept {
			if( outcome.m_name[ 0 ] )
				return outcome.m_name;

			return outcome.m_kind == outcome_kind_t::pickup || outcome.m_kind == outcome_kind_t::drop
			           ? "an object"
			           : "an unnamed button";
		}

		bool settled( const partner_outcome_t& outcome ) noexcept {
			return outcome.m_landed >= 0 || outcome.m_delivered >= 0 || outcome.m_missed;
		}
	}

	const char* outcome_kind_name( outcome_kind_t kind ) noexcept {
		switch( kind ) {
		case outcome_kind_t::press:
			return "press";
		case outcome_kind_t::release:
			return "release";
		case outcome_kind_t::use:
			return "use";
		case outcome_kind_t::pickup:
			return "pickup";
		case outcome_kind_t::drop:
			return "drop";
		case outcome_kind_t::portal:
			return "portal";
		}

		return "?";
	}

	bool outcome_down( outcome_kind_t kind ) noexcept {
		return kind != outcome_kind_t::release && kind != outcome_kind_t::drop;
	}

	float use_distance( const std::vector< demos::gate_t >& gates, std::int32_t tick, const vector_t& eye,
	                    const vector_t& target, const demos::gate_t** entry, const demos::gate_t** exit ) noexcept {
		const auto open = [ tick ]( const demos::gate_t& gate ) {
			return gate.m_kind == demos::gate_kind_t::portal && gate.m_open <= tick &&
			       ( gate.m_close < 0 || gate.m_close > tick );
		};
		float best = apart( eye, target );

		for( const demos::gate_t& near : gates ) {
			if( !open( near ) )
				continue;

			for( const demos::gate_t& far : gates ) {
				const float away = apart( eye, near.m_position ) + apart( far.m_position, target );

				if( !open( far ) || far.m_owner != near.m_owner || far.m_portal == near.m_portal || away >= best )
					continue;

				best = away;

				if( entry )
					*entry = &near;

				if( exit )
					*exit = &far;
			}
		}

		return best;
	}

	namespace {
		// the floor buttons it went onto and off: touched by it, or by what it
		// held, and not nearer to the other player.
		void touch_outcomes( const replay_demo_t& demo, const std::vector< demos::demo_moment_t >* other,
		                     std::vector< partner_outcome_t >& outcomes ) {
			std::vector< std::int32_t > pressed;  // the floor buttons down under it

			for( const demos::press_change_t& change : demo.m_presses ) {
				if( change.m_tick <= demo.m_run_start || change.m_kind != demos::press_kind_t::touch )
					continue;

				const auto down = std::find( pressed.begin( ), pressed.end( ), change.m_entity );

				if( !change.m_down ) {
					if( down == pressed.end( ) )
						continue;

					pressed.erase( down );
					outcomes.push_back( make_outcome( change.m_tick, outcome_kind_t::release, change.m_entity,
					                                  change.m_name, change.m_position ) );
					continue;
				}

				path_t at{ };

				if( down != pressed.end( ) || !path_at( demo.m_moments, change.m_tick, at ) )
					continue;

				float  away = apart( raised( at.m_position, middle_height ), change.m_position );
				path_t theirs{ };

				// a held ball or cube presses one too (Separation's ball button).
				for( const partner_held_t& held : demo.m_held ) {
					path_t object{ };

					if( held.m_from <= change.m_tick && change.m_tick <= held.m_to &&
					    path_at( held.m_path, change.m_tick, object ) )
						away = std::min( away, apart( object.m_position, change.m_position ) );
				}

				if( away > touch_reach ||
				    ( other && path_at( *other, change.m_tick, theirs ) &&
				      apart( raised( theirs.m_position, middle_height ), change.m_position ) < away ) )
					continue;

				pressed.push_back( change.m_entity );
				outcomes.push_back( make_outcome( change.m_tick, outcome_kind_t::press, change.m_entity, change.m_name,
				                                  change.m_position ) );
			}
		}

		// the buttons it used: the nearest one for each use.
		void use_outcomes( const replay_demo_t& demo, std::vector< partner_outcome_t >& outcomes ) {
			struct used_t {
				std::int32_t m_use;
				float        m_away;
			};
			std::vector< partner_outcome_t > uses;
			std::vector< used_t >            used;

			for( const demos::press_change_t& change : demo.m_presses ) {
				if( change.m_tick <= demo.m_run_start || change.m_kind == demos::press_kind_t::touch || !change.m_down )
					continue;

				path_t             at{ };
				const std::int32_t use = use_tick( demo, change.m_tick );

				if( use < 0 || !path_at( demo.m_moments, use, at ) )
					continue;

				const float away = use_distance( demo.m_gates, use, raised( at.m_position, eye_height ),
				                                 change.m_position );

				if( away > use_reach )
					continue;

				const auto same = std::find_if( used.begin( ), used.end( ),
				                                [ use ]( const used_t& one ) { return one.m_use == use; } );

				const partner_outcome_t outcome = make_outcome( change.m_tick, outcome_kind_t::use, change.m_entity,
				                                                change.m_name, change.m_position );

				if( same == used.end( ) ) {
					used.push_back( { use, away } );
					uses.push_back( outcome );
				} else if( away < same->m_away ) {
					same->m_away                                               = away;
					uses[ static_cast< std::size_t >( same - used.begin( ) ) ] = outcome;
				}
			}

			outcomes.insert( outcomes.end( ), uses.begin( ), uses.end( ) );
		}

		// what it picked up and dropped.
		void hand_outcomes( const replay_demo_t& demo, std::vector< partner_outcome_t >& outcomes ) {
			for( const partner_held_t& held : demo.m_held ) {
				if( held.m_from <= demo.m_run_start || held.m_path.empty( ) )
					continue;

				outcomes.push_back( make_outcome( held.m_from, outcome_kind_t::pickup, held.m_entity, "",
				                                  held.m_path.front( ).m_position ) );

				if( held.m_to != ( std::numeric_limits< std::int32_t >::max )( ) )
					outcomes.push_back( make_outcome( held.m_to, outcome_kind_t::drop, held.m_entity, "",
					                                  held.m_path.back( ).m_position ) );
			}
		}

		// its own portals.
		void portal_outcomes( const replay_demo_t& demo, std::vector< partner_outcome_t >& outcomes ) {
			const std::int32_t own = portal_owner( demo.m_robot );

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind != demos::gate_kind_t::portal || own == 0 || gate.m_owner != own ||
				    gate.m_open <= demo.m_run_start )
					continue;

				partner_outcome_t portal = make_outcome( gate.m_open, outcome_kind_t::portal, -1, gate.m_name,
				                                         gate.m_position );
				portal.m_portal          = gate.m_portal;
				portal.m_angles          = gate.m_angles;
				outcomes.push_back( portal );
			}
		}
	}

	void outcomes_from( const replay_demo_t& demo, const std::vector< demos::demo_moment_t >* other,
	                    std::vector< partner_outcome_t >& outcomes ) {
		outcomes.clear( );
		touch_outcomes( demo, other, outcomes );
		use_outcomes( demo, outcomes );
		hand_outcomes( demo, outcomes );
		portal_outcomes( demo, outcomes );
		std::stable_sort( outcomes.begin( ), outcomes.end( ),
		                  []( const partner_outcome_t& left, const partner_outcome_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );
	}

	bool share_outcomes( const std::uint8_t* other, std::size_t size, replay_demo_t& demo ) {
		if( !same_run( demos::last_server_tick( other, size ), demo.m_last_server ) )
			return false;

		// its positions on the server's clock, as the demo's own (to_run_clock).
		std::vector< demos::demo_moment_t >  moments;
		std::vector< demos::demo_usercmd_t > none;

		demos::read_moments( other, size, moments );
		to_run_clock( none, moments );

		std::vector< demos::carried_t >      carried;
		std::vector< demos::taken_t >        taken;
		std::vector< demos::object_place_t > objects;

		demos::read_carried( other, size, carried, &taken, &objects );
		falls_from( demo.m_objects, objects, demo.m_falls );

		if( !demo.m_packets.empty( ) ) {
			std::vector< demos::press_change_t > seen;
			demos::read_presses( other, size, seen );
			take_presses( demo, std::move( seen ) );
			demo.m_host_taken = std::move( taken );
		}

		outcomes_from( demo, &moments, demo.m_outcomes );

		return true;
	}

	bool relay_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name, const vector_t& at,
	                    std::string& command ) {
		command.clear( );

		char find[ 256 ];

		if( outcome.m_kind == outcome_kind_t::portal || outcome.m_entity < 0 || ( slot != 0 && slot != 1 ) ||
		    !find_script( outcome, class_name, at, find, sizeof( find ) ) )
			return false;

		const bool button = outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::release ||
		                    outcome.m_kind == outcome_kind_t::use;
		char      line[ 1024 ];
		const int written = std::snprintf(
		    line, sizeof( line ),
		    R"(cmd1 script {if(!Entities.FindByName(null,"%s"))Entities.CreateByClassname("info_target").__KeyValueFromString("targetname","%s")} {::p2sr_o<-%s} )"
		    R"({if(p2sr_o)EntFireByHandle(p2sr_o,"AddOutput","%s %s:FireUser4:p2sr %d %d 1:0:-1",0,null,null)} )"
		    R"({if(p2sr_o)EntFireByHandle(p2sr_o,"AddOutput","%s %s:FireUser4:p2sr %d %d 0:0:-1",0,null,null)})",
		    outcome_relay, outcome_relay, find, button ? "OnPressed" : "OnPhysGunPickup", outcome_relay, slot,
		    outcome.m_entity, button ? "OnUnPressed" : "OnPhysGunDrop", outcome_relay, slot, outcome.m_entity );

		if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( line ) )
			return false;

		command = line;

		return true;
	}

	bool relay_heard( const char* target, const char* input, const char* parameter, std::int32_t& slot,
	                  std::int32_t& entity, bool& down ) noexcept {
		if( !target || !input || !parameter || !equal_without_case( target, outcome_relay ) ||
		    !equal_without_case( input, "FireUser4" ) || std::strncmp( parameter, "p2sr ", 5 ) != 0 )
			return false;

		long        values[ 3 ]{ };
		const char* at = parameter + 5;

		for( long& value : values ) {
			char* end = nullptr;
			value     = std::strtol( at, &end, 10 );

			if( end == at )
				return false;

			at = end;
		}

		if( *at != '\0' || values[ 0 ] < 0 || values[ 0 ] > 1 || values[ 1 ] < 0 || values[ 1 ] >= max_entity_index ||
		    values[ 2 ] < 0 || values[ 2 ] > 1 )
			return false;

		slot   = static_cast< std::int32_t >( values[ 0 ] );
		entity = static_cast< std::int32_t >( values[ 1 ] );
		down   = values[ 2 ] == 1;

		return true;
	}

	bool deliver_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name,
	                      const vector_t& at, std::string& command ) {
		command.clear( );

		if( outcome.m_kind == outcome_kind_t::portal || ( slot != 0 && slot != 1 ) )
			return false;

		const char* player = player_script( slot );
		char        line[ 1024 ];
		int         written{ };

		if( outcome.m_kind == outcome_kind_t::drop )
			written = std::snprintf( line, sizeof( line ),
			                         R"(cmd1 script {EntFireByHandle(%s,"ForceDropPhysObjects","",0,null,null)})",
			                         player );
		else {
			char find[ 256 ];

			if( !find_script( outcome, class_name, at, find, sizeof( find ) ) )
				return false;

			const char* input = outcome.m_kind == outcome_kind_t::press     ? "PressIn"
			                    : outcome.m_kind == outcome_kind_t::release ? "PressOut"
			                                                                : "Use";
			written =
			    std::snprintf( line, sizeof( line ),
			                   R"(cmd1 script {::p2sr_o<-%s} {if(p2sr_o)EntFireByHandle(p2sr_o,"%s","",0,%s,%s)})",
			                   find, input, player, player );
		}

		if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( line ) )
			return false;

		command = line;

		return true;
	}

	bool portal_lands( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position,
	                   std::int32_t tick ) noexcept {
		return outcome.m_kind == outcome_kind_t::portal && outcome.m_portal == portal + 1 &&
		       tick >= outcome.m_tick - outcome_early && tick <= outcome.m_tick + outcome_late &&
		       apart( position, outcome.m_position ) <= portal_reach;
	}

	bool misplaced( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position,
	                std::int32_t tick ) noexcept {
		return outcome.m_kind == outcome_kind_t::portal && outcome.m_portal == portal + 1 &&
		       tick >= outcome.m_tick - outcome_early && tick <= outcome.m_tick + outcome_late &&
		       apart( position, outcome.m_position ) > portal_reach;
	}

	std::int32_t due_tick( const partner_outcome_t& outcome ) noexcept {
		if( outcome.m_misplaced )
			return outcome.m_tick;

		if( outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::release )
			return outcome.m_tick + 1;

		std::int32_t due = outcome.m_tick + outcome_late;

		if( outcome.m_shot >= 0 )
			due = std::min( due, std::max( outcome.m_tick, outcome.m_shot + 1 ) );

		return outcome.m_needed < 0 ? due
		                            : std::min( due, std::max( outcome.m_needed - step_lead, outcome.m_tick + 1 ) );
	}

	std::int32_t linked_portal( entity_fn_t entity, void* context, std::int32_t slot, std::int32_t portal ) {
		server_entity_t found{ };

		// the players are the entities after the world.
		if( !entity || ( slot != 0 && slot != 1 ) || ( portal != 1 && portal != 2 ) ||
		    !entity( context, slot + 1, found ) || found.m_weapon < 0 || !entity( context, found.m_weapon, found ) ||
		    !found.m_class || std::strcmp( found.m_class, "weapon_portalgun" ) != 0 || found.m_linkage < 0 )
			return -1;

		const std::int32_t linkage = found.m_linkage;

		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( entity( context, index, found ) && found.m_class && std::strcmp( found.m_class, "prop_portal" ) == 0 &&
			    found.m_linkage == linkage && found.m_second == ( portal == 2 ) )
				return index;
		}

		return -1;
	}

	portal_fallback_t portal_fallback( const partner_outcome_t& outcome, const own_portal_t& ours,
	                                   std::int32_t linked ) noexcept {
		if( outcome.m_landed >= 0 )
			return portal_fallback_t::landed;

		if( linked >= 0 )
			return portal_fallback_t::linked;

		return ours.m_known ? portal_fallback_t::place : portal_fallback_t::no_portal;
	}

	std::string close_portal_command( std::int32_t index ) {
		return "cmd1 script " + find_portal_script( index ) +
		       R"({if(p2sr_o)EntFireByHandle(p2sr_o,"Fizzle","",0,null,null)})";
	}

	bool place_portal_command( const partner_outcome_t& outcome, portal_fallback_t fallback, const own_portal_t& ours,
	                           std::int32_t linked, std::string& command ) {
		command.clear( );

		if( outcome.m_kind != outcome_kind_t::portal || ( outcome.m_portal != 1 && outcome.m_portal != 2 ) ||
		    ( fallback != portal_fallback_t::linked && fallback != portal_fallback_t::place ) ||
		    ( fallback == portal_fallback_t::linked && linked < 0 ) )
			return false;

		const auto number = []( float value ) { return static_cast< double >( value ); };
		// the prop_portal of that index, or the one at ours.
		char find[ 256 ]{ };

		if( fallback == portal_fallback_t::linked )
			copy_text( find, sizeof( find ), find_portal_script( linked ).c_str( ) );
		else
			std::snprintf( find, sizeof( find ),
			               R"({::p2sr_o<-Entities.FindByClassnameNearest("prop_portal",Vector(%.2f,%.2f,%.2f),%.0f)} )",
			               number( ours.m_position.m_x ), number( ours.m_position.m_y ), number( ours.m_position.m_z ),
			               number( portal_find_reach ) );

		// the console takes lines up to 511 characters; a longer one isn't run.
		char      line[ 512 ];
		const int written = std::snprintf(
		    line, sizeof( line ),
		    R"(cmd1 script %s{if(p2sr_o)EntFireByHandle(p2sr_o,"NewLocation","%.3f %.3f %.3f %.3f %.3f %.3f",0,null,null)})",
		    find, number( outcome.m_position.m_x ), number( outcome.m_position.m_y ), number( outcome.m_position.m_z ),
		    number( outcome.m_angles.m_x ), number( outcome.m_angles.m_y ), number( outcome.m_angles.m_z ) );

		if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( line ) )
			return false;

		command = line;

		return true;
	}

	bool flight_start( const replay_demo_t& demo, const partner_held_t& held, demos::demo_moment_t& start,
	                   vector_t& velocity ) noexcept {
		std::int32_t tick{ };
		vector_t     place{ };

		if( !held.m_name[ 0 ] || held.m_coming.size( ) < 2 || !catch_hold( demo, held, tick, place ) )
			return false;

		// its speed over the first packets of the flight: a guest's come every
		// 3 or 4 ticks, each place rounded.
		start = held.m_coming.front( );

		const demos::demo_moment_t* next = &held.m_coming[ 1 ];

		for( const demos::demo_moment_t& one : held.m_coming ) {
			next = &one;

			if( one.m_tick - start.m_tick >= flight_speed_ticks )
				break;
		}

		const float ticks = static_cast< float >( next->m_tick - start.m_tick );

		if( ticks <= 0.0f )
			return false;

		const float per_second = flight_ticks_per_second / ticks;

		velocity.m_x = ( next->m_position.m_x - start.m_position.m_x ) * per_second;
		velocity.m_y = ( next->m_position.m_y - start.m_position.m_y ) * per_second;
		velocity.m_z = ( next->m_position.m_z - start.m_position.m_z ) * per_second;

		return true;
	}

	bool Replay::holds( std::int32_t slot, std::int32_t index ) const {
		std::int64_t held{ -1 };
		return index >= 0 && m_sources.m_field &&
		       m_sources.m_field( m_sources.m_context, slot + 1, "m_hAttachedObject", held ) && held == index;
	}

	// on the tick its kept flight starts, ours of the run's object's name,
	// the nearest to the run's, is put where the run's was with its speed,
	// unless it is there already. back in time (a savestate) it comes
	// again; one passed over by a jump ahead is left.
	void Replay::fly( std::int32_t tick ) {
		if( !m_sources.m_entity || !m_sources.m_move )
			return;

		for( partner_held_t& held : m_demo.m_held ) {
			demos::demo_moment_t start{ };
			vector_t             velocity{ };

			if( held.m_flown || held.m_coming.empty( ) || tick < held.m_coming.front( ).m_tick ||
			    !flight_start( m_demo, held, start, velocity ) )
				continue;

			held.m_flown = true;

			if( tick - start.m_tick > outcome_late )
				continue;

			std::int32_t    nearest{ -1 };
			float           best{ };
			server_entity_t found{ };

			for( std::int32_t index = 1; index < max_entity_index; ++index ) {
				if( !m_sources.m_entity( m_sources.m_context, index, found ) || !carriable( found.m_class ) ||
				    !found.m_name || !equal_without_case( found.m_name, held.m_name ) )
					continue;

				const float away = apart( found.m_position, start.m_position );

				if( nearest < 0 || away < best ) {
					nearest = index;
					best    = away;
				}
			}

			if( nearest < 0 ) {
				console_detail( "[p2sr] %s: nothing of ours is named %s, the run's object it catches at run tick %d, "
				                "to put on the run's flight\n",
				                m_name, held.m_name, held.m_from );
				continue;
			}

			if( best <= catch_reach )
				continue;

			if( m_sources.m_move( m_sources.m_context, nearest, &start.m_position, nullptr, &velocity ) )
				console_detail( "[p2sr] %s: ours of %s (%d), the run's object it catches at run tick %d, was %.0f "
				                "units from the run's at run tick %d; it is put on the run's "
				                "flight there (%.1f %.1f %.1f, %.0f units a second)\n",
				                m_name, held.m_name, nearest, held.m_from, static_cast< double >( best ), start.m_tick,
				                static_cast< double >( start.m_position.m_x ),
				                static_cast< double >( start.m_position.m_y ),
				                static_cast< double >( start.m_position.m_z ),
				                static_cast< double >( std::hypot( velocity.m_x, velocity.m_y, velocity.m_z ) ) );
		}
	}

	bool Replay::ours( std::int32_t entity, const vector_t& position, std::int32_t& index,
	                   server_entity_t& found ) const {
		if( !m_sources.m_entity )
			return false;

		// the one the held sync keeps in its hands, else the nearest.
		for( const partner_held_t& held : m_demo.m_held ) {
			if( held.m_entity == entity && held.m_ours >= 0 &&
			    m_sources.m_entity( m_sources.m_context, held.m_ours, found ) && carriable( found.m_class ) ) {
				index = held.m_ours;
				return true;
			}
		}

		index = match_entity( entity, position, m_sources.m_entity, m_sources.m_context );

		return index >= 0 && m_sources.m_entity( m_sources.m_context, index, found ) && found.m_class;
	}

	bool Replay::our_button( const partner_outcome_t& outcome, server_entity_t& found ) const {
		// a named one is found by its name (find_script).
		if( outcome.m_name[ 0 ] )
			return true;

		if( !m_sources.m_entity || !m_sources.m_entity( m_sources.m_context, outcome.m_entity, found ) ||
		    !found.m_class )
			return false;

		found.m_position = outcome.m_position;

		return true;
	}

	void Replay::use_ours( const demos::usercmd_t& recorded, std::int32_t tick, player_command_t& command ) {
		server_entity_t found{ };

		if( recorded.m_used <= 0 || !m_sources.m_entity )
			return;

		std::int32_t through{ };

		if( recorded.m_used_through > 0 ) {
			const demos::gate_t* portal  = gate_of( m_demo.m_gates, demos::gate_kind_t::portal, recorded.m_used_through,
			                                        tick );
			const bool           swapped = portal && m_swap_portals && portal->m_owner - 1 == m_slot;

			through = portal && portal->m_owner > 0
			              ? live_portal( portal->m_owner - 1, swapped ? 3 - portal->m_portal : portal->m_portal,
			                             m_last_tick )
			              : -1;

			if( through < 0 )
				return;
		}

		// an object may be made during the run: found as a pickup's. the map's
		// have the run's index.
		std::int32_t index = recorded.m_used;
		const auto   held =
		    std::find_if( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& one ) {
			    return one.m_entity == recorded.m_used && one.m_to >= tick && !one.m_path.empty( );
		    } );

		if( held != m_demo.m_held.end( )
		        ? !ours( recorded.m_used, held->m_path.front( ).m_position, index, found )
		        : !m_sources.m_entity( m_sources.m_context, index, found ) || carriable( found.m_class ) )
			return;

		command.m_used         = static_cast< std::int16_t >( index );
		command.m_used_through = static_cast< std::int16_t >( through );
	}

	bool Replay::surface_behind( const vector_t& at, const vector_t& out ) const {
		constexpr float depth{ 4.0f }, half{ 0.5f };
		sweep_t         hit{ };

		return m_sources.m_sweep( m_sources.m_context, offset_by( at, out, depth ), offset_by( at, out, -depth ),
		                          { -half, -half, -half }, { half, half, half }, nullptr, 0, m_slot + 1, hit ) &&
		       hit.m_hit && !hit.m_start_solid;
	}

	// a surface behind the whole of a portal there, and room in front of it.
	bool Replay::on_surface( const vector_t& place, const vector_t& angles ) const {
		const vector_t out   = forward_of( angles );
		const auto     spots = portal_spots( place, angles );

		return m_sources.m_sweep && std::all_of( spots.begin( ), spots.end( ),
		                                         [ & ]( const vector_t& at ) { return surface_behind( at, out ); } );
	}

	// the last trip of its track after a tick through the pair the player had up then, when one
	// of that pair is at place; -1 none.
	std::int32_t Replay::last_trip( std::int32_t tick, const vector_t& place ) {
		std::int32_t last{ -1 };

		for( const body_item_t& item : m_demo.m_items ) {
			vector_t in{ }, out{ };

			if( item.m_kind != body_item_kind_t::trip || item.m_tick <= tick || item.m_gates[ 0 ] < 0 ||
			    item.m_gates[ 1 ] < 0 )
				continue;

			const demos::gate_t& entry  = m_demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ];
			const demos::gate_t& exit   = m_demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ];
			const auto           theirs = [ & ]( const demos::gate_t& gate ) {
                return gate.m_owner == 3 - portal_owner( m_demo.m_robot ) && gate.m_open <= tick &&
                       ( gate.m_close < 0 || gate.m_close >= item.m_tick );
			};
			vector_t shift{ };

			if( theirs( entry ) && theirs( exit ) && portals_shift( 1 - m_slot, entry, exit, in, out ) &&
			    ( portal_shift( entry, place, shift ) || portal_shift( exit, place, shift ) ) )
				last = std::max( last, item.m_tick );
		}

		return last;
	}

	// a shot that would land on a portal of the player's it still goes through
	// would take that down: it stood elsewhere in the run. it aims beside
	// it, as a person who sees it does, on every command until the portal is there;
	// where there is no room it shoots as in the run.
	void Replay::spare_portals( std::int32_t tick, player_command_t& command ) {
		const std::uint32_t down = command.m_buttons & ( button_attack | button_attack2 );
		path_t              path{ };

		if( down == 0 || m_exact || !m_gives_way || !m_sources.m_entity || !path_at( m_demo.m_moments, tick, path ) )
			return;

		// one made later than in the run (wait_shot) is still for that portal.
		const std::int32_t first = tick == m_shot_fire ? m_shot_from : tick;
		const auto         found =
		    std::find_if( m_demo.m_outcomes.begin( ), m_demo.m_outcomes.end( ), [ & ]( const partner_outcome_t& one ) {
			    return one.m_kind == outcome_kind_t::portal && one.m_tick >= first &&
			           ( down & ( one.m_portal == 1 ? button_attack : button_attack2 ) ) != 0 && !settled( one );
		    } );

		if( found == m_demo.m_outcomes.end( ) || found->m_tick > tick + outcome_late + shot_span )
			return;

		// through a portal it can't be turned.
		const demos::runner_state_t* state = demos::runner_at( m_demo.m_runner_states, tick );
		const vector_t eye = raised( path.m_position, state && state->m_ducked ? ducked_eye_height : eye_height );
		const vector_t was = facing( eye, offset_by( found->m_position, found->m_beside, -1.0f ) );

		if( view_apart( was, command.m_angles ) > straight_shot )
			return;

		if( apart( found->m_beside, { } ) == 0.0f )
			move_beside( *found, tick );

		if( apart( found->m_beside, { } ) == 0.0f )
			return;

		const vector_t aim = facing( eye, found->m_position );
		command.m_angles   = offset_by( command.m_angles,
		                                { aim.m_x - was.m_x, std::remainder( aim.m_y - was.m_y, 360.0f ), 0.0f } );
	}

	void Replay::move_beside( partner_outcome_t& outcome, std::int32_t tick ) {
		demos::gate_t gate{ };
		gate.m_position = outcome.m_position;
		gate.m_angles   = outcome.m_angles;

		// theirs stood there in the run too: its own shot took it down, or a late player is about to move it.
		if( std::any_of( m_demo.m_gates.begin( ), m_demo.m_gates.end( ), [ & ]( const demos::gate_t& one ) {
			    return one.m_owner == 3 - portal_owner( m_demo.m_robot ) && one.m_open <= tick &&
			           serves( gate, one.m_position );
		    } ) )
			return;

		// clear of theirs, and of its own other one.
		std::vector< vector_t > live;
		std::int32_t            through{ -1 };

		for( const std::int32_t slot : { 1 - m_slot, m_slot } ) {
			for( const std::int32_t portal : { 1, 2 } ) {
				server_entity_t    found{ };
				const std::int32_t index =
				    slot == m_slot && portal == outcome.m_portal ? -1 : live_portal( slot, portal, m_last_tick );

				if( index < 0 || !m_sources.m_entity( m_sources.m_context, index, found ) || !found.m_placed )
					continue;

				live.push_back( found.m_position );

				if( slot != m_slot && serves( gate, found.m_position ) )
					through = std::max( through, last_trip( tick, found.m_position ) );
			}
		}

		// it needs its own there before it is through: one of the two is lost anyway.
		if( through < 0 || ( outcome.m_needed >= 0 && outcome.m_needed <= through ) )
			return;

		vector_t   place{ };
		const auto usable = [ & ]( const vector_t& at ) {
			// its own way through there follows a portal only so far.
			vector_t shift{ };
			return ( outcome.m_needed < 0 || portal_shift( gate, at, shift ) ) && on_surface( at, outcome.m_angles );
		};

		if( !place_clear( gate, live, usable, place ) )
			return;

		outcome.m_beside   = offset_by( place, outcome.m_position, -1.0f );
		outcome.m_position = place;
		console_detail( "[p2sr] %s: its shot at run tick %d would take down a portal it still goes through at %d; it "
		                "aims %.0f units beside, at %.1f %.1f %.1f\n",
		                m_name, tick, through, static_cast< double >( apart( outcome.m_beside, { } ) ),
		                static_cast< double >( place.m_x ), static_cast< double >( place.m_y ),
		                static_cast< double >( place.m_z ) );
	}

	void Replay::report_outcomes( ) {
		if( m_outcomes_reported || m_outcome_tick < 0 || m_demo.m_outcomes.empty( ) )
			return;

		m_outcomes_reported = true;
		console_detail( "[p2sr] %s: of its run's %zu outcomes, %u happened in our game, %u were done for it and %u "
		                "were missed (to run tick %d)\n",
		                m_name, m_demo.m_outcomes.size( ), m_outcomes_landed, m_outcomes_delivered, m_outcomes_missed,
		                m_outcome_tick );
	}

	void Replay::reset_outcomes( std::size_t from, std::int32_t tick ) {
		std::vector< partner_outcome_t >& outcomes = m_demo.m_outcomes;

		for( std::size_t index = from; index < outcomes.size( ); ++index ) {
			partner_outcome_t& outcome = outcomes[ index ];
			outcome.m_landed = outcome.m_delivered = outcome.m_armed = outcome.m_shot = -1;

			// a shot from before that tick went where it went.
			if( outcome.m_tick >= tick ) {
				outcome.m_position = offset_by( outcome.m_position, outcome.m_beside, -1.0f );
				outcome.m_beside   = { };
			}

			outcome.m_echoed = outcome.m_missed = outcome.m_misplaced = false;
		}

		for( partner_held_t& held : m_demo.m_held ) {
			held.m_ours  = -2;
			held.m_off   = 0;
			held.m_flown = false;
		}
	}

	// once its turn is near, our entity is set up to say when it does what
	// the run's did (relay_command), once a level for each entity. an
	// object not found yet is looked for again every few ticks.
	void Replay::arm( partner_outcome_t& outcome ) {
		constexpr std::int32_t look_again{ 8 };

		if( outcome.m_kind == outcome_kind_t::portal || !m_sources.m_run ||
		    std::find( m_relayed.begin( ), m_relayed.end( ), outcome.m_entity ) != m_relayed.end( ) ||
		    ( outcome.m_armed >= 0 && m_outcome_tick - outcome.m_armed < look_again ) )
			return;

		outcome.m_armed = m_outcome_tick;

		const bool      object = outcome.m_kind == outcome_kind_t::pickup || outcome.m_kind == outcome_kind_t::drop;
		std::int32_t    index{ -1 };
		server_entity_t found{ };

		if( object ? !ours( outcome.m_entity, outcome.m_position, index, found ) : !our_button( outcome, found ) )
			return;

		std::string command;

		if( !relay_command( outcome, m_slot, found.m_class, found.m_position, command ) )
			return;

		m_relayed.push_back( outcome.m_entity );
		m_sources.m_run( m_sources.m_context, command.c_str( ) );
		console_detail( "[p2sr] %s: listens for what %s (the run's entity %d) does in our game\n", m_name,
		                object ? found.m_class : label( outcome ), outcome.m_entity );
	}

	void Replay::land( partner_outcome_t& outcome, std::int32_t server_tick, const char* how ) {
		outcome.m_landed = server_tick;
		++m_outcomes_landed;
		console_detail( "[p2sr] %s: its %s of %s (run tick %d) happened in our game at run tick %d%s\n", m_name,
		                outcome_kind_name( outcome.m_kind ), label( outcome ), outcome.m_tick, run_tick( server_tick ),
		                how );
	}

	void Replay::miss( partner_outcome_t& outcome, const char* why ) {
		outcome.m_missed = true;
		++m_outcomes_missed;
		console_detail( "[p2sr] %s: its %s of %s at run tick %d (%.0f %.0f %.0f) didn't happen in our game, and %s\n",
		                m_name, outcome_kind_name( outcome.m_kind ), label( outcome ), outcome.m_tick,
		                static_cast< double >( outcome.m_position.m_x ),
		                static_cast< double >( outcome.m_position.m_y ),
		                static_cast< double >( outcome.m_position.m_z ), why );
	}

	// it didn't happen in our game: done for the player as the run's player
	// did it: a portal placed for it (place_portal), and an object in hand
	// (or not) already is.
	void Replay::deliver( partner_outcome_t& outcome, std::int32_t server_tick ) {
		const char* name = label( outcome );

		if( outcome.m_kind == outcome_kind_t::portal ) {
			place_portal( outcome, server_tick );
			return;
		}

		std::int32_t    index{ -1 };
		server_entity_t found{ };
		const bool      object = outcome.m_kind == outcome_kind_t::pickup || outcome.m_kind == outcome_kind_t::drop;

		// a drop needs no object: the player lets go of what it holds.
		if( object && ours( outcome.m_entity, outcome.m_position, index, found ) ) {
			const bool held = holds( m_slot, index );

			if( held == ( outcome.m_kind == outcome_kind_t::pickup ) ) {
				land( outcome, server_tick, held ? ", in its hands already" : ", out of its hands already" );
				return;
			}
		} else if( outcome.m_kind == outcome_kind_t::pickup ) {
			// the nearest that can be carried, to tell why.
			char               why[ 160 ];
			const std::int32_t nearest = match_entity( outcome.m_entity, outcome.m_position, m_sources.m_entity,
			                                           m_sources.m_context, std::numeric_limits< float >::max( ) );

			if( nearest >= 0 && m_sources.m_entity( m_sources.m_context, nearest, found ) )
				std::snprintf(
				    why, sizeof( why ),
				    "nothing of ours is near the run's object (our nearest, %d, is %.0f units off at %.0f %.0f %.0f)",
				    nearest, static_cast< double >( apart( found.m_position, outcome.m_position ) ),
				    static_cast< double >( found.m_position.m_x ), static_cast< double >( found.m_position.m_y ),
				    static_cast< double >( found.m_position.m_z ) );
			else
				copy_text( why, sizeof( why ), "nothing of ours is near the run's object" );

			miss( outcome, why );
			return;
		} else if( !object && !our_button( outcome, found ) ) {
			miss( outcome, "our game has no such button there" );
			return;
		}

		// ours still on its way (a dropper's cube that comes later in our game
		// than in the run) is put where the run took it first.
		vector_t at = found.m_position;

		if( outcome.m_kind == outcome_kind_t::pickup && apart( at, outcome.m_position ) > match_reach &&
		    m_sources.m_move ) {
			const vector_t still{ };

			if( m_sources.m_move( m_sources.m_context, index, &outcome.m_position, nullptr, &still ) ) {
				console_detail( "[p2sr] %s: ours for its pickup at run tick %d (%d) was %.0f units from the run's "
				                "object, so it is put there first\n",
				                m_name, outcome.m_tick, index,
				                static_cast< double >( apart( at, outcome.m_position ) ) );
				at = outcome.m_position;
			}
		}

		std::string command;

		if( !m_sources.m_run || !deliver_command( outcome, m_slot, found.m_class, at, command ) ) {
			miss( outcome, "it can't be done for it" );
			return;
		}

		m_sources.m_run( m_sources.m_context, command.c_str( ) );
		outcome.m_delivered = server_tick;
		++m_outcomes_delivered;
		console_detail(
		    "[p2sr] %s: its %s of %s at run tick %d didn't happen in our game by run tick %d, so it is done for it\n",
		    m_name, outcome_kind_name( outcome.m_kind ), name, outcome.m_tick, run_tick( server_tick ) );
	}

	// its own portal of that pair, the one of its portal gun's linkage group
	// or where our game last placed it, goes to the run's place and facing.
	// without one to find, or without a way to run the
	// line, it is missed.
	void Replay::place_portal( partner_outcome_t& outcome, std::int32_t server_tick ) {
		const char*   name = outcome.m_name[ 0 ] ? outcome.m_name : "a portal";
		own_portal_t& ours = m_own_portals[ outcome.m_portal == 2 ? 1 : 0 ];
		// with its portal buttons exchanged, the run's portal 1 is its 2.
		const std::int32_t      linked   = linked_portal( m_sources.m_entity, m_sources.m_context, m_slot,
                                                   m_swap_portals ? 3 - outcome.m_portal : outcome.m_portal );
		const portal_fallback_t fallback = portal_fallback( outcome, ours, linked );
		const bool              known = fallback == portal_fallback_t::linked || fallback == portal_fallback_t::place;
		std::string             command;

		if( !known || !m_sources.m_run || !place_portal_command( outcome, fallback, ours, linked, command ) ) {
			outcome.m_missed = true;
			++m_outcomes_missed;
			console_detail(
			    "[p2sr] %s: its %s at run tick %d (%.0f %.0f %.0f) didn't land in our game, and %s\n", m_name, name,
			    outcome.m_tick, static_cast< double >( outcome.m_position.m_x ),
			    static_cast< double >( outcome.m_position.m_y ), static_cast< double >( outcome.m_position.m_z ),
			    known ? "it can't be placed for it" : "it has no portal of that pair in our game to place" );
			return;
		}

		m_sources.m_run( m_sources.m_context, command.c_str( ) );
		outcome.m_delivered = server_tick;
		++m_outcomes_delivered;

		if( console_details( ) ) {
			char from[ 64 ];

			if( fallback == portal_fallback_t::linked )
				std::snprintf( from, sizeof( from ), "its prop_portal %d (its portal gun's pair)", linked );
			else
				std::snprintf( from, sizeof( from ), "%.0f units from ours",
				               static_cast< double >( apart( ours.m_position, outcome.m_position ) ) );

			console_detail(
			    "[p2sr] %s: its %s at run tick %d didn't land in our game by run tick %d, so it is placed for it at "
			    "%.1f %.1f %.1f (%.1f %.1f %.1f), %s\n",
			    m_name, name, outcome.m_tick, run_tick( server_tick ), static_cast< double >( outcome.m_position.m_x ),
			    static_cast< double >( outcome.m_position.m_y ), static_cast< double >( outcome.m_position.m_z ),
			    static_cast< double >( outcome.m_angles.m_x ), static_cast< double >( outcome.m_angles.m_y ),
			    static_cast< double >( outcome.m_angles.m_z ), from );
		}

		ours = { outcome.m_position, true };
	}

	// the run's outcomes up to its tick: each set up outcome_arm ahead, and
	// done for the player outcome_late after it unless it happened in our
	// game. back in time (a savestate, a restart) they come again; one
	// passed over by a jump ahead is missed, not done.
	void Replay::outcomes( std::int32_t tick, std::int32_t server_tick ) {
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;

		if( list.empty( ) )
			return;

		// back in time (a savestate) the entities may have lost the relay's
		// outputs: they are set up again, and a doubled one is heard once.
		if( tick < m_outcome_tick ) {
			m_relayed.clear( );
			m_next_outcome = 0;

			while( m_next_outcome < list.size( ) && list[ m_next_outcome ].m_tick + outcome_late < tick )
				++m_next_outcome;

			reset_outcomes( m_next_outcome, tick );
		}

		// its death took its portals down in the run. ours doesn't die, and one
		// still up is in the way of the runner's next (Propulsion Crushers).
		const bool died = std::any_of( m_demo.m_deaths.begin( ), m_demo.m_deaths.end( ), [ & ]( std::int32_t death ) {
			return death > m_outcome_tick && death <= tick;
		} );

		for( const std::int32_t portal : { 1, 2 } ) {
			server_entity_t    ours{ };
			const std::int32_t index = died ? live_portal( m_slot, portal, server_tick ) : -1;

			if( index < 0 || !m_sources.m_run || !m_sources.m_entity( m_sources.m_context, index, ours ) ||
			    !ours.m_placed )
				continue;

			m_sources.m_run( m_sources.m_context, close_portal_command( index ).c_str( ) );
			console_detail( "[p2sr] %s: its portal %d goes with its death at run tick %d\n", m_name, portal, tick );
		}

		m_outcome_tick = tick;

		while( m_next_outcome < list.size( ) && settled( list[ m_next_outcome ] ) )
			++m_next_outcome;

		for( std::size_t index = m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_arm <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( settled( outcome ) )
				continue;

			arm( outcome );

			const std::int32_t due = due_tick( outcome );

			if( tick < due )
				continue;

			if( tick - due > outcome_late ) {
				outcome.m_missed = true;
				++m_outcomes_missed;
				console_detail( "[p2sr] %s: its %s of %s at run tick %d is passed over (run tick %d)\n", m_name,
				                outcome_kind_name( outcome.m_kind ), label( outcome ), outcome.m_tick, tick );
				continue;
			}

			deliver( outcome, server_tick );
		}
	}

	void Replay::heard( const char* target, const char* input, const char* parameter, std::int32_t server_tick ) {
		if( !ready( ) || m_start_tick < 0 )
			return;

		// the events of press group links, kept until a press's undoing.
		for( std::size_t index = 0; !m_exact && index < m_demo.m_links.size( ) && index < m_states.size( ); ++index ) {
			const link_t& link  = m_demo.m_links[ index ];
			link_state_t& state = m_states[ index ];

			if( state.m_free )
				continue;

			if( link.m_kind == link_kind_t::press && link.m_reach < 0.0f && !link.m_gates[ 0 ].m_name[ 0 ] &&
			    link.m_target[ 0 ] && equal_without_case( target, link.m_target ) ) {
				// the runner's part, or its undoing: the partner's own comes after the link.
				const bool undone = std::strstr( input, "Subtract" ) || std::strstr( input, "False" ) ||
				                    ( equal_without_case( input, "SetValue" ) && std::strcmp( parameter, "0" ) == 0 );
				state.m_since = undone ? -1 : state.m_since < 0 ? server_tick : state.m_since;
			}
		}

		std::int32_t slot{ }, entity{ };
		bool         down{ };

		if( !relay_heard( target, input, parameter, slot, entity, down ) || slot != m_slot )
			return;

		const std::int32_t heard_key = entity * 2 + ( down ? 1 : 0 );

		if( server_tick == m_heard_tick && heard_key == m_heard_key )
			return;

		m_heard_tick = server_tick;
		m_heard_key  = heard_key;

		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;
		const auto                        same = [ & ]( const partner_outcome_t& outcome ) {
            return outcome.m_entity == entity && outcome_down( outcome.m_kind ) == down;
		};

		// what was done for it, heard back: a button's output can come a few
		// ticks after its input.
		for( partner_outcome_t& outcome : list ) {
			if( same( outcome ) && outcome.m_delivered >= 0 && !outcome.m_echoed &&
			    server_tick - outcome.m_delivered <= 2 * outcome_late ) {
				outcome.m_echoed = true;
				return;
			}
		}

		const std::int32_t tick = run_tick( server_tick );

		for( std::size_t index = m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( !settled( outcome ) && same( outcome ) && tick <= outcome.m_tick + outcome_late ) {
				land( outcome, server_tick, "" );
				return;
			}
		}
	}

	// while the run holds an object, the game's own hold carries ours as the
	// run's carried it, and it is put back where the run's was once it was
	// left behind: at once after a teleport (Bridge Testing's ball),
	// else after held_grace ticks (a pickup that didn't take). it isn't moved
	// while held: moved each tick, the hold turns it with the player's view,
	// not as what it touches turns it, and Catapult Catch's cube came 55
	// degrees off the run's and its bounds reached the fizzler beside it;
	// left alone it stays within 9 units of the run's place, turned
	// as the run's. where the recording can't say where it was, across a
	// teleport (the player's or the object's step through a portal, or the
	// placement before) and past its last packet in hand, or when its path is
	// a guess (made during the run), it is put along the player's view at the
	// run's distance from the eye. from the pickup's turn to be done
	// (outcome_late) to the run's drop, or held_grace past it for a guess.
	void Replay::hold_objects( std::int32_t tick, const path_t& player ) {
		const bool jumped = m_jumped;
		m_jumped          = false;

		if( !m_sources.m_entity || !m_sources.m_move )
			return;

		for( partner_held_t& held : m_demo.m_held ) {
			// with a known path, up to the run's drop: from there the drop
			// plays its way (place_drops); a guessed one holds until ours drops.
			const std::int32_t last = held.m_to == ( std::numeric_limits< std::int32_t >::max )( )
			                              ? held.m_path.back( ).m_tick
			                          : held.m_guessed ? held.m_to + held_grace
			                                           : held.m_to;

			if( tick <= held.m_from + outcome_late || tick > last || held.m_ours == -1 )
				continue;

			// the run's last packet in hand up to the tick.
			const auto point = std::prev( std::upper_bound(
			    held.m_path.begin( ), held.m_path.end( ), tick,
			    []( std::int32_t wanted, const demos::demo_moment_t& one ) { return wanted < one.m_tick; } ) );
			path_t     then{ }, now{ }, object{ };

			if( point->m_tick > tick || !path_at( m_demo.m_moments, point->m_tick, then ) ||
			    !path_at( m_demo.m_moments, tick, now ) || !path_at( held.m_path, tick, object ) )
				continue;

			const bool known = !held.m_guessed && !jumped && !now.m_portal && !object.m_portal &&
			                   tick <= held.m_path.back( ).m_tick;
			now.m_position = player.m_position;

			const vector_t expected = known ? offset_by( object.m_position, aside_at( tick ).m_off )
			                                : held_in_front( then, point->m_position, now );

			if( held.m_ours == -2 ) {
				held.m_ours = match_entity( held.m_entity, expected, m_sources.m_entity, m_sources.m_context );

				if( held.m_ours < 0 )
					held.m_ours = match_entity( held.m_entity, point->m_position, m_sources.m_entity,
					                            m_sources.m_context );

				if( held.m_ours < 0 ) {
					console_detail( "[p2sr] %s: nothing of ours near what the run holds at run tick %d (its entity "
					                "%d), so none is kept in its hands\n",
					                m_name, tick, held.m_entity );
					continue;
				}
			}

			// never out of the runner's hands.
			if( !m_exact && holds( 1 - m_slot, held.m_ours ) )
				continue;

			server_entity_t ours{ };

			if( !m_sources.m_entity( m_sources.m_context, held.m_ours, ours ) || !carriable( ours.m_class ) ) {
				held.m_ours = -1;
				continue;
			}

			const float away = apart( ours.m_position, expected );

			if( away <= held_reach ) {
				held.m_off = 0;
				continue;
			}

			if( !jumped && ++held.m_off < held_grace )
				continue;

			held.m_off = 0;

			if( m_sources.m_move( m_sources.m_context, held.m_ours, &expected, known ? &object.m_angles : nullptr,
			                      known ? &object.m_velocity : &player.m_velocity ) )
				console_detail( "[p2sr] %s: what it holds (ours %d, the run's %d) was %.0f units from its hands at run "
				                "tick %d; it is put back there (%.1f %.1f %.1f)\n",
				                m_name, held.m_ours, held.m_entity, static_cast< double >( away ), tick,
				                static_cast< double >( expected.m_x ), static_cast< double >( expected.m_y ),
				                static_cast< double >( expected.m_z ) );
		}
	}
}
