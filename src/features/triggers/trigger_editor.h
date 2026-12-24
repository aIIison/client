#pragma once

#include "events.h"
#include "game_state.h"
#include "triggers.h"
#include "world/world_draw.h"
#include "world/world_view.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the trigger editor's logic: a copy of one map's trigger set that the editor changes, each change one step undo takes
// back, saved to the user's own file only. Pure logic with no UI or engine, so the tests drive it; trigger_tools.h
// puts it on the screen and in the world.
namespace p2sr::triggers {
	// ---- zones ------------------------------------------------------------------

	// a zone dropped where the player stands: a little wider than the
	// player, from the feet up to above the head.
	inline constexpr vector_t dropped_zone_size{ 64.0f, 64.0f, 80.0f };

	// dragging a face never makes a zone thinner than this on any axis.
	inline constexpr float min_zone_size{ 1.0f };

	// what one turn of a zone rotates it by, in degrees.
	inline constexpr float rotate_step{ 15.0f };

	// the zone dropped for a player whose feet are at feet.
	zone_t zone_at( const vector_t& feet ) noexcept;

	// a zone's drag handles: the centre of each face, in the zone's own
	// turned axes (right is +x, front +y, top +z), and the centre, which
	// moves the whole zone across the floor.
	enum class handle_t : std::uint8_t {
		right,
		left,
		front,
		back,
		top,
		bottom,
		centre,
		count
	};

	// where a handle is in the world.
	vector_t handle_point( const zone_t& zone, handle_t handle ) noexcept;

	// the handle nearest the screen point x, y within radius pixels, as the
	// view projects them; handle_t::count when none is that close.
	handle_t pick_handle( const zone_t& zone, const view_matrix_t& view, float width, float height, float x, float y,
	                      float radius ) noexcept;

	// how far along the ray (unit direction) the zone's box is, for picking it with the mouse: where the ray enters
	// it, or where it leaves one the ray starts in, so a room-sized zone never hides what stands in it. negative when
	// the ray misses it.
	float zone_distance( const zone_t& zone, const vector_t& ray_origin, const vector_t& ray_direction ) noexcept;

	// drags a handle to the mouse ray: a face slides along its axis to the point of that axis nearest the ray while
	// the opposite face stays put (never thinner than min_zone_size); the centre moves in the horizontal plane through
	// it. false, changing nothing, when the ray runs along the axis or misses the plane.
	bool drag_handle( zone_t& zone, handle_t handle, const vector_t& ray_origin,
	                  const vector_t& ray_direction ) noexcept;

	// ---- the inputs that just fired -------------------------------------------------

	// one entity input as the editor lists it; fixed buffers, so logging
	// one never allocates.
	struct logged_input_t {
		char         m_target_name[ 64 ];
		char         m_class_name[ 64 ];
		char         m_input_name[ 48 ];
		char         m_parameter[ 48 ];
		std::int32_t m_tick;
	};

	// the newest distinct entity inputs: the same input firing again moves
	// to the front instead of pushing others out. game thread; never
	// allocates.
	class InputLog {
	public:
		static constexpr std::size_t capacity{ 32 };

		void add( const entity_input_event_t& event ) noexcept;

		void clear( ) noexcept {
			m_count = 0;
		}

		std::size_t count( ) const noexcept {
			return m_count;
		}

		// 0 is the newest; index must be below count( ).
		const logged_input_t& newest( std::size_t index ) const noexcept {
			return m_inputs[ index ];
		}

	private:
		logged_input_t m_inputs[ capacity ]{ };
		std::size_t    m_count{ };
	};

	// ---- the set being edited ---------------------------------------------------

	// where the edited set was read from.
	enum class set_origin_t : std::uint8_t {
		none,  // the map had no set: a new one
		base,  // the base set; saving makes it the user's own
		user,  // the user's own file
	};

	class Editor {
	public:
		// edits map's set: a copy of set, or a new set named after the map
		// when set is null. the first rule is selected, if any.
		void begin( const char* map, const trigger_set_t* set, set_origin_t origin );
		void end( );

		bool editing( ) const noexcept {
			return !m_map.empty( );
		}

		const std::string& map( ) const noexcept {
			return m_map;
		}

		const trigger_set_t& set( ) const noexcept {
			return m_set;
		}

		set_origin_t origin( ) const noexcept {
			return m_origin;
		}

		// changed since begin( ) or the last save( ).
		bool dirty( ) const noexcept {
			return m_dirty;
		}

		// the selected rule; -1 for none.
		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

		// -1 selects nothing; false for an index out of range (the selection stays).
		bool select( std::int32_t index ) noexcept;

		// the selected rule's zone, or null when it has none.
		const zone_t* selected_zone( ) const noexcept;

		// a split zone at a player whose feet are at feet, named "Split <n>"
		// with the first free n, added at the end and selected. false when
		// the set has Matcher::max_rules rules.
		bool add_zone( const vector_t& feet );

		// a split on the player's crouch fly, named "Crouch fly <n>" with the
		// first free n, added at the end and selected. false when the set is full.
		bool add_crouch_fly( );

		// an entity rule for a logged input, named after its target and
		// input, added at the end and selected. false when the set is full
		// or the input names no input or entity.
		bool add_input( const logged_input_t& input );

		// removes a rule; rules that waited for it no longer wait.
		bool remove( std::size_t index );

		// moves a rule by places (negative: up), keeping it selected. false
		// when it would leave the list.
		bool reorder( std::size_t index, std::int32_t by );

		// false for an empty name or one another rule has. rules that wait
		// for it follow the new name.
		bool rename( std::size_t index, const char* name );

		bool set_action( std::size_t index, action_t action );

		// shows an import in place of the edited set, its first rule selected, until save( ) keeps it or
		// drop_import( ) puts back what was edited. what is changed in it meanwhile is part of the import, not an undo
		// step of its own.
		void preview_import( const trigger_set_t& set );
		void drop_import( );

		bool previewing( ) const noexcept {
			return m_previewing;
		}

		// the set's name (its category); false for an empty one.
		bool set_name( const char* name );

		// zones only: false for a rule without one or a size not above zero.
		bool set_zone( std::size_t index, const zone_t& zone );
		bool rotate_zone( std::size_t index, float degrees );

		// writes the set to user_path( user_data, map ), making the user folder when needed; never anything under
		// triggers/base. false with the reason for a set validate refuses or a file that couldn't be written.
		// afterwards the origin is user, nothing is dirty, and one undo takes back an import that was previewed.
		bool save( const char* user_data, std::string& error );

		// ---- undo -----------------------------------------------------------------

		// how many changes undo can take back; the oldest go first.
		static constexpr std::size_t undo_depth{ 64 };

		bool can_undo( ) const noexcept {
			return !m_undo.empty( );
		}

		// what the next undo takes back ("Removed Split 2"); empty with nothing to undo.
		const std::string& undo_label( ) const noexcept;

		// puts the set, the selection and the unsaved state back as they were
		// before the last change. false with nothing to undo.
		bool undo( );

		// the next change starts an undo step of its own. Changes of one kind
		// to one rule in a row (the letters of a name, the moves of one drag)
		// are one step until then.
		void seal( ) noexcept {
			m_merge = merge_t::none;
		}

	private:
		// what the last change was, to fold a run of them into one undo step.
		enum class merge_t : std::uint8_t {
			none,
			rename,
			zone,
			turn,
		};

		struct undo_step_t {
			trigger_set_t m_set;
			std::int32_t  m_selected;
			bool          m_dirty;
			std::string   m_label;
		};

		// keeps the set as it is before a change, unless the change continues
		// the last one (same merge kind on the same rule).
		void remember( std::string label, merge_t merge = merge_t::none, std::size_t index = 0 );

		// adds a step; the oldest one goes when there are too many.
		void push_step( undo_step_t step );

		// the set, the selection and the unsaved state are the step's again.
		void restore( undo_step_t step );

		bool apply_zone( std::size_t index, const zone_t& zone, merge_t merge, const char* verb );

		void    append( rule_t rule );
		rule_t* zone_rule( std::size_t index ) noexcept;
		bool    name_taken( const std::string& name, std::size_t except ) const noexcept;

		// "<name> <n>" with the first n no rule has.
		std::string numbered_name( const std::string& name ) const;

		// name, or name with " 2", " 3", ... until no rule has it.
		std::string unique_name( const std::string& name ) const;

		std::string   m_map;
		trigger_set_t m_set;
		set_origin_t  m_origin{ set_origin_t::none };
		bool          m_dirty{ };
		std::int32_t  m_selected{ -1 };

		std::vector< undo_step_t > m_undo;  // oldest first
		merge_t                    m_merge{ merge_t::none };
		std::size_t                m_merge_index{ };

		// an import's preview, and what was edited before it.
		bool        m_previewing{ };
		undo_step_t m_before{ };
	};

	// ---- the world overlay ------------------------------------------------------

	// the overlay's theme colours (docs/style.md, World overlay): split zones
	// mint, portal zones orange, the selected one in the focus accent.
	inline constexpr std::uint32_t zone_colour{ overlay::mint };
	inline constexpr std::uint32_t portal_colour{ overlay::orange };
	inline constexpr std::uint32_t selected_colour{ overlay::accent };

	// a drag handle: a white disc ringed in the accent, radius in dp.
	inline constexpr float handle_radius{ 4.5f };

	// adds the set's zones with their names to draw, each keyed by its name so an edit fades and tweens only what
	// changed; the selected rule's in focus, with its drag handles when handles is set. stops quietly when draw is
	// full. never allocates.
	void draw_set( WorldDraw& draw, const trigger_set_t& set, std::int32_t selected, bool handles ) noexcept;
}
