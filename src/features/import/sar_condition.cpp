#include "sar_condition.h"

#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <initializer_list>
#include <string_view>

namespace p2sr::sar_import {
	namespace {
		using node_t = condition_node_t;
		using kind_t = condition_node_t::kind_t;

		bool one_of( const std::string& word, std::initializer_list< const char* > list ) {
			return std::find( list.begin( ), list.end( ), word ) != list.end( );
		}

		void finish_word( std::vector< std::string >& tokens, std::string& word ) {
			if( !word.empty( ) )
				tokens.push_back( word );

			word.clear( );
		}

		// the condition's words: ( ) ! & | = each alone, the rest runs of
		// other characters.
		std::vector< std::string > lex( const std::string& text ) {
			std::vector< std::string > tokens;
			std::string                word;

			for( const char value : text ) {
				if( std::string_view{ " \t\r\n\v" }.find( value ) != std::string_view::npos )
					finish_word( tokens, word );
				else if( std::strchr( "()!&|=", value ) ) {
					finish_word( tokens, word );
					tokens.emplace_back( 1, value );
				}
				else
					word += value;
			}

			finish_word( tokens, word );

			return tokens;
		}

		bool operator_token( const std::string& token ) noexcept {
			return token.size( ) == 1 && std::strchr( "()!&|=", token[ 0 ] );
		}

		bool place_word( const std::string& word ) {
			return one_of( word, { "orange", "coop", "cm", "same_map", "workshop", "menu" } );
		}

		// a test's name in one spelling: var:x is ?x, cvar:x is #x.
		bool test_name( const std::string& word, std::string& name ) {
			if( one_of( word, { "map", "prev_map", "game", "steamid" } ) ) {
				name = word;
				return true;
			}

			if( starts_with( word, "var:" ) && word.size( ) > 4 ) {
				name = "?" + word.substr( 4 );
				return true;
			}

			if( starts_with( word, "cvar:" ) && word.size( ) > 5 ) {
				name = "#" + word.substr( 5 );
				return true;
			}

			name = word;
			return word.size( ) > 1 && std::string_view{ "?#%" }.find( word[ 0 ] ) != std::string_view::npos;
		}

		class Parser {
		public:
			explicit Parser( std::vector< std::string > tokens ) : m_tokens( std::move( tokens ) ) {
			}

			bool parse( node_t& out ) {
				return any( out, 0 ) && m_at == m_tokens.size( );
			}

		private:
			static constexpr std::size_t max_depth{ 32 };

			bool next_is( const char* token ) const {
				return m_at < m_tokens.size( ) && m_tokens[ m_at ] == token;
			}

			// one level of the grammar: parts read by next with token between them.
			using part_fn_t = bool ( Parser::* )( node_t& out, std::size_t depth );

			bool chain( node_t& out, std::size_t depth, const char* token, kind_t kind, part_fn_t next ) {
				node_t first;

				if( !( this->*next )( first, depth ) )
					return false;

				// a lone part needs no node around it.
				if( !next_is( token ) ) {
					out = std::move( first );
					return true;
				}

				out        = { };
				out.m_kind = kind;
				out.m_children.push_back( std::move( first ) );

				while( next_is( token ) ) {
					++m_at;
					node_t other;

					if( !( this->*next )( other, depth ) )
						return false;

					out.m_children.push_back( std::move( other ) );
				}

				return true;
			}

			bool any( node_t& out, std::size_t depth ) {
				return chain( out, depth, "|", kind_t::any, &Parser::all );
			}

			bool all( node_t& out, std::size_t depth ) {
				return chain( out, depth, "&", kind_t::all, &Parser::unary );
			}

			bool unary( node_t& out, std::size_t depth ) {
				if( depth > max_depth || m_at >= m_tokens.size( ) )
					return false;

				// not, brackets, a test or a place word.
				if( next_is( "!" ) ) {
					++m_at;
					node_t inner;

					if( !unary( inner, depth + 1 ) )
						return false;

					out        = { };
					out.m_kind = kind_t::no;
					out.m_children.push_back( std::move( inner ) );

					return true;
				}

				if( next_is( "(" ) ) {
					++m_at;

					if( !any( out, depth + 1 ) || !next_is( ")" ) )
						return false;

					++m_at;
					return true;
				}

				const std::string& word = m_tokens[ m_at ];
				if( operator_token( word ) )
					return false;

				++m_at;

				out = { };

				// name=value is a test.
				if( next_is( "=" ) ) {
					++m_at;

					if( m_at >= m_tokens.size( ) || operator_token( m_tokens[ m_at ] ) ||
					    !test_name( word, out.m_name ) )
						return false;

					out.m_kind  = kind_t::test;
					out.m_value = m_tokens[ m_at++ ];

					return true;
				}

				// alone, only a place word means something.
				if( !place_word( word ) )
					return false;

				out.m_kind = kind_t::word;
				out.m_name = word;

				return true;
			}

			std::vector< std::string > m_tokens;
			std::size_t                m_at{ };
		};

		std::string lookup( const std::map< std::string, std::string >* values, const std::string& name ) {
			if( !values )
				return { };

			const auto found = values->find( name );
			return found == values->end( ) ? std::string{ } : found->second;
		}

		// cvars compare as numbers when both are ("1" and "1.0"), as the
		// engine keeps them; anything else as text.
		bool same_value( const std::string& left, const std::string& right ) {
			double first{ }, second{ };
			if( parse_decimal( left, first ) && parse_decimal( right, second ) )
				return first == second;

			return left == right;
		}

		// ---- scope ------------------------------------------------------------

		// one literal of a condition in disjunctive form.
		struct literal_t {
			const node_t* m_node;
			bool          m_negated;
		};

		using term_t  = std::vector< literal_t >;
		using terms_t = std::vector< term_t >;

		constexpr std::size_t max_terms{ 64 };

		// a literal that holds or not whatever the map: the game, svars other
		// than category, cvars, text, menu (a load is never at the menu).
		bool constant( const node_t& node, const condition_world_t& world, bool& holds ) {
			if( node.m_kind == kind_t::word ) {
				if( node.m_name != "menu" )
					return false;

				holds = false;
				return true;
			}

			if( one_of( node.m_name, { "map", "prev_map", "steamid", "?category" } ) )
				return false;

			condition_world_t at_load = world;
			at_load.m_menu            = false;
			holds                     = condition_holds( node, at_load );

			return true;
		}

		// every term of left with every term of right.
		terms_t product_of( const terms_t& left_terms, const terms_t& right_terms ) {
			terms_t joined;

			for( const term_t& left : left_terms ) {
				for( const term_t& right : right_terms ) {
					term_t both = left;
					both.insert( both.end( ), right.begin( ), right.end( ) );
					joined.push_back( std::move( both ) );
				}
			}

			return joined;
		}

		bool dnf( const node_t& node, bool negated, const condition_world_t& world, terms_t& out ) {
			out.clear( );

			// one literal: constant ones drop out here.
			switch( node.m_kind ) {
			case kind_t::word:
			case kind_t::test: {
				bool holds{ };
				if( constant( node, world, holds ) ) {
					if( holds != negated )
						out.emplace_back( );

					return true;
				}

				out.push_back( { { &node, negated } } );
				return true;
			}

			case kind_t::no:
				return !node.m_children.empty( ) && dnf( node.m_children[ 0 ], !negated, world, out );

			case kind_t::all:
			case kind_t::any: {
				// a product for all (any negated), a union for any (all negated).
				const bool product = ( node.m_kind == kind_t::all ) != negated;
				if( product )
					out.emplace_back( );

				for( const node_t& child : node.m_children ) {
					terms_t terms;

					if( !dnf( child, negated, world, terms ) )
						return false;

					if( product )
						out = product_of( out, terms );
					else
						out.insert( out.end( ), terms.begin( ), terms.end( ) );

					if( out.size( ) > max_terms )
						return false;
				}

				return true;
			}
			}

			return false;
		}

		// a place in groups, each the bits it allows: all of a group's bits
		// is no constraint.
		constexpr settings::condition_t mode_bits{ settings::only_in::challenge_mode | settings::only_in::fullgame };
		constexpr settings::condition_t groups[]{ settings::only_in::players, settings::only_in::colours, mode_bits };

		struct place_t {
			settings::condition_t m_allowed{ settings::only_in::players | settings::only_in::colours | mode_bits };
			std::string           m_map;
			std::string           m_category;
			bool                  m_has_map{ };
		};

		bool literal_bits( const literal_t& literal, settings::condition_t& bits ) noexcept {
			const std::string& name = literal.m_node->m_name;

			if( literal.m_node->m_kind != kind_t::word )
				return false;

			if( name == "cm" )
				bits = literal.m_negated ? settings::only_in::fullgame : settings::only_in::challenge_mode;
			else if( name == "coop" )
				bits = literal.m_negated ? settings::only_in::single_player : settings::only_in::coop;
			else if( name == "orange" )
				bits = literal.m_negated ? settings::only_in::blue : settings::only_in::orange;
			else
				return false;

			return true;
		}

		// a term as a place; false when it can't be one, possible false when
		// it never holds (cm and not cm).
		bool term_place( const term_t& term, place_t& place, bool& possible ) {
			possible = true;

			for( const literal_t& literal : term ) {
				const node_t&         node = *literal.m_node;
				settings::condition_t bits{ };

				if( node.m_kind == kind_t::test && node.m_name == "map" && !literal.m_negated ) {
					if( place.m_has_map && place.m_map != node.m_value )
						possible = false;

					place.m_map     = node.m_value;
					place.m_has_map = true;
					continue;
				}

				if( node.m_kind == kind_t::test && node.m_name == "?category" && !literal.m_negated ) {
					if( !category_where( node.m_value, bits ) )
						return false;

					if( !place.m_category.empty( ) && place.m_category != node.m_value )
						possible = false;

					place.m_category = node.m_value;
				}
				else if( !literal_bits( literal, bits ) ) {
					return false;
				}

				// every group the bits name narrows to them.
				for( const settings::condition_t group : groups ) {
					if( bits & group )
						place.m_allowed &= ~group | ( bits & group );
				}
			}

			for( const settings::condition_t group : groups ) {
				if( !( place.m_allowed & group ) )
					possible = false;
			}

			return true;
		}

		settings::condition_t place_condition( settings::condition_t allowed ) noexcept {
			settings::condition_t out{ };

			for( const settings::condition_t group : groups ) {
				if( ( allowed & group ) != group )
					out |= allowed & group;
			}

			return out;
		}

		// every term names a map, in the same place: those maps there.
		bool map_scope( const std::vector< place_t >& places, scope_t& scope ) {
			for( const place_t& place : places ) {
				if( place.m_allowed != places[ 0 ].m_allowed || place.m_category != places[ 0 ].m_category )
					return false;

				if( std::find( scope.m_maps.begin( ), scope.m_maps.end( ), place.m_map ) == scope.m_maps.end( ) )
					scope.m_maps.push_back( place.m_map );
			}

			scope.m_where    = place_condition( places[ 0 ].m_allowed );
			scope.m_category = places[ 0 ].m_category;

			return true;
		}

		// places with no map: alike but in one group, which then allows
		// what any of them does (sp_cm or coop_cm: challenge mode).
		bool mapless_scope( const std::vector< place_t >& places, scope_t& scope ) {
			settings::condition_t allowed = places[ 0 ].m_allowed;
			bool                  same    = true;

			for( const place_t& place : places ) {
				std::size_t differing = 0;

				for( const settings::condition_t group : groups )
					differing += ( place.m_allowed & group ) != ( places[ 0 ].m_allowed & group ) ? 1 : 0;

				if( differing > 1 )
					return false;

				allowed |= place.m_allowed;
				same = same && place.m_category == places[ 0 ].m_category;
			}

			// two groups differing between terms would be a wider union than the
			// terms; check the union per group stays within one group's change.
			std::size_t widened = 0;

			for( const settings::condition_t group : groups )
				widened += ( allowed & group ) != ( places[ 0 ].m_allowed & group ) ? 1 : 0;

			if( widened > 1 )
				return false;

			scope.m_where    = place_condition( allowed );
			scope.m_category = same ? places[ 0 ].m_category : std::string{ };

			return true;
		}
	}

	bool parse_condition( const std::string& text, condition_node_t& out ) {
		Parser parser{ lex( text ) };
		return parser.parse( out );
	}

	std::string condition_value( const std::string& value, const condition_world_t& world ) {
		if( value.size( ) > 1 && value[ 0 ] == '?' )
			return lookup( world.m_svars, value.substr( 1 ) );

		if( value.size( ) > 1 && value[ 0 ] == '#' )
			return lookup( world.m_cvars, value.substr( 1 ) );

		return value;
	}

	bool condition_holds( const condition_node_t& condition, const condition_world_t& world ) {
		switch( condition.m_kind ) {
		case kind_t::word:
			return condition.m_name == "menu" && world.m_menu;

		case kind_t::test: {
			// games and svars compare as text, cvars as numbers. the client doesn't know
			// SAR's map, prev_map and steamid here, so those never hold.
			const std::string  value = condition_value( condition.m_value, world );
			const std::string& name  = condition.m_name;
			if( name == "game" )
				return equal_without_case( value.c_str( ), "portal2" );

			if( name == "map" || name == "prev_map" || name == "steamid" )
				return false;

			if( name[ 0 ] == '?' )
				return lookup( world.m_svars, name.substr( 1 ) ) == value;

			if( name[ 0 ] == '#' )
				return same_value( lookup( world.m_cvars, name.substr( 1 ) ), value );

			return name.substr( 1 ) == value;
		}

		case kind_t::no:
			return !condition.m_children.empty( ) && !condition_holds( condition.m_children[ 0 ], world );

		case kind_t::all:
			for( const condition_node_t& child : condition.m_children ) {
				if( !condition_holds( child, world ) )
					return false;
			}

			return true;

		case kind_t::any:
			for( const condition_node_t& child : condition.m_children ) {
				if( condition_holds( child, world ) )
					return true;
			}

			return false;
		}

		return false;
	}

	bool category_where( const std::string& category, settings::condition_t& where ) noexcept {
		namespace only_in = settings::only_in;

		if( category == "sp_cm" )
			where = only_in::challenge_mode | only_in::single_player;
		else if( category == "coop_cm" )
			where = only_in::challenge_mode | only_in::coop;
		else if( category == "fullgame" || category == "anypc" )
			where = only_in::fullgame | only_in::single_player;
		else if( category == "amc" || category == "ac" || category == "solocoop" )
			where = only_in::fullgame | only_in::coop;
		else
			return false;

		return true;
	}

	bool names_place( const condition_node_t& condition ) noexcept {
		if( condition.m_kind == kind_t::word )
			return condition.m_name != "menu";

		if( condition.m_kind == kind_t::test )
			return one_of( condition.m_name, { "map", "prev_map", "?category" } );

		return std::any_of( condition.m_children.begin( ), condition.m_children.end( ), names_place );
	}

	bool condition_scope( const condition_node_t& condition, const condition_world_t& world, scope_t& scope ) {
		scope = { };
		terms_t terms;

		// every way the condition can hold, as literals that all have to.
		if( !dnf( condition, false, world, terms ) )
			return false;

		// each way as a place; the ones that never hold are dropped.
		std::vector< place_t > places;

		for( const term_t& term : terms ) {
			place_t place;
			bool    possible{ };
			if( !term_place( term, place, possible ) )
				return false;

			if( possible )
				places.push_back( std::move( place ) );
		}

		if( places.empty( ) )
			return false;

		// all of them name a map, or none does.
		const bool maps = places[ 0 ].m_has_map;

		for( const place_t& place : places ) {
			if( place.m_has_map != maps )
				return false;
		}

		return maps ? map_scope( places, scope ) : mapless_scope( places, scope );
	}
}
