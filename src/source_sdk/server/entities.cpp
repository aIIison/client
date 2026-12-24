#include "server/entities.h"

#include "server/datamap.h"
#include "server/variant.h"

// each class's fields by the names the game's data maps have. a missing one, or one of another type, stays unknown.

namespace p2sr::sdk {
	void CBaseEntity::find_fields( const datamap_t* map ) noexcept {
		// a class made from this one may have a field of the same name, so only CBaseEntity's own map is read.
		map      = root_map( map );
		m_looked = true;

		m_fields.m_iClassname     = field_offset( map, "m_iClassname", fieldtype_t::string_type );
		m_fields.m_iName          = field_offset( map, "m_iName", fieldtype_t::string_type );
		m_fields.m_vecAbsOrigin   = field_offset( map, "m_vecAbsOrigin", fieldtype_t::position_type );
		m_fields.m_vecAbsVelocity = field_offset( map, "m_vecAbsVelocity", fieldtype_t::vector_type );
		m_fields.m_angAbsRotation = field_offset( map, "m_angAbsRotation", fieldtype_t::vector_type );
		m_fields.m_vecMins        = field_offset( map, "m_Collision.m_vecMins", fieldtype_t::vector_type );
		m_fields.m_vecMaxs        = field_offset( map, "m_Collision.m_vecMaxs", fieldtype_t::vector_type );
		m_fields.m_vecViewOffset  = field_offset( map, "m_vecViewOffset", fieldtype_t::vector_type );
		m_fields.m_fFlags         = field_offset( map, "m_fFlags", fieldtype_t::integer_type );
		m_fields.m_lifeState      = field_offset( map, "m_lifeState", fieldtype_t::character_type );
		m_fields.m_takedamage     = field_offset( map, "m_takedamage", fieldtype_t::character_type );
		m_fields.m_flGravity      = field_offset( map, "m_flGravity", fieldtype_t::float_type );
		m_fields.m_nNextThinkTick = field_offset( map, "m_nNextThinkTick", fieldtype_t::tick_type );
	}

	void CWeaponPortalgun::find_fields( const datamap_t* map ) noexcept {
		m_looked = true;

		m_fields.m_iPortalLinkageGroupID = field_offset( map, "m_iPortalLinkageGroupID", fieldtype_t::character_type );
	}

	void CBasePlayer::find_fields( const datamap_t* map ) noexcept {
		m_looked = true;

		m_fields.m_hActiveWeapon   = field_offset( map, "m_hActiveWeapon", fieldtype_t::ehandle_type );
		m_fields.m_hViewModel      = field_offset( map, "m_hViewModel", fieldtype_t::ehandle_type );
		m_fields.iNumPortalsPlaced = field_offset( map, "m_StatsThisLevel.iNumPortalsPlaced",
		                                           fieldtype_t::integer_type );
		m_fields.m_hTractorBeam    = field_offset( map, "m_PortalLocal.m_hTractorBeam", fieldtype_t::ehandle_type );
	}

	void CProp_Portal::find_fields( const datamap_t* map ) noexcept {
		m_looked = true;

		m_fields.m_iLinkageGroupID  = field_offset( map, "m_iLinkageGroupID", fieldtype_t::character_type );
		m_fields.m_bIsPortal2       = field_offset( map, "m_bIsPortal2", fieldtype_t::boolean_type );
		m_fields.m_bActivated       = field_offset( map, "m_bActivated", fieldtype_t::boolean_type );
		m_fields.m_vDelayedPosition = field_offset( map, "m_vDelayedPosition", fieldtype_t::vector_type );
	}
}
