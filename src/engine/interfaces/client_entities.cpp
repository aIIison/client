#include "client_entities.h"

#include <cstring>

namespace p2sr::sdk {
	namespace {
		// how deep the tables in a table are followed, so a malformed one can't recurse forever.
		constexpr std::int32_t max_table_depth{ 16 };

		// one name of a path, compared without the rest.
		bool same_name( const char* name, const char* part, std::size_t length ) noexcept {
			return name && std::strncmp( name, part, length ) == 0 && name[ length ] == '\0';
		}

		// the offset of one name in table, with the property it belongs to; -1 when there is none.
		std::int32_t find_prop( const RecvTable* table, const char* part, std::size_t length, std::int32_t depth,
		                        const RecvProp** found ) noexcept {
			if( !table || !table->m_pProps || table->m_nProps <= 0 || depth > max_table_depth )
				return -1;

			// its own fields first.
			for( std::int32_t index = 0; index < table->m_nProps; ++index ) {
				const RecvProp& prop = table->m_pProps[ index ];
				if( same_name( prop.m_pVarName, part, length ) ) {
					*found = &prop;
					return prop.m_Offset;
				}
			}

			// then each table in it, in order.
			for( std::int32_t index = 0; index < table->m_nProps; ++index ) {
				const RecvProp& prop = table->m_pProps[ index ];
				if( !prop.m_pDataTable )
					continue;

				const std::int32_t offset = find_prop( prop.m_pDataTable, part, length, depth + 1, found );
				if( offset >= 0 )
					return prop.m_Offset + offset;
			}

			return -1;
		}

		// the networked variables of the class with that name; null without it.
		const RecvTable* table_of( const ClientClass* found ) noexcept {
			return found ? found->m_pRecvTable : nullptr;
		}
	}

	const ClientClass* find_client_class( const ClientClass* classes, const char* name ) noexcept {
		if( !name )
			return nullptr;

		// the list is the client's own; the bound only guards a broken one.
		std::int32_t steps{ };
		for( const ClientClass* entry = classes; entry && steps < 4096; entry = entry->m_pNext, ++steps ) {
			if( entry->m_pNetworkName && std::strcmp( entry->m_pNetworkName, name ) == 0 )
				return entry;
		}

		return nullptr;
	}

	std::ptrdiff_t recv_prop_offset( const RecvTable* table, const char* path, SendPropType type ) noexcept {
		if( !table || !path )
			return -1;

		std::ptrdiff_t total{ };
		const char*    part = path;

		// every name but the last is a table the next one is looked for in.
		while( table ) {
			const char*        dot    = std::strchr( part, '.' );
			const std::size_t  length = dot ? static_cast< std::size_t >( dot - part ) : std::strlen( part );
			const RecvProp*    prop{ };
			const std::int32_t offset = length ? find_prop( table, part, length, 0, &prop ) : -1;
			if( offset < 0 )
				return -1;

			total += offset;

			if( !dot )
				return prop->m_RecvType == type ? total : -1;

			table = prop->m_pDataTable;
			part  = dot + 1;
		}

		return -1;
	}

	void find_client_fields( const ClientClass* classes ) noexcept {
		C_BaseEntity::find_fields( classes );
		C_BaseAnimating::find_fields( classes );
		C_Portal_Player::find_fields( classes );
		C_WeaponPortalgun::find_fields( classes );
		C_Prop_Portal::find_fields( classes );
	}

	// each class's fields by the names the game networks them under. a missing one, or one of another type, stays
	// unknown.

	void C_BaseEntity::find_fields( const ClientClass* classes ) noexcept {
		const RecvTable* table = table_of( find_client_class( classes, "CBaseEntity" ) );
		m_fields.m_iTeamNum    = recv_prop_offset( table, "m_iTeamNum", SendPropType::integer );
	}

	void C_BaseAnimating::find_fields( const ClientClass* classes ) noexcept {
		m_class                = find_client_class( classes, "CBaseAnimating" );
		const RecvTable* table = table_of( m_class );

		m_fields.m_nSkin           = recv_prop_offset( table, "m_nSkin", SendPropType::integer );
		m_fields.m_nModelIndex     = recv_prop_offset( table, "m_nModelIndex", SendPropType::integer );
		m_fields.m_clrRender       = recv_prop_offset( table, "m_clrRender", SendPropType::integer );
		m_fields.m_flPoseParameter = recv_prop_offset( table, "m_flPoseParameter", SendPropType::data_table );
	}

	void C_Portal_Player::find_fields( const ClientClass* classes ) noexcept {
		const RecvTable* table = table_of( find_client_class( classes, "CPortal_Player" ) );

		// a vector may be networked in parts: its first two numbers and the third, or each alone. the first part is
		// where it starts.
		m_fields.fNumSecondsTaken  = recv_prop_offset( table, "m_StatsThisLevel.fNumSecondsTaken", SendPropType::real );
		m_fields.iNumPortalsPlaced = recv_prop_offset( table, "m_StatsThisLevel.iNumPortalsPlaced",
		                                               SendPropType::integer );
		m_fields.local_vecOrigin   = recv_prop_offset( table, "portallocaldata.m_vecOrigin", SendPropType::vector_xy );
		m_fields.nonlocal_vecOrigin = recv_prop_offset( table, "portalnonlocaldata.m_vecOrigin",
		                                                SendPropType::vector_xy );
		m_fields.m_vecVelocity      = recv_prop_offset( table, "m_vecVelocity[0]", SendPropType::real );
		m_fields.m_vecViewOffset    = recv_prop_offset( table, "m_vecViewOffset[0]", SendPropType::real );
		m_fields.m_fFlags           = recv_prop_offset( table, "m_fFlags", SendPropType::integer );
		m_fields.m_hActiveWeapon    = recv_prop_offset( table, "m_hActiveWeapon", SendPropType::integer );
		m_fields.eye_pitch          = recv_prop_offset( table, "m_angEyeAngles[0]", SendPropType::real );
		m_fields.eye_yaw            = recv_prop_offset( table, "m_angEyeAngles[1]", SendPropType::real );
	}

	void C_WeaponPortalgun::find_fields( const ClientClass* classes ) noexcept {
		m_class                = find_client_class( classes, "CWeaponPortalgun" );
		const RecvTable* table = table_of( m_class );

		m_fields.m_bCanFirePortal1    = recv_prop_offset( table, "m_bCanFirePortal1", SendPropType::integer );
		m_fields.m_bCanFirePortal2    = recv_prop_offset( table, "m_bCanFirePortal2", SendPropType::integer );
		m_fields.m_vecBluePortalPos   = recv_prop_offset( table, "m_vecBluePortalPos", SendPropType::vector );
		m_fields.m_vecOrangePortalPos = recv_prop_offset( table, "m_vecOrangePortalPos", SendPropType::vector );
	}

	void C_Prop_Portal::find_fields( const ClientClass* classes ) noexcept {
		m_class                = find_client_class( classes, "CProp_Portal" );
		const RecvTable* table = table_of( m_class );

		m_fields.m_ptOrigin       = recv_prop_offset( table, "m_ptOrigin", SendPropType::vector );
		m_fields.m_bIsPortal2     = recv_prop_offset( table, "m_bIsPortal2", SendPropType::integer );
		m_fields.m_bActivated     = recv_prop_offset( table, "m_bActivated", SendPropType::integer );
		m_fields.m_hFiredByPlayer = recv_prop_offset( table, "m_hFiredByPlayer", SendPropType::integer );
	}
}
