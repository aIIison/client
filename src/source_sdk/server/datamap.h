#pragma once

#include "server/variant.h"

#include <cstddef>
#include <cstdint>

// the server's data maps, which name every field an entity saves, and the outputs found through them: the
// public SDK's datamap.h and entityoutput.h (docs/re/map_triggers.md).
namespace p2sr::sdk {

	struct datamap_t;

	// what typedescription_t's input function is a member of. each compiler gives a pointer to a member its own
	// size, which moves the fields after it.
	class input_target_t {};
	using inputfunc_t = void ( input_target_t::* )( );

	struct typedescription_t {
		fieldtype_t        fieldType;
		const char*        fieldName;
		std::int32_t       fieldOffset;
		std::uint16_t      fieldSize;
		std::int16_t       flags;
		const char*        externalName;
		const void*        pSaveRestoreOps;
		inputfunc_t        inputFunc;
		const datamap_t*   td;  // an embedded field's own map
		std::int32_t       fieldSizeInBytes;
		typedescription_t* override_field;
		std::int32_t       override_count;
		float              fieldTolerance;
		std::int32_t       flatOffset[ 2 ];
		std::uint16_t      flatGroup;
	};

	struct datamap_t {
		const typedescription_t* dataDesc;
		std::int32_t             dataNumFields;
		const char*              dataClassName;
		const datamap_t*         baseMap;
	};

	static_assert( offsetof( typedescription_t, fieldOffset ) == 0x08, "typedescription_t ABI changed" );
	static_assert( offsetof( typedescription_t, pSaveRestoreOps ) == 0x14, "typedescription_t ABI changed" );
	static_assert( offsetof( typedescription_t, td ) == 0x18 + sizeof( inputfunc_t ), "typedescription_t ABI changed" );
	static_assert( sizeof( typedescription_t ) == 0x38 + sizeof( inputfunc_t ), "typedescription_t ABI changed" );
	static_assert( offsetof( datamap_t, baseMap ) == 0x0c, "datamap_t ABI changed" );

	// how deep base maps and embedded fields are followed, so a damaged map can't loop.
	inline constexpr std::size_t max_map_depth{ 32 };

	// how many fields map itself has; 0 when that isn't believable, as a data map has a few hundred at most.
	std::int32_t field_count( const datamap_t* map ) noexcept;

	// where the field is in the object at base: an entity, or a structure embedded in one.
	inline const void* field_at( const void* base, const typedescription_t& field ) noexcept {
		return static_cast< const std::uint8_t* >( base ) + field.fieldOffset;
	}

	// the last of map's base maps, which is CBaseEntity's for every entity. null when there is no end.
	const datamap_t* root_map( const datamap_t* map ) noexcept;

	// the offset of the field called name in map or its base maps, when it has that type; -1 when there is none. a
	// dotted name goes through the structures embedded in it: m_PortalLocal.m_hTractorBeam.
	std::ptrdiff_t field_offset( const datamap_t* map, const char* name, fieldtype_t type ) noexcept;

	// one target of an output.
	struct CEventAction {
		const char*   m_iTarget;
		const char*   m_iTargetInput;
		const char*   m_iParameter;
		float         m_flDelay;
		std::int32_t  m_nTimesToFire;
		std::int32_t  m_iIDStamp;
		CEventAction* m_pNext;
	};

	struct CBaseEntityOutput {
		variant_t     m_Value;
		CEventAction* m_ActionList;
	};

	static_assert( offsetof( CEventAction, m_pNext ) == 0x18, "CEventAction ABI changed" );
	static_assert( offsetof( CBaseEntityOutput, m_ActionList ) == 0x14, "CBaseEntityOutput ABI changed" );

}
