#pragma once

#include "world/map_entities.h"
#include "triggers.h"
#include "world/world_draw.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the map's own triggers in the trigger view: for each entity rule,
// the entities that rule is tied to, drawn from their collision boxes. that
// is the rule's entity itself when it has a box (a door, a trigger), and the
// entities with a box whose outputs send the rule's input to it, followed
// back through entities without a box (a relay, a proxy) a few hops. with
// "every map trigger" on, every other trigger_* entity is drawn too, quieter.
// pure logic over map_entities_t, so the tests drive it; trigger_tools.h
// reads the entities once per level and draws.
namespace p2sr::triggers {
	// the overlay's colours (docs/style.md, World overlay): map triggers a
	// rule is tied to in the accent blue, every other trigger in the theme's
	// quiet text colour (Text 4) at a little over half strength, so a room's
	// many triggers stay behind the splits'.
	inline constexpr std::uint32_t map_trigger_colour{ overlay::accent };
	inline constexpr std::uint32_t other_trigger_colour{ 0x8C9BA1AB };

	// how many entities without a box a rule's input is followed back through.
	inline constexpr std::size_t max_hops{ 3 };

	// one entity to draw: its index in map_entities_t::m_entities and the
	// rule it is tied to; -1 for a trigger drawn only because every map
	// trigger is shown.
	struct map_pick_t {
		std::size_t  m_entity;
		std::int32_t m_rule;
	};

	// whether an entity name answers a name in a rule or an output: the
	// engine finds entities without case, and either side may end in '*'
	// for any rest of the name.
	bool target_matches( const char* pattern, const char* name ) noexcept;

	// the entities to draw for set: those its entity rules are tied to, in
	// rule order, each entity once; then, with every, each other trigger_*
	// entity with a box. picks is replaced.
	void pick_map_triggers( const trigger_set_t& set, const map_entities_t& entities, bool every,
	                        std::vector< map_pick_t >& picks );

	// whether rule names an entity the level doesn't hold: one that
	// removed itself, or a rule from another map. entities without an edict
	// (most relays) are never listed, so a name some output sends to counts
	// as there.
	bool missing_from_map( const rule_t& rule, const map_entities_t& entities ) noexcept;

	// adds the picked boxes to draw's triggers layer after the set's zones:
	// a rule's in the accent, labelled with the rule's name (in focus when
	// the rule is selected), the others quieter and without a label, so
	// they never crowd the splits' names. each is keyed by its entity, so a
	// redraw fades only what changed. stops quietly when draw is full.
	void draw_map_triggers( WorldDraw& draw, const trigger_set_t& set, const map_entities_t& entities,
	                        const std::vector< map_pick_t >& picks, std::int32_t selected ) noexcept;
}
