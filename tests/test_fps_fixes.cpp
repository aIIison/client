#include "fps/vgui_screen_shadow_skip.h"
#include "tests.h"
#include "address.h"
#include "fixes_signatures.h"
#include "fps/flashlight_buckets.h"
#include "json.h"
#include "material_buckets.h"
#include "fps/occlusion_skip.h"
#include "pattern.h"
#include "fps/projected_frustum.h"
#include "fps/shadow_depth_reuse.h"
#include "fps/xinput_throttle.h"
#include "fixes_test_support.h"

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
			                                          view.zFar,   view.fov,    view.m_flAspectRatio };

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
			static constexpr std::uint16_t invalid = invalid_list_index;

			std::vector< sort_id_node_t >     sort_ids = std::vector< sort_id_node_t >( 64 );
			std::vector< surface_node_t >     surfaces = std::vector< surface_node_t >( 512 );
			std::vector< MaterialSortInfo_t > infos    = std::vector< MaterialSortInfo_t >( 16 );
			CMaterialsBuckets                 buckets{ };

			reference_buckets_t( ) {
				init( buckets.m_UsedSortIDs, sort_ids.data( ), static_cast< int >( sort_ids.size( ) ) );
				init( buckets.m_elements, surfaces.data( ), static_cast< int >( surfaces.size( ) ) );

				for( MaterialSortInfo_t& info : infos )
					info = { -1, invalid, 0 };

				buckets.m_sort_info      = infos.data( );
				buckets.m_sort_info_size = static_cast< int >( infos.size( ) );
				buckets.m_flush_count    = -1;
			}

			reference_buckets_t( const reference_buckets_t& other )
			    : sort_ids( other.sort_ids ), surfaces( other.surfaces ), infos( other.infos ),
			      buckets( other.buckets ) {
				buckets.m_UsedSortIDs.m_pMemory = reinterpret_cast< std::uint8_t* >( sort_ids.data( ) );
				buckets.m_elements.m_pMemory    = reinterpret_cast< std::uint8_t* >( surfaces.data( ) );
				buckets.m_sort_info             = infos.data( );
			}

			template < typename node_t >
			static void init( CUtlLinkedList& list, node_t* memory, int count ) {
				list                    = { };
				list.m_pMemory          = reinterpret_cast< std::uint8_t* >( memory );
				list.m_nAllocationCount = count;
				list.m_Head = list.m_Tail = list.m_FirstFree = list.m_LastAlloc = invalid;
			}

			template < typename node_t >
			static node_t& node( CUtlLinkedList& list, std::uint16_t index ) {
				return reinterpret_cast< node_t* >( list.m_pMemory )[ index ];
			}

			template < typename node_t >
			static std::uint16_t alloc( CUtlLinkedList& list, bool multilist ) {
				std::uint16_t element;

				if( list.m_FirstFree == invalid ) {
					element = list.m_LastAlloc == invalid ? 0 : static_cast< std::uint16_t >( list.m_LastAlloc + 1 );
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
			static void link_before( CUtlLinkedList& list, std::uint16_t before, std::uint16_t element ) {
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
				const std::uint16_t element   = alloc< surface_node_t >( buckets.m_elements, true );
				surfaces[ element ].m_Element = surface;

				if( infos[ sort_id ].m_flush_count != buckets.m_flush_count ) {
					infos[ sort_id ].m_flush_count = buckets.m_flush_count;
					const std::uint16_t used       = alloc< sort_id_node_t >( buckets.m_UsedSortIDs, false );
					link_before< sort_id_node_t >( buckets.m_UsedSortIDs, invalid, used );
					sort_ids[ used ].m_Element = sort_id;
				}
				else {
					link_before< surface_node_t >( buckets.m_elements, infos[ sort_id ].m_head, element );
				}

				infos[ sort_id ].m_head = element;
			}

			bool valid_surface( std::uint16_t index ) const {
				const CUtlLinkedList& list = buckets.m_elements;
				return list.m_LastAlloc != invalid && index <= list.m_LastAlloc &&
				       ( surfaces[ index ].m_Previous != index || surfaces[ index ].m_Next == index );
			}

			// the stock multilist RemoveAll: scan every slot ever allocated.
			void remove_all_surfaces( ) {
				CUtlLinkedList& list = buckets.m_elements;
				if( list.m_LastAlloc == invalid )
					return;

				for( std::uint16_t index = 0;; ++index ) {
					if( valid_surface( index ) ) {
						surfaces[ index ].m_Previous = index;
						surfaces[ index ].m_Next     = list.m_FirstFree;
						list.m_FirstFree             = index;
					}

					if( index == list.m_LastAlloc )
						break;
				}

				list.m_Head = list.m_Tail = invalid;
				list.m_ElementCount       = 0;
			}

			void remove_all_sort_ids( ) {
				CUtlLinkedList& list = buckets.m_UsedSortIDs;
				for( std::uint16_t index = list.m_Head; index != invalid; ) {
					const std::uint16_t next = sort_ids[ index ].m_Next;
					sort_ids[ index ].m_Next = list.m_FirstFree;
					list.m_FirstFree         = index;
					index                    = next;
				}

				list.m_Head = list.m_Tail = invalid;
				list.m_ElementCount       = 0;
			}

			void flush( bool used_only ) {
				++buckets.m_flush_count;

				if( !used_only || !release_used_surface_elements( buckets ) )
					remove_all_surfaces( );

				remove_all_sort_ids( );
			}

			// the observable state: each used sort id with its surfaces in draw order.
			std::vector< std::vector< void* > > draw_lists( ) {
				std::vector< std::vector< void* > > out;

				for( std::uint16_t used = buckets.m_UsedSortIDs.m_Head; used != invalid;
				     used               = sort_ids[ used ].m_Next ) {
					std::vector< void* > list{
					    reinterpret_cast< void* >( static_cast< std::uintptr_t >( sort_ids[ used ].m_Element ) ) };

					for( std::uint16_t element = infos[ sort_ids[ used ].m_Element ].m_head; element != invalid;
					     element               = surfaces[ element ].m_Next )
                        list.push_back( surfaces[ element ].m_Element );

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

		// one build's clear and where its calls go.
		struct flashlight_build_t {
			const std::uint8_t* m_bytes;
			std::size_t         m_size;
			std::uintptr_t      m_address;
			std::uintptr_t      m_elements;
			std::uintptr_t      m_sort_ids;
		};

		// both call operands of a match, rebased onto its build, reach that build's RemoveAll.
		bool reaches_remove_all( const game::fixes_signatures_t& game, const flashlight_build_t& build,
		                         const Address match ) {
			const std::uintptr_t base = reinterpret_cast< std::uintptr_t >( build.m_bytes );
			const std::uintptr_t elements =
			    match.rel32( game.xref_flashlight_elements_remove_all ).as< std::uintptr_t >( ) - base +
			    build.m_address;

			const std::uintptr_t sort_ids =
			    match.rel32( game.xref_flashlight_sort_ids_remove_all ).as< std::uintptr_t >( ) - base +
			    build.m_address;

			return !( elements != build.m_elements || sort_ids != build.m_sort_ids );
		}

		// an inlined clear comes with its second site, the push of the register it is in, and room for the 14-byte
		// rewrite at both.
		bool inlined_clear_complete( const game::fixes_signatures_t& game ) {
			return !game.flashlight_bucket_flush_second ||
			       ( game.flashlight_bucket_flush_push >= 0x50 && game.flashlight_bucket_flush_push <= 0x57 &&
			         game.flashlight_bucket_flush_epilogue >= 14 &&
			         game.flashlight_bucket_flush_second_epilogue >= 14 &&
			         pattern::parse( game.flashlight_bucket_flush_second ).size( ) >= 14 );
		}

		bool test_flashlight_bucket_signature( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( !game.flashlight_bucket_flush )
				return true;

			const flashlight_build_t builds[]{
			    { recorded_windows_clear, sizeof( recorded_windows_clear ), 0x101222c0u, 0x10120bd0u, 0x10094e30u },
			    { recorded_linux_clear, sizeof( recorded_linux_clear ), 0x005317fbu, 0x00538910u, 0x005389a0u },
			};

			// the running OS's signature matches exactly one build's bytes, and its calls reach that build's RemoveAll.
			std::size_t matched = 0;

			for( const flashlight_build_t& build : builds ) {
				const auto signature = pattern::parse( game.flashlight_bucket_flush );
				if( signature.size( ) != build.m_size )
					continue;

				const Address match = pattern::find( Address( build.m_bytes ), build.m_size, signature );
				if( match.as< const std::uint8_t* >( ) != build.m_bytes )
					continue;

				if( !reaches_remove_all( game, build, match ) )
					return false;

				++matched;
			}

			return matched == 1 && inlined_clear_complete( game );
		}

		bool test_xinput_throttle( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// the signature finds the call, and its operand is the stored pointer's address.
			if( game.xinput_get_state_call ) {
				// inputsystem.dll PollXDevices at 0x10006eb4 in build 23973718: the
				// per-slot call through the stored XInputGetState pointer 0x100275f8.
				constexpr std::uint8_t poll_bytes[]{ 0x8b, 0x47, 0x2c, 0x03, 0xc0, 0x8d, 0x4c, 0xc7, 0x0c,
				                                     0x51, 0x53, 0xff, 0x15, 0xf8, 0x75, 0x02, 0x10, 0x85,
				                                     0xc0, 0x0f, 0x84, 0x8d, 0x00, 0x00, 0x00 };

				const auto    signature = pattern::parse( game.xinput_get_state_call );
				const Address match     = pattern::find( Address( poll_bytes ), sizeof( poll_bytes ), signature );
				if( match.as< const std::uint8_t* >( ) != poll_bytes ||
				    match.at< std::uintptr_t >( game.xref_xinput_get_state_pointer ) != 0x100275f8u )
					return false;
			}

			// only a slot already known absent may skip, and only until its next probe.
			return !xinput_probe_skippable( false, 100, 200 ) && xinput_probe_skippable( true, 100, 200 ) &&
			       !xinput_probe_skippable( true, 200, 200 ) && !xinput_probe_skippable( true, 300, 200 );
		}

		// one build's recorded bytes for the occlusion skip: RecomputeOccluderEdgeList's
		// worldbrush load and the client's call to ExtractOccludedRenderables.
		struct occlusion_build_t {
			const std::uint8_t* m_world;
			std::size_t         m_world_size;
			std::uintptr_t      m_world_brush;  // the global the load reads
			const std::uint8_t* m_call;
			std::size_t         m_call_size;
			std::uintptr_t      m_call_address;  // where the call bytes are in the module
			std::uintptr_t      m_callee;        // ExtractOccludedRenderables
		};

		// the running OS's two signatures match exactly one build's recorded bytes, and their operands give its
		// addresses.
		bool occlusion_signatures_hold( const game::fixes_signatures_t& game ) {
			// Windows: engine.dll 0x10105b2b and client.dll 0x100e66ba in build 23973718.
			static constexpr std::uint8_t windows_world[]{ 0xa1, 0x2c, 0xf0, 0x43, 0x10, 0x8b, 0x50,
			                                               0x24, 0x8b, 0x58, 0x2c, 0x89, 0x55, 0xd8,
			                                               0x8b, 0x50, 0x3c, 0x8b, 0x40, 0x28, 0x48 };
			static constexpr std::uint8_t windows_call[]{ 0x8b, 0x55, 0xfc, 0x52, 0x56, 0x50, 0x8b,
			                                              0xcf, 0xe8, 0xf9, 0xba, 0xff, 0xff, 0x8b,
			                                              0x8d, 0xbc, 0x5f, 0xff, 0xff, 0x8b, 0x95 };

			// Linux: engine.so 0x4fd9d8 and client.so 0x953a21 (docs/re/fixes.md).
			static constexpr std::uint8_t linux_world[]{
			    0xa1, 0x5c, 0x3e, 0xbb, 0x00, 0xc7, 0x87, 0xcc, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87,
			    0xfc, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0xe0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
			    0x00, 0xc7, 0x87, 0x70, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0x84, 0x01, 0x00, 0x00,
			    0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0x84, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0x98,
			    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0xac, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
			    0x8b, 0x58, 0x24, 0x8b, 0x50, 0x2c, 0x89, 0x5d, 0x94, 0x8b, 0x58, 0x3c, 0x8b, 0x40, 0x28 };
			static constexpr std::uint8_t linux_call[]{ 0x8b, 0xbd, 0xa4, 0x5f, 0xff, 0xff, 0x57, 0x56, 0x50, 0x53,
			                                            0xe8, 0x90, 0xdc, 0xff, 0xff, 0x83, 0xc4, 0x0c, 0xff, 0xb5,
			                                            0xd0, 0x7f, 0xff, 0xff, 0xff, 0x75, 0xe0, 0x57, 0x56, 0x50 };
			const occlusion_build_t       builds[]{
                { windows_world, sizeof( windows_world ), 0x1043f02cu, windows_call, sizeof( windows_call ),
			            0x100e66bau, 0x100e21c0u },
                { linux_world, sizeof( linux_world ), 0x00bb3e5cu, linux_call, sizeof( linux_call ), 0x00953a21u,
			            0x009516c0u },
            };

			// does a build match, and do the operands give its addresses?
			std::size_t matched = 0;

			for( const occlusion_build_t& build : builds ) {
				if( !matches_recorded( game.world_occluder_count, build.m_world, build.m_world_size ) )
					continue;

				if( !matches_recorded( game.occluded_renderables_call, build.m_call, build.m_call_size ) )
					return false;

				const Address        world = Address( build.m_world );
				const Address        call  = Address( build.m_call );
				const std::uintptr_t base  = reinterpret_cast< std::uintptr_t >( build.m_call );

				const std::uintptr_t target =
				    call.add( game.xref_occluded_renderables_call ).rel32( 1 ).as< std::uintptr_t >( ) - base +
				    build.m_call_address;

				if( world.at< std::uintptr_t >( game.xref_world_brush_pointer ) != build.m_world_brush ||
				    target != build.m_callee )
					return false;

				++matched;
			}

			return matched == 1;
		}

		bool test_occlusion_skip( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( game.world_occluder_count && !occlusion_signatures_hold( game ) )
				return false;

			// only a loaded world with zero occluders makes the pass redundant.
			sdk::worldbrushdata_t brush{ };
			if( !occlusion_pass_redundant( &brush ) || occlusion_pass_redundant( nullptr ) )
				return false;

			brush.numoccluders = 3;
			return !occlusion_pass_redundant( &brush );
		}

		// the vgui screen shadow skip's two signatures against each build's
		// bytes: C_VGuiScreen's DrawModel slot target and the g_CurrentViewID load.
		bool test_vgui_shadow_skip_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( !game.vgui_screen_draw_model )
				return true;

			// Windows client.dll: DrawModel 0x100cdc80 and SetupCurrentView's
			// store 0x101e7d20 into 0x10937f40, build 23973718.
			static constexpr std::uint8_t windows_draw[]{
			    0x55, 0x8b, 0xec, 0x51, 0x53, 0x56, 0x8b, 0xf1, 0x8d, 0x8e, 0x08, 0x0b, 0x00, 0x00, 0xe8, 0x9d,
			    0xdc, 0x09, 0x00, 0x8b, 0xd8, 0x85, 0xdb, 0x75, 0x0a, 0x5e, 0x33, 0xc0, 0x5b, 0x8b, 0xe5, 0x5d,
			    0xc2, 0x08, 0x00, 0x8a, 0x8e, 0xb0, 0x0a, 0x00, 0x00, 0x8b, 0x03, 0x8b, 0x40, 0x6c };
			static constexpr std::uint8_t windows_view[]{ 0x8b, 0x40, 0x68, 0x8d, 0x55, 0x0c, 0x52,
			                                              0x89, 0x3d, 0x40, 0x7f, 0x93, 0x10, 0xff,
			                                              0xd0, 0x8b, 0x0d, 0x48, 0xa2, 0x9a, 0x10 };

			// Linux client.so: the DrawModel thunk 0xa5cfe0 and the CurrentViewID( )
			// getter at 0xd9a450 reading 0x018b5174 (docs/re/fixes.md).
			static constexpr std::uint8_t linux_draw[]{
			    0x83, 0x6c, 0x24, 0x04, 0x04, 0xe9, 0x56, 0xfe, 0xff, 0xff, 0x8d, 0xb6, 0x00, 0x00, 0x00, 0x00,
			    0x8b, 0x44, 0x24, 0x04, 0x8b, 0x0d, 0x94, 0xb5, 0x8a, 0x01, 0x8b, 0x80, 0xfc, 0x0a, 0x00, 0x00 };
			static constexpr std::uint8_t linux_view[]{ 0x0f, 0xb6, 0x05, 0x98, 0x3f, 0x99, 0x01, 0xc3,
			                                            0x8d, 0xb4, 0x26, 0x00, 0x00, 0x00, 0x00, 0x90,
			                                            0xa1, 0x74, 0x51, 0x8b, 0x01, 0xc3 };

			const bool on_windows =
			    matches_recorded( game.vgui_screen_draw_model, windows_draw, sizeof( windows_draw ) ) &&
			    matches_recorded( game.current_view_id_store, windows_view, sizeof( windows_view ) ) &&
			    Address( windows_view ).at< std::uintptr_t >( game.xref_current_view_id ) == 0x10937f40u;
			const bool on_linux = matches_recorded( game.vgui_screen_draw_model, linux_draw, sizeof( linux_draw ) ) &&
			                      matches_recorded( game.current_view_id_store, linux_view, sizeof( linux_view ) ) &&
			                      Address( linux_view ).at< std::uintptr_t >( game.xref_current_view_id ) ==
			                          0x018b5174u;

			return on_windows != on_linux;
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
			const CUtlLinkedList& a = stock.buckets.m_elements;
			const CUtlLinkedList& b = fast.buckets.m_elements;
			if( a.m_Head != b.m_Head || a.m_Tail != b.m_Tail || a.m_ElementCount != b.m_ElementCount ||
			    a.m_LastAlloc != b.m_LastAlloc || stock.buckets.m_flush_count != fast.buckets.m_flush_count )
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
			     index               = fast.surfaces[ index ].m_Next ) {
				if( ++free_count > fast.surfaces.size( ) )
					return false;
			}

			return !( a.m_LastAlloc != reference_buckets_t::invalid &&
			          free_count != static_cast< std::size_t >( a.m_LastAlloc ) + 1u );
		}

		bool test_flashlight_bucket_flush( ) {
			if( !test_flashlight_bucket_signature( ) )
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
			test_display_t   display;
			ShadowDepthReuse reuse;

			// attaching twice leaves one listener.
			reuse.attach_display( display );
			reuse.attach_display( display );

			if( display.listeners( ) != 1 || reuse.invalidated( ) )
				return false;

			display.reset( );

			if( !reuse.invalidated( ) )
				return false;

			reuse.remove( );
			return display.listeners( ) == 0;
		}

		constexpr test_t tests[]{
		    { "fixes_vgui_shadow_skip_maps", test_vgui_shadow_skip_maps },
		    { "fixes_frustum", test_projected_frustum_views },
		    { "fixes_flashlight_flush", test_flashlight_bucket_flush },
		    { "fixes_xinput_throttle", test_xinput_throttle },
		    { "fixes_occlusion_skip", test_occlusion_skip },
		    { "fixes_vgui_shadow_skip_signatures", test_vgui_shadow_skip_signatures },
		    { "fixes_shadow_depth_reuse_reset", test_shadow_depth_reuse_reset },
		};
	}

	test_table_t fps_fixes_tests( ) noexcept {
		return make_table( tests );
	}
}
