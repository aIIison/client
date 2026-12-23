#include "triggers.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// what triggers are: the names of their kinds and actions, zones, and which sets are valid.
namespace p2sr::triggers {
	namespace {
		constexpr const char* kind_names[]{ "load", "entity", "zone", "portal", "flags", "end", "crouch_fly", "jump" };
		constexpr const char* sar_kind_names[]{ "load", "entity", "zone", "portal", "flags", "end", "fly", "jump" };
		constexpr const char* action_names[]{ "inherit", "start", "force_start", "split", "stop", "pause", "resume" };

		static_assert( sizeof( kind_names ) / sizeof( kind_names[ 0 ] ) ==
		                   static_cast< std::size_t >( rule_kind_t::count ),
		               "a name per kind" );
		static_assert( sizeof( sar_kind_names ) / sizeof( sar_kind_names[ 0 ] ) ==
		                   static_cast< std::size_t >( rule_kind_t::count ),
		               "a SAR name per kind" );
		static_assert( sizeof( action_names ) / sizeof( action_names[ 0 ] ) ==
		                   static_cast< std::size_t >( action_t::count ),
		               "a name per action" );

		constexpr double degrees_to_radians = 3.14159265358979323846 / 180.0;

		// what is wrong with one rule of the set, without saying which; empty when nothing is.
		std::string rule_problem( const trigger_set_t& set, const rule_t& rule ) {
			if( rule.m_kind >= rule_kind_t::count || rule.m_action >= action_t::count )
				return "unknown kind or action";

			if( rule.m_player < -1 || rule.m_player > 1 )
				return "player must be 0 or 1";

			// an entity rule has to say which entity and which input.
			const bool names_entity = !rule.m_target_name.empty( ) || !rule.m_class_name.empty( );
			if( rule.m_kind == rule_kind_t::entity && ( rule.m_input_name.empty( ) || !names_entity ) )
				return "an entity rule needs an input name and a target or class name";

			if( has_zone( rule.m_kind ) && !has_size( rule.m_zone ) )
				return "the zone needs a size above zero on every axis";

			if( rule.m_portal < -1 || rule.m_portal > 1 )
				return "portal is 0 or 1, and only for portal rules";

			if( rule.m_portal != -1 && rule.m_kind != rule_kind_t::portal )
				return "portal is 0 or 1, and only for portal rules";

			if( rule.m_cycle_every < 0 || ( rule.m_cycle_every == 0 && rule.m_cycle_start != 0 ) )
				return "a cycle needs a positive length";

			if( rule.m_after.empty( ) )
				return { };

			// the rule it waits for has to be another one of the set.
			for( const rule_t& other : set.m_rules ) {
				if( other.m_name == rule.m_after && &other != &rule )
					return { };
			}

			return "it waits for a rule that doesn't exist: " + rule.m_after;
		}
	}

	action_t action_of( const trigger_set_t& set, const rule_t& rule ) noexcept {
		return rule.m_action == action_t::inherit ? set.m_default_action : rule.m_action;
	}

	bool has_zone( rule_kind_t kind ) noexcept {
		return kind == rule_kind_t::zone || kind == rule_kind_t::portal || kind == rule_kind_t::jump;
	}

	// a size that isn't a number is above nothing either.
	bool has_size( const zone_t& zone ) noexcept {
		return zone.m_size.m_x > 0.0f && zone.m_size.m_y > 0.0f && zone.m_size.m_z > 0.0f;
	}

	const char* kind_name( rule_kind_t kind ) noexcept {
		return kind < rule_kind_t::count ? kind_names[ static_cast< std::size_t >( kind ) ] : nullptr;
	}

	const char* sar_kind_name( rule_kind_t kind ) noexcept {
		return kind < rule_kind_t::count ? sar_kind_names[ static_cast< std::size_t >( kind ) ] : nullptr;
	}

	const char* action_name( action_t action ) noexcept {
		return action < action_t::count ? action_names[ static_cast< std::size_t >( action ) ] : nullptr;
	}

	bool parse_kind( const char* name, rule_kind_t& kind, bool sar ) noexcept {
		if( !name )
			return false;

		const char* const* names = sar ? sar_kind_names : kind_names;

		for( std::size_t index = 0; index < static_cast< std::size_t >( rule_kind_t::count ); ++index ) {
			if( std::strcmp( names[ index ], name ) == 0 ) {
				kind = static_cast< rule_kind_t >( index );
				return true;
			}
		}

		return false;
	}

	bool parse_action( const char* name, action_t& action ) noexcept {
		if( !name )
			return false;

		for( std::size_t index = 0; index < static_cast< std::size_t >( action_t::count ); ++index ) {
			if( std::strcmp( action_names[ index ], name ) == 0 ) {
				action = static_cast< action_t >( index );
				return true;
			}
		}

		return false;
	}

	bool in_zone( const zone_t& zone, const vector_t& point ) noexcept {
		// into the box's frame: move to its center, then turn by -angle.
		const double x     = static_cast< double >( point.m_x ) - zone.m_center.m_x;
		const double y     = static_cast< double >( point.m_y ) - zone.m_center.m_y;
		const double z     = static_cast< double >( point.m_z ) - zone.m_center.m_z;
		const double angle = -static_cast< double >( zone.m_angle ) * degrees_to_radians;

		const double local_x = x * std::cos( angle ) - y * std::sin( angle );
		const double local_y = x * std::sin( angle ) + y * std::cos( angle );

		// inside on all three axes?
		const vector_t& size = zone.m_size;
		return std::fabs( local_x ) < size.m_x / 2.0 && std::fabs( local_y ) < size.m_y / 2.0 &&
		       std::fabs( z ) < size.m_z / 2.0;
	}

	bool name_matches( const std::string& pattern, const char* name ) noexcept {
		if( !name )
			name = "";

		if( !pattern.empty( ) && pattern.back( ) == '*' )
			return std::strncmp( name, pattern.c_str( ), pattern.size( ) - 1 ) == 0;

		return pattern == name;
	}

	bool validate( const trigger_set_t& set, std::string& error ) {
		// the set itself: its version, name, maps and default action.
		if( set.m_version < 1 || set.m_version > format_version ) {
			error = "unsupported version " + std::to_string( set.m_version );
			return false;
		}

		if( set.m_name.empty( ) ) {
			error = "the set has no name";
			return false;
		}

		if( set.m_maps.empty( ) ) {
			error = "the set names no map";
			return false;
		}

		if( set.m_default_action == action_t::inherit || set.m_default_action >= action_t::count ) {
			error = "the set's default action must be a real action";
			return false;
		}

		if( set.m_rules.empty( ) ) {
			error = "the set has no rules";
			return false;
		}

		// then each rule.
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const rule_t&     rule   = set.m_rules[ index ];
			const std::string number = "rule " + std::to_string( index + 1 );
			if( rule.m_name.empty( ) ) {
				error = number + " has no name";
				return false;
			}

			// other rules wait for it by its name, so there is one of each.
			const std::string where = number + " (" + rule.m_name + "): ";

			for( std::size_t other = 0; other < index; ++other ) {
				if( set.m_rules[ other ].m_name == rule.m_name ) {
					error = where + "the name is used twice";
					return false;
				}
			}

			const std::string problem = rule_problem( set, rule );
			if( !problem.empty( ) ) {
				error = where + problem;
				return false;
			}
		}

		return true;
	}
}
