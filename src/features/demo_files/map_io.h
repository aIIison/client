#pragma once

#include "game_state.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// a map's entities and their outputs as its BSP file has them, for when no
// server runs the map (boards demo_rules.h, map_presses.h). call read_map_io( )
// with the path map_file( ) gives. docs/re/demo_entity_rules.md has the
// format. on a loader thread, never per frame; the reading allocates.
namespace p2sr::demos {
	// -- what a map has --

	// one output: when it fires, input (with parameter) reaches every entity
	// named target, delay seconds later; times is how often it fires, -1
	// for always.
	struct map_io_output_t {
		std::string  m_output;  // e.g. "OnStartTouch"
		std::string  m_target;
		std::string  m_input;
		std::string  m_parameter;
		float        m_delay{ };
		std::int32_t m_times{ -1 };
	};

	struct map_io_entity_t {
		std::string m_class_name;
		std::string m_target_name;
		std::string m_filter;  // filtername: a trigger only some touch

		// where it is; a brush entity ("model" "*N") has a box in the world too.
		vector_t m_origin{ };
		bool     m_box{ };
		vector_t m_mins{ };
		vector_t m_maxs{ };

		std::int32_t m_spawnflags{ };
		bool         m_start_disabled{ };

		// every other key as the map has it (a button's "Delay", a door's
		// "speed"), for readers that need more than the fields above.
		std::vector< std::pair< std::string, std::string > > m_values;

		// its outputs: this many of the map's m_outputs, from m_first_output.
		std::size_t m_first_output{ };
		std::size_t m_output_count{ };
	};

	struct map_io_t {
		std::vector< map_io_entity_t > m_entities;
		std::vector< map_io_output_t > m_outputs;
	};

	// a brush model's box, around its entity's origin and not yet turned by
	// its angles.
	struct map_model_t {
		vector_t m_mins;
		vector_t m_maxs;
	};

	// -- reading --

	// where the game keeps map (sp_a1_intro3): the first of the game's
	// folders that has <folder>/maps/<map>.bsp under game_root (the folder
	// holding bin); "" when none has it.
	std::string map_file( const std::string& game_root, const char* map );

	// a map's BSP file (UTF-8 path): only its entity and model lumps are
	// read. false for a file that isn't a Portal 2 map.
	bool read_map_io( const std::string& path, map_io_t& map );

	// the same from an entity lump's text, with models' boxes for brush
	// entities; false for text that isn't one.
	bool parse_map_io( const char* text, std::size_t size, const std::vector< map_model_t >& models, map_io_t& map );

	// -- looking things up --

	// entity's value of key (any case); null when it has none.
	const std::string* map_value( const map_io_entity_t& entity, const char* key ) noexcept;

	// a map class a player presses: a pedestal or a floor button.
	bool button_class( const std::string& class_name ) noexcept;

	// the turn of an entity's angles (pitch, yaw, roll), the public SDK's
	// AngleMatrix: world = m_rows * local.
	struct turn_t {
		float m_rows[ 3 ][ 3 ];
	};

	turn_t turn_of( const vector_t& angles ) noexcept;
}
