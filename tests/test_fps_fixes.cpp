#include "address.h"
#include "client.h"
#include "client/globals.h"
#include "engine/material_buckets.h"
#include "fixes_test_support.h"
#include "fps/flashlight_buckets.h"
#include "fps/occlusion_skip.h"
#include "fps/projected_frustum.h"
#include "fps/refresh_pace.h"
#include "fps/shadow_depth_reuse.h"
#include "fps/vgui_screen_shadow_skip.h"
#include "fps/xinput_throttle.h"
#include "json.h"
#include "pattern.h"
#include "tests.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2sr::tests {
	namespace {
		// vgui_shadow_skip acts only in the co-op hub.
		bool test_vgui_shadow_skip_maps( ) {
			return vgui_shadow_skip_map( "mp_coop_lobby_3" ) && vgui_shadow_skip_map( "mp_coop_lobby_2" ) &&
			       !vgui_shadow_skip_map( "sp_a1_intro3" ) && !vgui_shadow_skip_map( "mp_coop_doors" ) &&
			       !vgui_shadow_skip_map( "" ) && !vgui_shadow_skip_map( nullptr );
		}

		bool test_projected_frustum_views( ) {
			// a camera frustum touches itself.
			sdk::CViewSetup view{ };
			view.zNear           = 1.0f;
			view.zFar            = 10.0f;
			view.fov             = 90.0f;
			view.m_flAspectRatio = 1.0f;
			const frustum::camera_view_t camera_view{ view.origin, view.angles, view.zNear,
			                                          view.zFar, view.fov, view.m_flAspectRatio };

			frustum::frustum_t camera{ };
			if( !frustum::camera_frustum( camera_view, camera ) || !frustum::frusta_intersect( camera, camera ) )
				return false;

			// translating the same finite volume far away must produce a separating axis.
			frustum::frustum_t distant = camera;
			for( vec3_t& corner : distant )
				corner = corner + vec3_t{ 1000.0f, 0.0f, 0.0f };

			if( frustum::frusta_intersect( camera, distant ) )
				return false;

			// the camera looks down +x: a box ahead is inside, one behind or far to
			// the side is not.
			const auto box = []( float x0, float y0, float x1, float y1 ) {
				return frustum::box( { x0, y0, -1.0f }, { x1, y1, 1.0f } );
			};

			return frustum::frusta_intersect( camera, box( 4.0f, -1.0f, 6.0f, 1.0f ) ) &&
			       !frustum::frusta_intersect( camera, box( -6.0f, -1.0f, -4.0f, 1.0f ) ) &&
			       !frustum::frusta_intersect( camera, box( 4.0f, 40.0f, 6.0f, 42.0f ) );
		}

		// the engine's material buckets over our own memory, filled and flushed as the game does it.
		struct reference_buckets_t {
			static constexpr std::uint16_t invalid = sdk::invalid_list_index;

			std::vector< sdk::sort_id_node_t >     m_sort_ids = std::vector< sdk::sort_id_node_t >( 64 );
			std::vector< sdk::surface_node_t >     m_surfaces = std::vector< sdk::surface_node_t >( 512 );
			std::vector< sdk::MaterialSortInfo_t > m_infos    = std::vector< sdk::MaterialSortInfo_t >( 16 );
			sdk::CMaterialsBuckets                 m_buckets{ };

			reference_buckets_t( ) {
				init( m_buckets.m_UsedSortIDs, m_sort_ids.data( ), static_cast< int >( m_sort_ids.size( ) ) );
				init( m_buckets.m_elements, m_surfaces.data( ), static_cast< int >( m_surfaces.size( ) ) );

				for( sdk::MaterialSortInfo_t& info : m_infos )
					info = { -1, invalid, 0 };

				m_buckets.m_sort_info      = m_infos.data( );
				m_buckets.m_sort_info_size = static_cast< int >( m_infos.size( ) );
				m_buckets.m_flush_count    = -1;
			}

			reference_buckets_t( const reference_buckets_t& other )
			    : m_sort_ids( other.m_sort_ids ), m_surfaces( other.m_surfaces ), m_infos( other.m_infos ),
			      m_buckets( other.m_buckets ) {
				m_buckets.m_UsedSortIDs.m_pMemory = reinterpret_cast< std::uint8_t* >( m_sort_ids.data( ) );
				m_buckets.m_elements.m_pMemory    = reinterpret_cast< std::uint8_t* >( m_surfaces.data( ) );
				m_buckets.m_sort_info             = m_infos.data( );
			}

			template < typename node_t >
			static void init( sdk::CUtlLinkedList& list, node_t* memory, int count ) {
				list                    = { };
				list.m_pMemory          = reinterpret_cast< std::uint8_t* >( memory );
				list.m_nAllocationCount = count;
				list.m_Head = list.m_Tail = list.m_FirstFree = list.m_LastAlloc = invalid;
			}

			template < typename node_t >
			static node_t& node( sdk::CUtlLinkedList& list, std::uint16_t index ) {
				return reinterpret_cast< node_t* >( list.m_pMemory )[ index ];
			}

			template < typename node_t >
			static std::uint16_t alloc( sdk::CUtlLinkedList& list, bool multilist ) {
				std::uint16_t element;

				if( list.m_FirstFree == invalid ) {
					element          = list.m_LastAlloc == invalid ? 0 : static_cast< std::uint16_t >( list.m_LastAlloc + 1 );
					list.m_LastAlloc = element;
					++list.m_NumAlloced;
				}
				else {
					element          = list.m_FirstFree;
					list.m_FirstFree = node< node_t >( list, element ).m_Next;
				}

				node< node_t >( list, element ).m_Next     = multilist ? invalid : element;
				node< node_t >( list, element ).m_Previous = multilist ? invalid : element;

				return element;
			}

			template < typename node_t >
			static void link_before( sdk::CUtlLinkedList& list, std::uint16_t before, std::uint16_t element ) {
				node_t& added = node< node_t >( list, element );
				if( added.m_Previous != element ) {
					// Unlink: a fresh multilist node counts as linked with invalid neighbors.
					if( added.m_Previous != invalid )
						node< node_t >( list, added.m_Previous ).m_Next = added.m_Next;
					else
						list.m_Head = added.m_Next;

					if( added.m_Next != invalid )
						node< node_t >( list, added.m_Next ).m_Previous = added.m_Previous;
					else
						list.m_Tail = added.m_Previous;

					added.m_Previous = added.m_Next = element;
					--list.m_ElementCount;
				}

				added.m_Next = before;
				std::uint16_t previous;

				if( before == invalid ) {
					previous    = list.m_Tail;
					list.m_Tail = element;
				}
				else {
					previous                                  = node< node_t >( list, before ).m_Previous;
					node< node_t >( list, before ).m_Previous = element;
				}

				added.m_Previous = previous;

				if( previous == invalid )
					list.m_Head = element;
				else
					node< node_t >( list, previous ).m_Next = element;

				++list.m_ElementCount;
			}

			void add_element( std::uint16_t sort_id, void* surface ) {
				const std::uint16_t element     = alloc< sdk::surface_node_t >( m_buckets.m_elements, true );
				m_surfaces[ element ].m_Element = surface;

				if( m_infos[ sort_id ].m_flush_count != m_buckets.m_flush_count ) {
					m_infos[ sort_id ].m_flush_count = m_buckets.m_flush_count;
					const std::uint16_t used         = alloc< sdk::sort_id_node_t >( m_buckets.m_UsedSortIDs, false );
					link_before< sdk::sort_id_node_t >( m_buckets.m_UsedSortIDs, invalid, used );
					m_sort_ids[ used ].m_Element = sort_id;
				}
				else
					link_before< sdk::surface_node_t >( m_buckets.m_elements, m_infos[ sort_id ].m_head, element );

				m_infos[ sort_id ].m_head = element;
			}

			bool valid_surface( std::uint16_t index ) const {
				const sdk::CUtlLinkedList& list = m_buckets.m_elements;
				return list.m_LastAlloc != invalid && index <= list.m_LastAlloc &&
				       ( m_surfaces[ index ].m_Previous != index || m_surfaces[ index ].m_Next == index );
			}

			// the stock multilist RemoveAll: scan every slot ever allocated.
			void remove_all_surfaces( ) {
				sdk::CUtlLinkedList& list = m_buckets.m_elements;
				if( list.m_LastAlloc == invalid )
					return;

				for( std::uint16_t index = 0;; ++index ) {
					if( valid_surface( index ) ) {
						m_surfaces[ index ].m_Previous = index;
						m_surfaces[ index ].m_Next     = list.m_FirstFree;
						list.m_FirstFree               = index;
					}

					if( index == list.m_LastAlloc )
						break;
				}

				list.m_Head = list.m_Tail = invalid;
				list.m_ElementCount       = 0;
			}

			void remove_all_sort_ids( ) {
				sdk::CUtlLinkedList& list = m_buckets.m_UsedSortIDs;
				for( std::uint16_t index = list.m_Head; index != invalid; ) {
					const std::uint16_t next   = m_sort_ids[ index ].m_Next;
					m_sort_ids[ index ].m_Next = list.m_FirstFree;
					list.m_FirstFree           = index;
					index                      = next;
				}

				list.m_Head = list.m_Tail = invalid;
				list.m_ElementCount       = 0;
			}

			void flush( bool used_only ) {
				++m_buckets.m_flush_count;

				if( !used_only || !release_used_surface_elements( m_buckets ) )
					remove_all_surfaces( );

				remove_all_sort_ids( );
			}

			// the observable state: each used sort id with its surfaces in draw order.
			std::vector< std::vector< void* > > draw_lists( ) {
				std::vector< std::vector< void* > > out;

				for( std::uint16_t used = m_buckets.m_UsedSortIDs.m_Head; used != invalid;
				     used               = m_sort_ids[ used ].m_Next ) {
					std::vector< void* > list{
					    reinterpret_cast< void* >( static_cast< std::uintptr_t >( m_sort_ids[ used ].m_Element ) ) };

					for( std::uint16_t element = m_infos[ m_sort_ids[ used ].m_Element ].m_head; element != invalid;
					     element               = m_surfaces[ element ].m_Next )
                        list.push_back( m_surfaces[ element ].m_Element );

					out.push_back( list );
				}

				return out;
			}
		};

		// -- the flashlight clear --

		// Windows: CShadowMgr::ClearAllFlashlightMaterialBuckets at engine.dll
		// 0x101222c0 in build 23973718; its calls reach RemoveAll at 0x10120bd0
		// and 0x10094e30.
		constexpr std::uint8_t recorded_windows_clear[]{
		    0x53, 0x8b, 0xd9, 0x80, 0xbb, 0xb8, 0x41, 0x01, 0x00, 0x00, 0x75, 0x59, 0x0f, 0xb7, 0x83, 0x9c, 0x41, 0x01,
		    0x00, 0xb9, 0xff, 0xff, 0x00, 0x00, 0x66, 0x3b, 0xc1, 0x74, 0x48, 0x8b, 0x8b, 0x90, 0x41, 0x01, 0x00, 0x56,
		    0x57, 0x0f, 0xb7, 0xc0, 0x8d, 0x34, 0x40, 0xc1, 0xe6, 0x08, 0xff, 0x84, 0x31, 0x8c, 0x02, 0x00, 0x00, 0x8d,
		    0xbc, 0x31, 0x40, 0x02, 0x00, 0x00, 0x8d, 0x4f, 0x30, 0xe8, 0xcc, 0xe8, 0xff, 0xff, 0x8b, 0xcf, 0xe8, 0x25,
		    0x2b, 0xf7, 0xff, 0x8b, 0x8b, 0x90, 0x41, 0x01, 0x00, 0x0f, 0xb7, 0x84, 0x31, 0xf2, 0x02, 0x00, 0x00, 0xba,
		    0xff, 0xff, 0x00, 0x00, 0x66, 0x3b, 0xc2, 0x75, 0xc2, 0x5f, 0x5e, 0x5b, 0xc3 };

		// Linux: the clear inlined at engine.so 0x5317fb; its calls reach
		// RemoveAll at 0x538910 and 0x5389a0 (docs/re/fixes.md).
		constexpr std::uint8_t recorded_linux_clear[]{
		    0x75, 0x58, 0x0f, 0xb7, 0x93, 0x9c, 0x41, 0x01, 0x00, 0x66, 0x83, 0xfa, 0xff, 0x74, 0x4b, 0x8b, 0x83,
		    0x90, 0x41, 0x01, 0x00, 0x0f, 0xb7, 0xd2, 0x83, 0xec, 0x0c, 0x8d, 0x34, 0x52, 0xc1, 0xe6, 0x08, 0x01,
		    0xf0, 0x83, 0x80, 0x8c, 0x02, 0x00, 0x00, 0x01, 0x8d, 0xb8, 0x40, 0x02, 0x00, 0x00, 0x05, 0x70, 0x02,
		    0x00, 0x00, 0x50, 0xe8, 0xda, 0x70, 0x00, 0x00, 0x89, 0x3c, 0x24, 0xe8, 0x62, 0x71, 0x00, 0x00 };

		// where a recorded clear is, and the two RemoveAll that its calls go to.
		struct clear_place_t {
			std::uintptr_t m_base;
			std::uintptr_t m_elements;
			std::uintptr_t m_sort_ids;
		};

		// the signature fits the recorded clear, and its calls go there.
		template < std::size_t size >
		bool clear_holds( const Signature&     signature, const std::uint8_t ( &bytes )[ size ],
		                  const clear_place_t& place ) {
			const found_signature_t found    = find_recorded( signature, bytes );
			const Address           recorded = Address( bytes ).sub( static_cast< std::ptrdiff_t >( place.m_base ) );
			return found &&
			       found.mark( 1 ).lead( ) == recorded.add( static_cast< std::ptrdiff_t >( place.m_elements ) ) &&
			       found.mark( 2 ).lead( ) == recorded.add( static_cast< std::ptrdiff_t >( place.m_sort_ids ) );
		}

		bool finds_bucket_clear( ) {
			if( os::linux_build )
				return clear_holds( sdk::CShadowMgr::first_clear_copy, recorded_linux_clear,
				                    { 0x005317fb, 0x00538910, 0x005389a0 } );

			return clear_holds( sdk::CShadowMgr::ClearAllFlashlightMaterialBuckets.signature( ), recorded_windows_clear,
			                    { 0x101222c0, 0x10120bd0, 0x10094e30 } );
		}

		bool test_xinput_throttle( ) {
			// inputsystem.dll PollXDevices at 0x10006eb4 in build 23973718: the per-slot call through the stored
			// XInputGetState pointer 0x100275f8.
			static constexpr std::uint8_t poll[]{ 0x8b, 0x47, 0x2c, 0x03, 0xc0, 0x8d, 0x4c, 0xc7, 0x0c,
			                                      0x51, 0x53, 0xff, 0x15, 0xf8, 0x75, 0x02, 0x10, 0x85,
			                                      0xc0, 0x0f, 0x84, 0x8d, 0x00, 0x00, 0x00 };
			const Signature&              pointer = sdk::XInputGetState.signature( );
			if( pointer.ported( ) && find_recorded( pointer, poll ).m_address != Address{ 0x100275f8u } )
				return false;

			// only a slot already known absent may skip, and only until its next probe.
			return !xinput_probe_skippable( false, 100, 200 ) && xinput_probe_skippable( true, 100, 200 ) &&
			       !xinput_probe_skippable( true, 200, 200 ) && !xinput_probe_skippable( true, 300, 200 );
		}

		// RecomputeOccluderEdgeList's load of the loaded map, engine.dll 0x10105b2b, and the client's call of
		// ExtractOccludedRenderables (0x100e21c0), client.dll 0x100e66ba, in build 23973718.
		bool occlusion_on_windows( ) {
			static constexpr std::uint8_t world[]{ 0xa1, 0x2c, 0xf0, 0x43, 0x10, 0x8b, 0x50, 0x24, 0x8b, 0x58, 0x2c,
			                                       0x89, 0x55, 0xd8, 0x8b, 0x50, 0x3c, 0x8b, 0x40, 0x28, 0x48 };
			static constexpr std::uint8_t call[]{ 0x8b, 0x55, 0xfc, 0x52, 0x56, 0x50, 0x8b, 0xcf, 0xe8, 0xf9, 0xba,
			                                      0xff, 0xff, 0x8b, 0x8d, 0xbc, 0x5f, 0xff, 0xff, 0x8b, 0x95 };

			return find_recorded( sdk::host_state_worldbrush.signature( ), world ).m_address ==
			           Address{ 0x1043f02cu } &&
			       find_recorded( sdk::CClientLeafSystem::extract_occluded_call, call ).mark( 1 ).lead( ) ==
			           Address( call ).add( 0x100e21c0 - 0x100e66ba );
		}

		// the same on Linux: engine.so 0x4fd9d8, client.so 0x953a21 and 0x9516c0 (docs/re/fixes.md).
		bool occlusion_on_linux( ) {
			static constexpr std::uint8_t world[]{
			    0xa1, 0x5c, 0x3e, 0xbb, 0x00, 0xc7, 0x87, 0xcc, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87,
			    0xfc, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0xe0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
			    0x00, 0xc7, 0x87, 0x70, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0x84, 0x01, 0x00, 0x00,
			    0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0x84, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0x98,
			    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0xac, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
			    0x8b, 0x58, 0x24, 0x8b, 0x50, 0x2c, 0x89, 0x5d, 0x94, 0x8b, 0x58, 0x3c, 0x8b, 0x40, 0x28 };
			static constexpr std::uint8_t call[]{ 0x8b, 0xbd, 0xa4, 0x5f, 0xff, 0xff, 0x57, 0x56, 0x50, 0x53,
			                                      0xe8, 0x90, 0xdc, 0xff, 0xff, 0x83, 0xc4, 0x0c, 0xff, 0xb5,
			                                      0xd0, 0x7f, 0xff, 0xff, 0xff, 0x75, 0xe0, 0x57, 0x56, 0x50 };

			return find_recorded( sdk::host_state_worldbrush.signature( ), world ).m_address ==
			           Address{ 0x00bb3e5cu } &&
			       find_recorded( sdk::CClientLeafSystem::extract_occluded_call, call ).mark( 1 ).lead( ) ==
			           Address( call ).add( 0x009516c0 - 0x00953a21 );
		}

		bool test_occlusion_skip( ) {
			if( !( os::linux_build ? occlusion_on_linux( ) : occlusion_on_windows( ) ) )
				return false;

			// only a loaded world with zero occluders makes the pass redundant.
			sdk::worldbrushdata_t brush{ };
			if( !occlusion_pass_redundant( &brush ) || occlusion_pass_redundant( nullptr ) )
				return false;

			brush.numoccluders = 3;
			return !occlusion_pass_redundant( &brush );
		}

		// the vgui screen shadow skip on Windows, build 23973718: client.dll's DrawModel 0x100cdc80, and
		// SetupCurrentView's store 0x101e7d20 into g_CurrentViewID, 0x10937f40.
		bool vgui_shadow_skip_on_windows( ) {
			static constexpr std::uint8_t draw[]{
			    0x55, 0x8b, 0xec, 0x51, 0x53, 0x56, 0x8b, 0xf1, 0x8d, 0x8e, 0x08, 0x0b, 0x00, 0x00, 0xe8, 0x9d,
			    0xdc, 0x09, 0x00, 0x8b, 0xd8, 0x85, 0xdb, 0x75, 0x0a, 0x5e, 0x33, 0xc0, 0x5b, 0x8b, 0xe5, 0x5d,
			    0xc2, 0x08, 0x00, 0x8a, 0x8e, 0xb0, 0x0a, 0x00, 0x00, 0x8b, 0x03, 0x8b, 0x40, 0x6c };
			static constexpr std::uint8_t view[]{ 0x8b, 0x40, 0x68, 0x8d, 0x55, 0x0c, 0x52, 0x89, 0x3d, 0x40, 0x7f,
			                                      0x93, 0x10, 0xff, 0xd0, 0x8b, 0x0d, 0x48, 0xa2, 0x9a, 0x10 };

			return fits_recorded( sdk::C_VGuiScreen::DrawModel.signature( ), draw ) &&
			       find_recorded( sdk::g_CurrentViewID.signature( ), view ).m_address == Address{ 0x10937f40u };
		}

		// on Linux, client.so: the DrawModel thunk 0xa5cfe0, and the CurrentViewID( ) getter 0xd9a450, which reads
		// 0x018b5174 (docs/re/fixes.md).
		bool vgui_shadow_skip_on_linux( ) {
			static constexpr std::uint8_t draw[]{ 0x83, 0x6c, 0x24, 0x04, 0x04, 0xe9, 0x56, 0xfe, 0xff, 0xff, 0x8d,
			                                      0xb6, 0x00, 0x00, 0x00, 0x00, 0x8b, 0x44, 0x24, 0x04, 0x8b, 0x0d,
			                                      0x94, 0xb5, 0x8a, 0x01, 0x8b, 0x80, 0xfc, 0x0a, 0x00, 0x00 };
			static constexpr std::uint8_t view[]{ 0x0f, 0xb6, 0x05, 0x98, 0x3f, 0x99, 0x01, 0xc3, 0x8d, 0xb4, 0x26,
			                                      0x00, 0x00, 0x00, 0x00, 0x90, 0xa1, 0x74, 0x51, 0x8b, 0x01, 0xc3 };

			return fits_recorded( sdk::C_VGuiScreen::DrawModel.signature( ), draw ) &&
			       find_recorded( sdk::g_CurrentViewID.signature( ), view ).m_address == Address{ 0x018b5174u };
		}

		bool test_vgui_shadow_skip_signatures( ) {
			return os::linux_build ? vgui_shadow_skip_on_linux( ) : vgui_shadow_skip_on_windows( );
		}

		// one step of a small xorshift generator, below range.
		std::uint32_t next_random( std::uint32_t& seed, std::uint32_t range ) {
			seed ^= seed << 13u;
			seed ^= seed >> 17u;
			seed ^= seed << 5u;

			return seed % range;
		}

		// a flushed pair released every element, left the same list headers and a free list of every slot.
		bool flushed_alike( const reference_buckets_t& stock, const reference_buckets_t& fast ) {
			// the same headers.
			const sdk::CUtlLinkedList& a = stock.m_buckets.m_elements;
			const sdk::CUtlLinkedList& b = fast.m_buckets.m_elements;
			if( a.m_Head != b.m_Head || a.m_Tail != b.m_Tail || a.m_ElementCount != b.m_ElementCount ||
			    a.m_LastAlloc != b.m_LastAlloc || stock.m_buckets.m_flush_count != fast.m_buckets.m_flush_count )
				return false;

			// no element is still in use.
			for( std::uint16_t index = 0; a.m_LastAlloc != reference_buckets_t::invalid && index <= a.m_LastAlloc;
			     ++index ) {
				if( stock.valid_surface( index ) || fast.valid_surface( index ) )
					return false;
			}

			// the free list ends, and holds every slot ever allocated.
			std::size_t free_count = 0;

			for( std::uint16_t index = b.m_FirstFree; index != reference_buckets_t::invalid;
			     index               = fast.m_surfaces[ index ].m_Next ) {
				if( ++free_count > fast.m_surfaces.size( ) )
					return false;
			}

			return !( a.m_LastAlloc != reference_buckets_t::invalid &&
			          free_count != static_cast< std::size_t >( a.m_LastAlloc ) + 1u );
		}

		bool test_flashlight_bucket_flush( ) {
			if( !finds_bucket_clear( ) )
				return false;

			reference_buckets_t stock;
			reference_buckets_t fast{ stock };
			std::uint32_t       seed = 0x2545f491u;

			// varying fill levels leave a high-water mark far above later frames.
			for( int round = 0; round < 200; ++round ) {
				// fill both the same way; every seventh round much fuller.
				const std::uint32_t count = round % 7 == 0 ? 400u : next_random( seed, 40u );
				for( std::uint32_t index = 0; index < count; ++index ) {
					const auto  sort_id = static_cast< std::uint16_t >( next_random( seed, 16u ) );
					void* const surface =
					    reinterpret_cast< void* >( static_cast< std::uintptr_t >( next_random( seed, 100000u ) + 1u ) );
					stock.add_element( sort_id, surface );
					fast.add_element( sort_id, surface );
				}

				if( stock.draw_lists( ) != fast.draw_lists( ) )
					return false;

				// flush the stock one by the full scan, the other by its used elements.
				const int flushes = 1 + static_cast< int >( next_random( seed, 3u ) );
				for( int flush = 0; flush < flushes; ++flush ) {
					stock.flush( false );
					fast.flush( true );
				}

				if( !flushed_alike( stock, fast ) )
					return false;
			}

			return true;
		}

		// a device Reset drops the depth reuse's recorded maps: its one
		// listener on the display hooks invalidates them, and remove( ) takes
		// it back.
		bool test_shadow_depth_reuse_reset( ) {
			TestDisplay       display;
			Client            client;
			ShadowDepthReuse& reuse = client.get< ShadowDepthReuse >( );
			reuse.attach_display( &display );

			if( display.listeners( ) != 1 || reuse.invalidated( ) )
				return false;

			display.reset( );

			if( !reuse.invalidated( ) )
				return false;

			reuse.remove( );
			return display.listeners( ) == 0;
		}

		// how many frames lie between two redraws at 120 a second, after a second at this frame rate. 0: it varies.
		int frames_between_redraws( int fps ) {
			const Qpc::tick_t interval = Qpc::frequency( ) / 120;

			RefreshPace pace;
			Qpc::tick_t drawn{ };
			int         last_redraw{ };
			int         step{ };

			for( int frame = 1; frame <= 2 * fps; ++frame ) {
				// frames start up to 0.05 ms late.
				const double late = ( frame * 7919 % 51 ) * 0.001;
				pace.frame( Qpc::ticks( 1000.0 + frame * 1000.0 / fps + late ) );

				if( !pace.due( drawn, interval ) )
					continue;

				const int since = frame - last_redraw;
				drawn           = pace.start( );
				last_redraw     = frame;

				if( frame <= fps )
					step = since;
				else if( since != step )
					return 0;
			}

			return step;
		}

		// the partner's picture and the shadows redraw every so many frames, never now and then.
		bool test_refresh_pace( ) {
			return RefreshPace{ }.due( 0, Qpc::frequency( ) ) && frames_between_redraws( 60 ) == 1 &&
			       frames_between_redraws( 120 ) == 1 && frames_between_redraws( 144 ) == 1 &&
			       frames_between_redraws( 180 ) == 1 && frames_between_redraws( 240 ) == 2 &&
			       frames_between_redraws( 360 ) == 3;
		}

		// the shadows don't redraw in the same frame as the partner's view where some frames redraw neither, though both
		// start in the same one.
		bool test_refresh_apart( ) {
			const Qpc::tick_t interval = Qpc::frequency( ) / 120;

			for( const int fps : { 240, 360, 1000 } ) {
				RefreshPace pace;
				Qpc::tick_t partner_drawn{ };
				Qpc::tick_t shadows_drawn{ };
				int         redraws{ };

				for( int frame = 1; frame <= 2 * fps; ++frame ) {
					pace.frame( Qpc::ticks( 1000.0 + frame * 1000.0 / fps ) );

					const bool partner      = pace.due( partner_drawn, interval );
					const bool partner_next = !partner && pace.due( partner_drawn, interval, true );
					const bool shadows      = pace.due( shadows_drawn, interval, partner_next );

					partner_drawn = partner ? pace.start( ) : partner_drawn;
					shadows_drawn = shadows ? pace.start( ) : shadows_drawn;

					if( frame <= fps )
						continue;

					if( partner && shadows )
						return false;

					redraws += shadows;
				}

				if( redraws < 118 || redraws > 125 )
					return false;
			}

			return true;
		}

		constexpr test_t tests[]{
		    { "fixes_vgui_shadow_skip_maps", test_vgui_shadow_skip_maps },
		    { "fixes_frustum", test_projected_frustum_views },
		    { "fixes_flashlight_flush", test_flashlight_bucket_flush },
		    { "fixes_xinput_throttle", test_xinput_throttle },
		    { "fixes_occlusion_skip", test_occlusion_skip },
		    { "fixes_vgui_shadow_skip_signatures", test_vgui_shadow_skip_signatures },
		    { "fixes_shadow_depth_reuse_reset", test_shadow_depth_reuse_reset },
		    { "fixes_refresh_pace", test_refresh_pace },
		    { "fixes_refresh_apart", test_refresh_apart },
		};
	}

	const add_tests_t add{ tests };
}
