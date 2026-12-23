#include "outcomes.h"

#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

// the console lines about an outcome's entity in our game: one has it tell the relay when it does it, one
// does it for the player, and one moves the player's own portal to the run's place.
namespace p2sr::recorded_partner {
	namespace {
		// our object is looked for this near where we saw it, in units: it
		// moves on before the console line runs.
		constexpr float object_reach{ 32.0f };

		// p2sr_o is the prop_portal of that index. the console splits a line at semicolons, so the walk is a
		// function calling itself; Portal 2's VScript has no EntIndexToHScript.
		std::string find_portal_script( std::int32_t index ) {
			return R"({::p2sr_f<-function(p,i){return(!p||p.entindex()==i)?p:p2sr_f(Entities.FindByClassname(p,"prop_portal"),i)}} )"
			       R"({::p2sr_o<-p2sr_f(Entities.FindByClassname(null,"prop_portal"),)" +
			       std::to_string( index ) + ")} ";
		}

		// a character that can stand in the console line: it ends neither the script's string, nor an output's
		// part, nor the line itself.
		bool harmless( char character ) noexcept {
			const auto code = static_cast< unsigned char >( character );
			return code >= ' ' && !std::strchr( "\"\\:,;{}", character );
		}

		// a name or class the console line can hold. a name comes from somebody's demo, so it may be anything.
		bool plain( std::string_view text ) noexcept {
			return !text.empty( ) && std::all_of( text.begin( ), text.end( ), &harmless );
		}

		// what snprintf wrote is the whole text.
		bool fits( int written, std::size_t size ) noexcept {
			return written > 0 && static_cast< std::size_t >( written ) < size;
		}

		// the VScript expression for our entity of an outcome.
		bool find_script( const partner_outcome_t& outcome, const char* class_name, const vector_t& at, char* text,
		                  std::size_t size ) {
			// the object or unnamed button of class nearest at.
			if( outcome_in_hand( outcome.m_kind ) || !outcome.m_name[ 0 ] ) {
				if( !class_name || !plain( class_name ) )
					return false;

				const int written =
				    std::snprintf( text, size, R"(Entities.FindByClassnameNearest("%s",Vector(%.2f,%.2f,%.2f),%.0f))",
				                   class_name, static_cast< double >( at.m_x ), static_cast< double >( at.m_y ),
				                   static_cast< double >( at.m_z ), static_cast< double >( object_reach ) );

				return fits( written, size );
			}

			// the button named as in the run nearest its place.
			if( !plain( outcome.m_name ) )
				return false;

			const vector_t& place = outcome.m_position;

			const int written = std::snprintf( text, size,
			                                   R"(Entities.FindByNameNearest("%s",Vector(%.2f,%.2f,%.2f),64))",
			                                   outcome.m_name, static_cast< double >( place.m_x ),
			                                   static_cast< double >( place.m_y ), static_cast< double >( place.m_z ) );

			return fits( written, size );
		}
	}

	const char* player_script( std::int32_t slot ) noexcept {
		return slot == 0 ? R"(Entities.FindByClassname(null,"player"))"
		                 : R"(Entities.FindByClassname(Entities.FindByClassname(null,"player"),"player"))";
	}

	// -- the relay --

	bool relay_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name, const vector_t& at,
	                    std::string& command ) {
		command.clear( );

		if( slot != 0 && slot != 1 )
			return false;

		if( outcome.m_kind == outcome_kind_t::portal || outcome.m_entity < 0 )
			return false;

		char find[ 256 ];

		if( !find_script( outcome, class_name, at, find, sizeof( find ) ) )
			return false;

		// make the relay if it isn't there, then have the entity's two outputs tell it.
		const bool  object = outcome_in_hand( outcome.m_kind );
		const char* down   = object ? "OnPhysGunPickup" : "OnPressed";
		const char* up     = object ? "OnPhysGunDrop" : "OnUnPressed";
		char        line[ 1024 ];
		const int   written = std::snprintf(
            line, sizeof( line ),
            R"(cmd1 script {if(!Entities.FindByName(null,"%s"))Entities.CreateByClassname("info_target").__KeyValueFromString("targetname","%s")} {::p2sr_o<-%s} )"
		      R"({if(p2sr_o)EntFireByHandle(p2sr_o,"AddOutput","%s %s:FireUser4:p2sr %d %d 1:0:-1",0,null,null)} )"
		      R"({if(p2sr_o)EntFireByHandle(p2sr_o,"AddOutput","%s %s:FireUser4:p2sr %d %d 0:0:-1",0,null,null)})",
            outcome_relay, outcome_relay, find, down, outcome_relay, slot, outcome.m_entity, up, outcome_relay, slot,
            outcome.m_entity );

		if( !fits( written, sizeof( line ) ) )
			return false;

		command = line;

		return true;
	}

	bool relay_heard( const char* target, const char* input, const char* parameter, std::int32_t& slot,
	                  std::int32_t& entity, bool& down ) noexcept {
		if( !target || !input || !parameter )
			return false;

		if( !equal_without_case( target, outcome_relay ) || !equal_without_case( input, "FireUser4" ) ||
		    std::strncmp( parameter, "p2sr ", 5 ) != 0 )
			return false;

		// "<slot> <the run's index> <1 or 0>" follows, and nothing after it.
		long        values[ 3 ]{ };
		const char* at = parameter + 5;

		for( long& value : values ) {
			char* end = nullptr;
			value     = std::strtol( at, &end, 10 );

			if( end == at )
				return false;

			at = end;
		}

		if( *at != '\0' || values[ 0 ] < 0 || values[ 0 ] > 1 )
			return false;

		if( values[ 1 ] < 0 || values[ 1 ] >= max_entity_index )
			return false;

		if( values[ 2 ] < 0 || values[ 2 ] > 1 )
			return false;

		slot   = static_cast< std::int32_t >( values[ 0 ] );
		entity = static_cast< std::int32_t >( values[ 1 ] );
		down   = values[ 2 ] == 1;

		return true;
	}

	// -- done for the player --

	bool deliver_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name,
	                      const vector_t& at, std::string& command ) {
		command.clear( );

		if( outcome.m_kind == outcome_kind_t::portal || ( slot != 0 && slot != 1 ) )
			return false;

		const char* player = player_script( slot );
		char        line[ 1024 ];
		int         written{ };

		// a drop needs no object: the player lets go of what it holds.
		if( outcome.m_kind == outcome_kind_t::drop )
			written = std::snprintf( line, sizeof( line ),
			                         R"(cmd1 script {EntFireByHandle(%s,"ForceDropPhysObjects","",0,null,null)})",
			                         player );
		else {
			char find[ 256 ];

			if( !find_script( outcome, class_name, at, find, sizeof( find ) ) )
				return false;

			const char* input = "Use";

			if( outcome.m_kind == outcome_kind_t::press )
				input = "PressIn";
			else if( outcome.m_kind == outcome_kind_t::release )
				input = "PressOut";

			written =
			    std::snprintf( line, sizeof( line ),
			                   R"(cmd1 script {::p2sr_o<-%s} {if(p2sr_o)EntFireByHandle(p2sr_o,"%s","",0,%s,%s)})",
			                   find, input, player, player );
		}

		if( !fits( written, sizeof( line ) ) )
			return false;

		command = line;

		return true;
	}

	// -- the run's portals --

	bool place_portal_command( const partner_outcome_t& outcome, portal_fallback_t fallback, const own_portal_t& ours,
	                           std::int32_t linked, std::string& command ) {
		command.clear( );

		if( outcome.m_kind != outcome_kind_t::portal || ( outcome.m_portal != 1 && outcome.m_portal != 2 ) )
			return false;

		const bool by_index = fallback == portal_fallback_t::linked;

		if( !by_index && fallback != portal_fallback_t::place )
			return false;

		if( by_index && linked < 0 )
			return false;

		// the prop_portal of that index, or the one at ours.
		const auto number = []( float value ) { return static_cast< double >( value ); };
		char       find[ 256 ]{ };

		if( by_index )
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

		if( !fits( written, sizeof( line ) ) )
			return false;

		command = line;

		return true;
	}

	std::string close_portal_command( std::int32_t index ) {
		return "cmd1 script " + find_portal_script( index ) +
		       R"({if(p2sr_o)EntFireByHandle(p2sr_o,"Fizzle","",0,null,null)})";
	}
}
