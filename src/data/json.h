#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr::json {
	enum class type_t : std::uint8_t {
		null,
		boolean,
		number,
		string,
		array,
		object,
	};

	// one parsed JSON value. objects keep their members in order, with keys
	// in m_keys parallel to m_items. documents are parsed off the per-frame
	// path (the leaderboard worker, a map load, a mod load), so this owns its
	// strings and children.
	struct value_t {
		type_t                     m_type{ type_t::null };
		bool                       m_boolean{ };
		bool                       m_integral{ };  // the number had no fraction or exponent and fits in m_integer
		std::int64_t               m_integer{ };
		double                     m_number{ };
		std::string                m_text;   // a string's UTF-8 text
		std::vector< value_t >     m_items;  // array elements or object member values
		std::vector< std::string > m_keys;   // object member names
	};

	// the deepest nesting parse accepts.
	inline constexpr std::size_t max_depth{ 64 };

	// parse a whole document (RFC 8259): one value, surrounded only by
	// whitespace. escapes, \u surrogate pairs included, become UTF-8. false
	// on any syntax error or nesting deeper than max_depth; error then says
	// where, when given.
	bool parse( const char* text, std::size_t size, value_t& out, std::string* error = nullptr );

	// an object's member, or null when value isn't an object or has no such
	// key. the first member wins when a key repeats.
	const value_t* member( const value_t& value, const char* key ) noexcept;

	// typed reads of an object member with a fallback for missing, null or
	// mistyped members. integer accepts a number or a string of digits (the
	// leaderboard sends Steam ids and map ids as strings).
	std::int64_t integer( const value_t& object, const char* key, std::int64_t fallback = 0 ) noexcept;
	double       number( const value_t& object, const char* key, double fallback = 0.0 ) noexcept;
	bool         boolean( const value_t& object, const char* key, bool fallback = false ) noexcept;

	// a member as text: strings as they are, numbers in decimal; empty for
	// anything else.
	std::string text( const value_t& object, const char* key );

	// text as a JSON string, quotes included, for the small files the client
	// writes itself: '"' and '\' escaped, control characters dropped.
	std::string quoted( const std::string& text );
}
