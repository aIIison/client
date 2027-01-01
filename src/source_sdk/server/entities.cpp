#include "server/entities.h"

#include "server/datamap.h"
#include "server/variant.h"

// each class's fields by the names the game's data maps have. a missing one, or one of another type, stays unknown.

namespace p2sr::sdk {
	void CBaseEntity::find_fields( const datamap_t* map ) noexcept {
		// a class made from this one may have a field of the same name, so only CBaseEntity's own map is read.
		map      = root_map( map );
		m_looked = true;

		m_fields.m_iClassname     = field_offset( map, "m_iClassname", FIELD_STRING );
		m_fields.m_iName          = field_offset( map, "m_iName", FIELD_STRING );
		m_fields.m_vecAbsOrigin   = field_offset( map, "m_vecAbsOrigin", FIELD_POSITION_VECTOR );
		m_fields.m_vecAbsVelocity = field_offset( map, "m_vecAbsVelocity", FIELD_VECTOR );
		m_fields.m_angAbsRotation = field_offset( map, "m_angAbsRotation", FIELD_VECTOR );
		m_fields.m_vecMins        = field_offset( map, "m_Collision.m_vecMins", FIELD_VECTOR );
		m_fields.m_vecMaxs        = field_offset( map, "m_Collision.m_vecMaxs", FIELD_VECTOR );
		m_fields.m_vecViewOffset  = field_offset( map, "m_vecViewOffset", FIELD_VECTOR );
		m_fields.m_fFlags         = field_offset( map, "m_fFlags", FIELD_INTEGER );
		m_fields.m_lifeState      = field_offset( map, "m_lifeState", FIELD_CHARACTER );
		m_fields.m_takedamage     = field_offset( map, "m_takedamage", FIELD_CHARACTER );
		m_fields.m_iHealth        = field_offset( map, "m_iHealth", FIELD_INTEGER );
		m_fields.m_flGravity      = field_offset( map, "m_flGravity", FIELD_FLOAT );
		m_fields.m_nNextThinkTick = field_offset( map, "m_nNextThinkTick", FIELD_TICK );
	}

	void CWeaponPortalgun::find_fields( const datamap_t* map ) noexcept {
		m_looked = true;

		m_fields.m_iPortalLinkageGroupID = field_offset( map, "m_iPortalLinkageGroupID", FIELD_CHARACTER );
	}

	void CBasePlayer::find_fields( const datamap_t* map ) noexcept {
		m_looked = true;

		m_fields.m_hActiveWeapon   = field_offset( map, "m_hActiveWeapon", FIELD_EHANDLE );
		m_fields.m_hViewModel      = field_offset( map, "m_hViewModel", FIELD_EHANDLE );
		m_fields.m_hViewEntity     = field_offset( map, "m_hViewEntity", FIELD_EHANDLE );
		m_fields.iNumPortalsPlaced = field_offset( map, "m_StatsThisLevel.iNumPortalsPlaced", FIELD_INTEGER );
		m_fields.m_hTractorBeam    = field_offset( map, "m_PortalLocal.m_hTractorBeam", FIELD_EHANDLE );
		m_fields.m_InAirState      = field_offset( map, "m_PortalLocal.m_InAirState", FIELD_INTEGER );
		m_fields.m_bDucking        = field_offset( map, "m_Local.m_bDucking", FIELD_BOOLEAN );
		m_fields.m_bDucked         = field_offset( map, "m_Local.m_bDucked", FIELD_BOOLEAN );
		m_fields.m_nDuckTimeMsecs  = field_offset( map, "m_Local.m_nDuckTimeMsecs", FIELD_INTEGER );
	}

	void CProp_Portal::find_fields( const datamap_t* map ) noexcept {
		m_looked = true;

		m_fields.m_iLinkageGroupID  = field_offset( map, "m_iLinkageGroupID", FIELD_CHARACTER );
		m_fields.m_bIsPortal2       = field_offset( map, "m_bIsPortal2", FIELD_BOOLEAN );
		m_fields.m_bActivated       = field_offset( map, "m_bActivated", FIELD_BOOLEAN );
		m_fields.m_vDelayedPosition = field_offset( map, "m_vDelayedPosition", FIELD_VECTOR );
		m_fields.m_hFiredByPlayer   = field_offset( map, "m_hFiredByPlayer", FIELD_EHANDLE );
	}

	void CBaseTrigger::find_fields( const datamap_t* map ) noexcept {
		m_looked = true;

		m_fields.m_hTouchingEntities = field_offset( map, "m_hTouchingEntities", FIELD_CUSTOM );
	}

	void CPropFloorButton::find_fields( const datamap_t* map ) noexcept {
		m_looked = true;

		m_fields.m_hButtonTrigger = field_offset( map, "m_hButtonTrigger", FIELD_EHANDLE );
	}
}
