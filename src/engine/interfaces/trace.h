#pragma once

#include "engine_signatures.h"
#include "interface.h"
#include "math_types.h"

#include <cstddef>
#include <cstdint>

// the engine's traces, as the public Alien Swarm SDK lays them out (cmodel.h,
// gametrace.h, trace.h, engine/IEngineTrace.h), checked against Portal 2
// (docs/re/traces.md).
namespace p2sr::sdk {

	// what a ray, or a box moved along it, starts at and covers.
	struct alignas( 16 ) Ray_t {
		vector_t     m_Start;  // the box's centre
		float        m_unknown_0c;
		vector_t     m_Delta;
		float        m_unknown_1c;
		vector_t     m_StartOffset;  // from the box's centre back to the place it was asked for
		float        m_unknown_2c;
		vector_t     m_Extents;  // half the box
		float        m_unknown_3c;
		const void*  m_pWorldAxisTransform;
		bool         m_IsRay;    // the box has no size
		bool         m_IsSwept;  // it moves
		std::uint8_t m_unknown_46[ 0x0a ];
	};

	static_assert( offsetof( Ray_t, m_Delta ) == 0x10, "Ray_t ABI changed" );
	static_assert( offsetof( Ray_t, m_StartOffset ) == 0x20, "Ray_t ABI changed" );
	static_assert( offsetof( Ray_t, m_Extents ) == 0x30, "Ray_t ABI changed" );
	static_assert( offsetof( Ray_t, m_pWorldAxisTransform ) == 0x40, "Ray_t ABI changed" );
	static_assert( offsetof( Ray_t, m_IsSwept ) == 0x45, "Ray_t ABI changed" );
	static_assert( sizeof( Ray_t ) == 0x50, "Ray_t ABI changed" );

	// what every entity and static prop is to a trace.
	class IHandleEntity final : public Interface {
	public:
		const std::uint32_t& GetRefEHandle( ) {
			return *call_virtual< const std::uint32_t* >( this, game::portal2_engine_signatures( ).handle_entity_get_ref_ehandle_slot );
		}
	};

	struct trace_t {
		vector_t       startpos;
		vector_t       endpos;
		std::uint8_t   m_plane[ 0x14 ];
		float          fraction;
		std::int32_t   contents;
		std::uint16_t  dispFlags;
		bool           allsolid;
		bool           startsolid;
		float          fractionleftsolid;
		std::uint8_t   m_surface[ 8 ];
		std::int32_t   hitgroup;
		std::int16_t   physicsbone;
		std::uint16_t  worldSurfaceIndex;
		IHandleEntity* m_pEnt;  // the world for a static prop; null when nothing was hit
		std::int32_t   hitbox;

		bool DidHit( ) const noexcept {
			return fraction < 1.0f || allsolid || startsolid;
		}
	};

	static_assert( offsetof( trace_t, fraction ) == 0x2c, "trace_t ABI changed" );
	static_assert( offsetof( trace_t, allsolid ) == 0x36, "trace_t ABI changed" );
	static_assert( offsetof( trace_t, fractionleftsolid ) == 0x38, "trace_t ABI changed" );
	static_assert( offsetof( trace_t, m_pEnt ) == 0x4c, "trace_t ABI changed" );
	static_assert( sizeof( trace_t ) == 0x54, "trace_t ABI changed" );

	enum class TraceType_t : std::int32_t {
		TRACE_EVERYTHING    = 0,
		TRACE_ENTITIES_ONLY = 2,  // neither the world nor static props
	};

	// asked by the engine for each entity in the way. it has no virtual
	// destructor, so both compilers give it the same two slots.
	class ITraceFilter {
	public:
		virtual bool        ShouldHitEntity( IHandleEntity* entity, int contents_mask ) = 0;
		virtual TraceType_t GetTraceType( ) const                                       = 0;

	protected:
		~ITraceFilter( ) = default;
	};

	// what stops a player (bspflags.h).
	inline constexpr std::uint32_t mask_player_solid{ 0x0201400b };

	// the server's traces.
	class IEngineTrace final : public Interface {
	public:
		static constexpr const char* version{ "EngineTraceServer004" };

		void TraceRay( const Ray_t& ray, std::uint32_t mask, ITraceFilter* filter, trace_t& trace ) {
			call_virtual< void, const Ray_t&, std::uint32_t, ITraceFilter*, trace_t& >( this, game::portal2_engine_signatures( ).engine_trace_trace_ray_slot, ray, mask,
			                                                                            filter, trace );
		}
	};

}
