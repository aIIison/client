#include "tests.h"

#include "fake_image.h"
#include "function.h"
#include "global.h"
#include "linux_build.h"
#include "method_table.h"
#include "module.h"
#include "os.h"
#include "signature.h"
#include "typed_hook.h"
#include "virtual.h"
#include "x86.h"

#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <utility>
#include <vector>

// Function, Virtual, MethodTable and Hook (src/util/memory/), on hand-written code in a made-up module.
namespace p2sr::tests {

	// a class of the game, as its own code has it. not in the unnamed namespace: there the compiler knows that nothing
	// derives from it, and calls its methods without the table.
	class game_panel_t {
	public:
		virtual int mix( int value, const int* pointer, int& reference ) {
			reference += value;
			return m_base + value + *pointer;
		}

		virtual float scale( float factor ) {
			return static_cast< float >( m_base ) * factor;
		}

		// the sum of that many numbers.
		virtual int total( int count, ... ) {
			int          sum = m_base;
			std::va_list numbers;
			va_start( numbers, count );

			for( int index = 0; index < count; ++index )
				sum += va_arg( numbers, int );

			va_end( numbers );
			return sum;
		}

		int m_base{ 10 };
	};

	namespace {
		struct counter_t {
			int m_value;
		};

		// counter_t's member function add( int value ), which returns the sum: this in ecx on Windows, first on the
		// stack on Linux.
		constexpr std::uint8_t add_on_windows[]{ 0x55, 0x8b, 0xec, 0x8b, 0x01, 0x03,
		                                         0x45, 0x08, 0x5d, 0xc2, 0x04, 0x00 };
		constexpr std::uint8_t add_on_linux[]{ 0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x8b,
		                                       0x00, 0x03, 0x45, 0x0c, 0x5d, 0xc3 };

		// a module the tests write: one page of its own that can run.
		class FakeModule {
		public:
			// where things are in it.
			static constexpr std::size_t add_at{ 0x200 };
			static constexpr std::size_t second_add_at{ 0x240 };
			static constexpr std::size_t call_at{ 0x280 };
			static constexpr std::size_t store_at{ 0x2c0 };
			static constexpr std::size_t free_at{ 0x300 };

			FakeModule( ) {
				const std::size_t size = os::page_size( );
				m_page =
				    static_cast< std::uint8_t* >( os::allocate_pages( size, os::protection_t::read_write_execute ) );

				// its one section goes up to the end.
				const std::vector< std::uint8_t > headers = make_pe_image( size, size - 0x100 );
				std::memcpy( m_page, headers.data( ), size );
				write_add( add_at );
				m_instance = this;
			}

			~FakeModule( ) {
				m_instance = nullptr;
				os::free_pages( m_page, os::page_size( ) );
			}

			FakeModule( const FakeModule& )            = delete;
			FakeModule& operator=( const FakeModule& ) = delete;

			// what a declaration is given as its module; an empty one without a FakeModule.
			static Module get( ) {
				return m_instance ? Module{ Address{ m_instance->m_page } } : Module{ };
			}

			std::uint8_t* at( std::size_t offset ) const noexcept {
				return m_page + offset;
			}

			void write( std::size_t offset, const void* bytes, std::size_t size ) noexcept {
				std::memcpy( at( offset ), bytes, size );
				os::flush_instruction_cache( at( offset ), size );
			}

			void write_add( std::size_t offset ) noexcept {
				if( os::linux_build )
					write( offset, add_on_linux, sizeof( add_on_linux ) );
				else
					write( offset, add_on_windows, sizeof( add_on_windows ) );
			}

			// a jump from one place to another.
			void write_jump( std::size_t offset, Address target ) {
				std::uint8_t       jump[ x86::branch_size ]{ 0xe9 };
				const std::int32_t distance = static_cast< std::int32_t >(
				    target.as< std::uintptr_t >( ) - Address{ at( offset + sizeof( jump ) ) }.as< std::uintptr_t >( ) );

				std::memcpy( jump + 1, &distance, sizeof( distance ) );
				write( offset, jump, sizeof( jump ) );
			}

			// whether its add( ) is as the module had it.
			bool add_untouched( ) const noexcept {
				const std::uint8_t* const code = os::linux_build ? add_on_linux : add_on_windows;
				return std::memcmp( at( add_at ), code, sizeof( add_on_windows ) ) == 0;
			}

		private:
			static inline FakeModule* m_instance;

			std::uint8_t* m_page{ };
		};

		// the same sum for a function that belongs to no class, sum( int first, int second ): both are on the stack.
		constexpr std::uint8_t sum_code[]{ 0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x03, 0x45, 0x0c, 0x5d, 0xc3 };

		using add_function_t = Function< int( counter_t* counter, int value ) >;

		constexpr const char* add_signature{ "55 8B EC 8B 01 | 03 45 08 5D C2 04 00" };
		constexpr const char* linux_add_signature{ "55 8B EC 8B 45 08 | 8B 00 03 45 0C 5D C3" };

		// ours in its place.
		using add_hook_t = Hook< int( counter_t* counter, int value ) >;
		add_hook_t g_add_hook;

		int on_add( counter_t* counter, int value ) {
			return g_add_hook.original( counter, value ) + 100;
		}

		// the marks are taken out, and say how many bytes a hook moves and where the signature leads.
		bool test_marks( ) {
			const marked_signature_t plain    = parse_marks( "55 8B ? 83" );
			const marked_signature_t prologue = parse_marks( "55 8B EC 51 53 | 8B 5D 08" );
			const marked_signature_t lead     = parse_marks( "8B CE [E8 ? ? ? ?] 84 C0" );
			const marked_signature_t tight    = parse_marks( "55|[? ? ? ?]90" );

			if( plain.m_bytes != "55 8B ? 83" || plain.m_prologue || plain.m_lead.m_size )
				return false;

			if( prologue.m_prologue != 5 || pattern::parse( prologue.m_bytes ).size( ) != 8 )
				return false;

			if( lead.m_lead.m_offset != 2 || lead.m_lead.m_size != 5 || pattern::parse( lead.m_bytes ).size( ) != 9 )
				return false;

			return tight.m_prologue == 1 && tight.m_lead.m_offset == 1 && tight.m_lead.m_size == 4 &&
			       pattern::parse( tight.m_bytes ).size( ) == 6;
		}

		// the parts of the code with a number, in any order, beside the one it leads to.
		bool test_numbered_marks( ) {
			const marked_signature_t marked = parse_marks( "8B 8E [2: ? ? ? ?] [E8 ? ? ? ?] 0F B6 46 [1: ?] C3" );
			if( marked.m_lead.m_offset != 6 || marked.m_lead.m_size != 5 ||
			    pattern::parse( marked.m_bytes ).size( ) != 16 )
				return false;

			const auto& numbered = marked.m_numbered;
			return numbered[ 0 ].m_offset == 14 && numbered[ 0 ].m_size == 1 && numbered[ 1 ].m_offset == 2 &&
			       numbered[ 1 ].m_size == 4 && !numbered[ 2 ].m_size && !numbered[ 3 ].m_size;
		}

		// a function that is there once can be called, and & gives where it is. it is this OS's signature that fits.
		bool test_function_found( ) {
			FakeModule     module;
			add_function_t add{ &FakeModule::get, add_signature, on_linux( linux_add_signature ) };

			counter_t counter{ 5 };
			if( add( &counter, 2 ) != 7 )
				return false;

			const auto address = &add;
			return address && address.m_address == Address{ module.at( FakeModule::add_at ) } &&
			       address.m_prologue == ( os::linux_build ? 6u : 5u );
		}

		// a signature that fits nowhere or twice, one this OS doesn't have, or a module that isn't there: null, a call
		// does nothing and a hook isn't installed.
		bool test_function_not_found( ) {
			counter_t  counter{ 5 };
			const auto absent = [ & ]( add_function_t function ) {
				return !&function && function( &counter, 2 ) == 0 && !g_add_hook.install< &on_add >( &function );
			};

			// no module at all.
			if( !absent( { &FakeModule::get, add_signature, on_linux( linux_add_signature ) } ) )
				return false;

			// bytes the module doesn't have, and an OS without a signature.
			FakeModule module;
			if( !absent( { &FakeModule::get, "DE AD BE EF | 90" } ) ||
			    !absent( { &FakeModule::get, os::linux_build ? add_signature : nullptr, on_linux( nullptr ) } ) )
				return false;

			// the same function twice.
			module.write_add( FakeModule::second_add_at );
			return absent( { &FakeModule::get, add_signature, on_linux( linux_add_signature ) } ) &&
			       module.add_untouched( );
		}

		// [ ] around a call or a jump leads to the function it goes to, around an address to what is there. the same
		// signature holds on both OSes.
		bool test_leads( ) {
			FakeModule module;
			counter_t  counter{ 1 };

			// mov ecx, esi; call add; test al, al.
			const std::vector< std::uint8_t > call = x86::relative_call(
			    Address{ module.at( FakeModule::call_at + 2 ) }, Address{ module.at( FakeModule::add_at ) } );
			module.write( FakeModule::call_at, "\x8b\xce", 2 );
			module.write( FakeModule::call_at + 2, call.data( ), call.size( ) );
			module.write( FakeModule::call_at + 7, "\x84\xc0", 2 );

			add_function_t called{ &FakeModule::get, "8B CE [E8 ? ? ? ?] 84 C0" };
			if( ( &called ).m_address != Address{ module.at( FakeModule::add_at ) } || called( &counter, 2 ) != 3 )
				return false;

			// mov dword [esi], counter; mov [esi+4], ebx.
			const counter_t* const address = &counter;
			module.write( FakeModule::store_at, "\xc7\x06", 2 );
			module.write( FakeModule::store_at + 2, &address, sizeof( address ) );
			module.write( FakeModule::store_at + 6, "\x89\x5e\x04", 3 );

			const Signature stored{ &FakeModule::get, "C7 06 [? ? ? ?] 89 5E 04" };
			if( stored.find( ).m_address != Address{ address } )
				return false;

			// a jump; and bytes that are neither lead nowhere.
			module.write_jump( FakeModule::free_at, Address{ module.at( FakeModule::add_at ) } );
			module.write( FakeModule::free_at + 5, "\xcc\xce", 2 );

			const Signature jump{ &FakeModule::get, "[E9 ? ? ? ?] CC CE" };
			const Signature neither{ &FakeModule::get, "E9 [? ? ? ? CC] CE" };
			return jump.find( ).m_address == Address{ module.at( FakeModule::add_at ) } && !neither.find( ).m_address;
		}

		// the code in a numbered mark: a number that stands there, an address, and where a call goes. nothing without
		// that mark, or when it is asked for as something of another size.
		bool test_marked_code( ) {
			FakeModule module;
			counter_t  counter{ 1 };

			// mov dword [esi+0x74], counter; call add.
			const counter_t* const            address = &counter;
			const std::vector< std::uint8_t > call    = x86::relative_call(
                Address{ module.at( FakeModule::store_at + 7 ) }, Address{ module.at( FakeModule::add_at ) } );
			module.write( FakeModule::store_at, "\xc7\x46\x74", 3 );
			module.write( FakeModule::store_at + 3, &address, sizeof( address ) );
			module.write( FakeModule::store_at + 7, call.data( ), call.size( ) );

			const Signature         store{ &FakeModule::get, "C7 46 [1: ?] [2: ? ? ? ?] [3: E8 ? ? ? ?]" };
			const found_signature_t found = store.find( );
			if( found.m_address != Address{ module.at( FakeModule::store_at ) } ||
			    found.mark( 1 ).value< std::uint8_t >( ) != 0x74 || found.mark( 1 ).value< std::uint32_t >( ) )
				return false;

			if( found.mark( 2 ).lead( ) != Address{ address } ||
			    found.mark( 3 ).lead( ) != Address{ module.at( FakeModule::add_at ) } )
				return false;

			return !found.mark( 4 ).m_start && !found.mark( 4 ).lead( ) && !found.mark( 4 ).value< std::uint32_t >( );
		}

		// a function by its call in another one's code: the other's signature, and the mark around the call.
		bool test_called_function( ) {
			FakeModule module;
			counter_t  counter{ 1 };

			// push -1; call add; test al, al.
			const Address                     add  = module.at( FakeModule::add_at );
			const std::vector< std::uint8_t > call = x86::relative_call( module.at( FakeModule::call_at + 2 ), add );
			module.write( FakeModule::call_at, "\x6a\xff", 2 );
			module.write( FakeModule::call_at + 2, call.data( ), call.size( ) );
			module.write( FakeModule::call_at + 7, "\x84\xc0", 2 );

			const Signature caller{ &FakeModule::get, "6A FF | [1: E8 ? ? ? ?] 84 C0" };
			add_function_t  called{ caller.mark( 1 ) };
			add_function_t  missing{ caller.mark( 2 ) };

			// the bytes in front of | are the caller's, so nothing can be moved.
			return caller.find( ).m_prologue == 2 && called( &counter, 2 ) == 3 && ( &called ).m_address == add &&
			       !( &called ).m_prologue && !&missing && !missing( &counter, 2 );
		}

		// a variable is found by the code that reads it, and only in the module.
		bool test_global( ) {
			using number_t = Global< std::int32_t >;

			// nothing without the module.
			constexpr const char* reads{ "A1 [? ? ? ?] C3" };
			if( &number_t{ &FakeModule::get, reads } )
				return false;

			// mov eax, [variable]; ret.
			FakeModule         module;
			const std::int32_t value{ 7 };
			const Address      variable{ module.at( FakeModule::free_at ) };
			module.write( FakeModule::free_at, &value, sizeof( value ) );
			module.write( FakeModule::store_at, "\xa1", 1 );
			module.write( FakeModule::store_at + 1, &variable, sizeof( variable ) );
			module.write( FakeModule::store_at + 5, "\xc3", 1 );

			const number_t            number{ &FakeModule::get, reads };
			const std::int32_t* const found = &number;
			if( found != variable.as< const std::int32_t* >( ) || *found != value )
				return false;

			// the same by a numbered mark.
			const Signature code{ &FakeModule::get, "A1 [2: ? ? ? ?] C3" };
			if( &number_t{ code.mark( 2 ) } != found || &number_t{ code.mark( 1 ) } )
				return false;

			// one that starts in the module and ends after it.
			const Address last = Address{ module.at( os::page_size( ) - 2 ) };
			module.write( FakeModule::store_at + 1, &last, sizeof( last ) );

			return !&number;
		}

		// the callback runs in the function's place with its arguments, and the original through it. once taken out the
		// function is as it was.
		bool test_function_hook( ) {
			FakeModule     module;
			add_function_t add{ &FakeModule::get, add_signature, on_linux( linux_add_signature ) };
			counter_t      counter{ 5 };

			if( !g_add_hook.install< &on_add >( &add ) || !g_add_hook.installed( ) || add( &counter, 2 ) != 107 )
				return false;

			// it holds one function at a time.
			if( g_add_hook.install< &on_add >( &add ) )
				return false;

			return g_add_hook.remove( ) && !g_add_hook.installed( ) && module.add_untouched( ) &&
			       add( &counter, 2 ) == 7 && g_add_hook.original( &counter, 2 ) == 0;
		}

		using sum_function_t = Function< Free< int( int first, int second ) > >;
		using sum_hook_t     = Hook< Free< int( int first, int second ) > >;
		sum_hook_t g_sum_hook;

		int P2SR_CDECL on_sum( int first, int second ) {
			return g_sum_hook.original( first, second ) * 10;
		}

		// a function without an object: called, hooked and given back.
		bool test_free_function( ) {
			FakeModule     module;
			sum_function_t sum{ &FakeModule::get, "55 8B EC 8B 45 08 | 03 45 0C 5D C3" };
			if( sum( 3, 4 ) != 0 || &sum )
				return false;

			module.write( FakeModule::free_at, sum_code, sizeof( sum_code ) );

			sum_function_t there{ &FakeModule::get, "55 8B EC 8B 45 08 | 03 45 0C 5D C3" };
			if( there( 3, 4 ) != 7 || !g_sum_hook.install< &on_sum >( &there ) || there( 3, 4 ) != 70 )
				return false;

			return g_sum_hook.remove( ) && there( 3, 4 ) == 7;
		}

		using open_sum_t = Free< int( int first, ... ) >;
		Hook< open_sum_t > g_open_sum_hook;

		int on_open_sum( int first, ... ) {
			std::va_list numbers;
			va_start( numbers, first );
			const int second = va_arg( numbers, int );
			va_end( numbers );

			return g_open_sum_hook.original( first, second ) * 10;
		}

		// a function whose last arguments aren't declared is hooked the same way, and the original gets what the
		// callback hands on.
		bool test_open_arguments( ) {
			FakeModule module;
			module.write( FakeModule::free_at, sum_code, sizeof( sum_code ) );

			Function< open_sum_t > sum{ &FakeModule::get, "55 8B EC 8B 45 08 | 03 45 0C 5D C3" };
			const auto             game_calls =
			    Address{ module.at( FakeModule::free_at ) }.as< function_pointer_t< open_sum_t > >( );
			if( game_calls( 3, 4 ) != 7 || !g_open_sum_hook.install< &on_open_sum >( &sum ) ||
			    game_calls( 3, 4 ) != 70 )
				return false;

			return g_open_sum_hook.remove( ) && game_calls( 3, 4 ) == 7 && g_open_sum_hook.original( 3, 4 ) == 0;
		}

		// another tool hooked the function after us: its bytes stay, and what it calls next, our callback, still
		// reaches the original.
		bool test_function_hook_patched_over( ) {
			// a hook of its own, as its trampoline stays for good.
			static add_hook_t hook;
			struct callback_t {
				static int on_add( counter_t* counter, int value ) {
					return hook.original( counter, value ) + 10;
				}
			};

			FakeModule     module;
			add_function_t add{ &FakeModule::get, add_signature, on_linux( linux_add_signature ) };
			counter_t      counter{ 5 };
			if( !hook.install< &callback_t::on_add >( &add ) )
				return false;

			// the other tool's code goes on to ours.
			const Address ours = Address{ module.at( FakeModule::add_at ) }.jump_target( );
			module.write_jump( FakeModule::free_at, ours );
			module.write_jump( FakeModule::add_at, Address{ module.at( FakeModule::free_at ) } );

			return !hook.remove( ) && !hook.installed( ) &&
			       Address{ module.at( FakeModule::add_at ) }.jump_target( ) ==
			           Address{ module.at( FakeModule::free_at ) } &&
			       add( &counter, 2 ) == 17 && !hook.install< &callback_t::on_add >( &add );
		}

		// game_panel_t as we declare it. Differs is the first method on Linux and the second one on Windows.
		class IPanel {
		public:
			union {
				Virtual< int( int value, const int* pointer, int& reference ), 0 > Mix;
				Virtual< float( float factor ), 1 >                                Scale;
				Virtual< void( ), 1, on_linux( 0 ) >                               Differs;
				Virtual< float( float factor ), 1, windows_only >                  ScaleOnWindows;
				Virtual< float( float factor ), linux_only, on_linux( 1 ) >        ScaleOnLinux;
				Virtual< int( int count, ... ), 2 >                                Total;
			};
		};
		static_assert( sizeof( IPanel ) == 1 );

		// through a volatile pointer: the compiler knows what a new panel's table holds, and wouldn't read it again
		// once a hook has changed it.
		// the fence keeps the read after the constructor's write: they are of different types, so clang may swap them.
		IPanel* as_panel( game_panel_t& panel ) {
			game_panel_t* volatile hidden = &panel;
			std::atomic_signal_fence( std::memory_order_seq_cst );

			return reinterpret_cast< IPanel* >( hidden );
		}

		// the game's own call of it, which can't know which function that will be.
		P2SR_NOINLINE int game_calls_mix( game_panel_t* volatile panel, int value, const int* pointer,
		                                  int& reference ) {
			return panel->mix( value, pointer, reference );
		}

		// a call passes a value, a pointer, a reference and a float as they are, and & is the entry of this OS's slot.
		bool test_virtual( ) {
			game_panel_t  panel;
			IPanel* const declared = as_panel( panel );
			void** const  methods  = vmt_of( &panel );

			const int five = 5;
			int       sum  = 1;
			if( declared->Mix( 2, &five, sum ) != 17 || sum != 3 || declared->Scale( 1.5f ) != 15.0f )
				return false;

			// an object without a table has no entries.
			void*         empty{ };
			IPanel* const tableless = reinterpret_cast< IPanel* >( &empty );

			return ( &declared->Scale ).m_slot == methods + 1 &&
			       ( &declared->Differs ).m_slot == methods + ( os::linux_build ? 0 : 1 ) && !&tableless->Mix;
		}

		// a function only one OS has can't be reached on the other: no entry, and a call does nothing.
		bool test_virtual_on_one_os( ) {
			game_panel_t  panel;
			IPanel* const declared = as_panel( panel );

			const auto here  = os::linux_build ? &declared->ScaleOnLinux : &declared->ScaleOnWindows;
			const auto there = os::linux_build ? &declared->ScaleOnWindows : &declared->ScaleOnLinux;
			if( here.m_slot != vmt_of( &panel ) + 1 || there )
				return false;

			if( declared->ScaleOnWindows( 2.0f ) != ( os::linux_build ? 0.0f : 20.0f ) ||
			    declared->ScaleOnLinux( 2.0f ) != ( os::linux_build ? 20.0f : 0.0f ) )
				return false;

			return declared->Mix.ported( ) && declared->ScaleOnWindows.ported( ) != os::linux_build &&
			       declared->ScaleOnLinux.ported( ) == os::linux_build;
		}

		// the entry's function starts with code we know, in the module we expect.
		bool test_virtual_starts_with( ) {
			FakeModule module;
			void*      methods[]{ module.at( FakeModule::add_at ) };
			module.write( FakeModule::store_at, methods, sizeof( methods ) );

			void*         object   = module.at( FakeModule::store_at );
			IPanel* const declared = reinterpret_cast< IPanel* >( &object );
			const auto    entry    = &declared->Mix;
			const Module  self     = FakeModule::get( );

			// a table outside the module isn't its own, and neither is an entry this OS doesn't have.
			void*         outside = methods;
			IPanel* const foreign = reinterpret_cast< IPanel* >( &outside );

			return entry.starts_with( "55 8B EC 8B", self ) && !entry.starts_with( "55 8B EC 90", self ) &&
			       !entry.starts_with( "55 8B EC 8B", Module{ } ) &&
			       !( &foreign->Mix ).starts_with( "55 8B EC 8B", self ) &&
			       !slot_address_t< void( ) >{ }.starts_with( "55 8B EC 8B", self );
		}

		using mix_hook_t = Hook< int( IPanel* panel, int value, const int* pointer, int& reference ) >;
		mix_hook_t g_mix_hook;

		int on_mix( IPanel* panel, int value, const int* pointer, int& reference ) {
			return g_mix_hook.original( panel, value + 1, pointer, reference ) + 1000;
		}

		// the game's calls reach the callback with the same arguments. the table's entry must be in the module the
		// installer names, and one somebody else changed later stays, and can still go through ours.
		bool test_virtual_hook( ) {
			game_panel_t panel;
			const int    five = 5;
			int          sum  = 0;

			// in the wrong module, or with no table: not installed.
			const FakeModule other;
			void**           entry = ( &as_panel( panel )->Mix ).m_slot;
			void* const      game  = *entry;
			const Module     self  = Module::containing( entry );
			if( g_mix_hook.install< &on_mix >( &as_panel( panel )->Mix, FakeModule::get( ) ) ||
			    g_mix_hook.install< &on_mix >( { }, self ) || *entry != game )
				return false;

			// in the right one, and taken out again.
			if( !g_mix_hook.install< &on_mix >( &as_panel( panel )->Mix, self ) ||
			    game_calls_mix( &panel, 2, &five, sum ) != 1018 || sum != 3 )
				return false;

			void* const ours = *entry;
			if( !g_mix_hook.remove( ) || *entry != game || game_calls_mix( &panel, 2, &five, sum ) != 17 )
				return false;

			// a later owner of the entry: it isn't written over, and ours still knows what comes after it. both stay.
			static mix_hook_t patched_over;
			static VmtHook    later;
			return patched_over.install< &on_mix >( &as_panel( panel )->Mix, self ) && *entry == ours &&
			       later.install( entry, game ) && !patched_over.remove( ) && !patched_over.installed( ) &&
			       *entry == game && patched_over.original( as_panel( panel ), 2, &five, sum ) == 17;
		}

		mix_hook_t g_mix_above_hook;

		int on_mix_above( IPanel* panel, int value, const int* pointer, int& reference ) {
			return g_mix_above_hook.original( panel, value, pointer, reference ) + 5000;
		}

		// an entry that somebody else hooked holds a function of another module: only install_on_top takes it, and
		// calls on to theirs.
		bool test_virtual_hook_on_top( ) {
			game_panel_t panel;
			const int    five  = 5;
			int          sum   = 0;
			const auto   entry = &as_panel( panel )->Mix;

			// a page of its own is the other module that the entry leads to.
			FakeModule   module;
			void* const  game = *entry.m_slot;
			const Module self = Module::containing( entry.m_slot );
			module.write_jump( FakeModule::free_at, Address{ game } );

			static VmtHook theirs;
			if( !theirs.install( entry.m_slot, module.at( FakeModule::free_at ) ) ||
			    g_mix_above_hook.install< &on_mix_above >( entry, self ) )
				return false;

			const bool above = g_mix_above_hook.install_on_top< &on_mix_above >( entry, self ) &&
			                   game_calls_mix( &panel, 2, &five, sum ) == 5017;
			if( !g_mix_above_hook.remove( ) || *entry.m_slot != module.at( FakeModule::free_at ) )
				return false;

			// the same in a table that the object got from them, which is in no module of the game's.
			const bool in_object = !g_mix_above_hook.install_in_object< &on_mix_above >( entry, self ) &&
			                       !g_mix_above_hook.install_on_top_in_object< &on_mix_above >( { } ) &&
			                       g_mix_above_hook.install_on_top_in_object< &on_mix_above >( entry ) &&
			                       game_calls_mix( &panel, 2, &five, sum ) == 5017;

			return g_mix_above_hook.remove( ) && *entry.m_slot == module.at( FakeModule::free_at ) &&
			       theirs.remove( ) && *entry.m_slot == game && above && in_object;
		}

		Hook< float( IPanel* panel, float factor ) > g_scale_hook;
		const void*                                  g_scale_caller;

		float on_scale( const void* caller, IPanel* panel, float factor ) {
			g_scale_caller = caller;
			return g_scale_hook.original( panel, factor ) + 0.5f;
		}

		// a callback that asks for it gets where the call returns to, which is in the code that called.
		bool test_virtual_hook_caller( ) {
			game_panel_t panel;
			const auto   entry = &as_panel( panel )->Scale;
			const Module self  = Module::containing( entry.m_slot );

			g_scale_caller = nullptr;
			if( !g_scale_hook.install_with_caller< &on_scale >( entry, self ) )
				return false;

			const float scaled = as_panel( panel )->Scale( 2.0f );
			return g_scale_hook.remove( ) && scaled == 20.5f && self.contains( Address{ g_scale_caller } );
		}

		Hook< int( IPanel* panel, int count, ... ) > g_total_hook;

		int on_total( IPanel* panel, int, ... ) {
			return g_total_hook.original( panel, 1, 5 ) + 100;
		}

		P2SR_NOINLINE int game_calls_total( game_panel_t* volatile panel ) {
			return panel->total( 2, 3, 4 );
		}

		// a method whose last arguments aren't declared is called with the object first on both OSes.
		bool test_virtual_open_arguments( ) {
			game_panel_t panel;
			const auto   entry = &as_panel( panel )->Total;
			const Module self  = Module::containing( entry.m_slot );
			if( game_calls_total( &panel ) != 17 || !g_total_hook.install_on_top< &on_total >( entry, self ) )
				return false;

			return game_calls_total( &panel ) == 115 && g_total_hook.remove( ) && game_calls_total( &panel ) == 17;
		}

		using table_hook_t = Hook< int( counter_t* counter, int value ) >;
		table_hook_t g_table_hook;

		int on_table_add( counter_t* counter, int value ) {
			return g_table_hook.original( counter, value ) + 100;
		}

		// a function that was found is hooked in the one entry of its module that leads to it. with two entries, or
		// none, it isn't.
		bool test_hook_in_table( ) {
			FakeModule     module;
			add_function_t add{ &FakeModule::get, add_signature, on_linux( linux_add_signature ) };
			void* const    function = module.at( FakeModule::add_at );
			if( g_table_hook.install_in_table< &on_table_add >( { }, FakeModule::get( ) ) ||
			    g_table_hook.install_in_table< &on_table_add >( &add, FakeModule::get( ) ) )
				return false;

			// two entries.
			module.write( FakeModule::store_at, &function, sizeof( function ) );
			module.write( FakeModule::store_at + 0x10, &function, sizeof( function ) );
			if( g_table_hook.install_in_table< &on_table_add >( &add, FakeModule::get( ) ) )
				return false;

			// one: the entry changes, the function doesn't.
			void** const entry = reinterpret_cast< void** >( module.at( FakeModule::store_at ) );
			module.write( FakeModule::store_at + 0x10, "\0\0\0\0", 4 );
			if( !g_table_hook.install_in_table< &on_table_add >( &add, FakeModule::get( ) ) || *entry == function ||
			    !module.add_untouched( ) )
				return false;

			counter_t  counter{ 5 };
			const auto called = reinterpret_cast< int( P2SR_THISCALL* )( counter_t*, int ) >( *entry );
			return called( &counter, 2 ) == 107 && g_table_hook.remove( ) && *entry == function;
		}

		using call_hook_t = Hook< int( counter_t* counter, int value ) >;
		call_hook_t g_call_hook;

		int on_called_add( counter_t* counter, int value ) {
			return g_call_hook.original( counter, value ) + 100;
		}

		// only the one call reaches the callback, and the original through it. code that calls nothing isn't changed.
		bool test_hook_at_call( ) {
			FakeModule     module;
			add_function_t add{ &FakeModule::get, add_signature, on_linux( linux_add_signature ) };
			counter_t      counter{ 5 };

			// a function that is nothing but a jump to add: with the jump's e9 as an e8 it would be a call.
			const Address code = module.at( FakeModule::call_at );
			module.write_jump( FakeModule::call_at, Address{ module.at( FakeModule::add_at ) } );
			if( g_call_hook.install_at_call< &on_called_add >( { code, 5 } ) ||
			    g_call_hook.install_at_call< &on_called_add >( { } ) || g_call_hook.installed( ) )
				return false;

			module.write( FakeModule::call_at, "\xe8", 1 );
			const Signature caller{ &FakeModule::get, "[1: E8 ? ? ? ?]" };
			if( !g_call_hook.install_at_call< &on_called_add >( caller.find( ).mark( 1 ) ) ||
			    !g_call_hook.installed( ) )
				return false;

			// the call goes to ours, add itself is as it was.
			const auto ours = code.call_target( ).as< function_pointer_t< int( counter_t*, int ) > >( );
			if( ours( &counter, 2 ) != 107 || add( &counter, 2 ) != 7 || !module.add_untouched( ) )
				return false;

			return g_call_hook.remove( ) && !g_call_hook.installed( ) && g_call_hook.original( &counter, 2 ) == 0 &&
			       code.call_target( ) == Address{ module.at( FakeModule::add_at ) };
		}

		using api_function_t = WinApi< std::uint32_t( std::uint32_t slot, void* state ) >;
		Hook< api_function_t > g_api_hook;

		std::uint32_t P2SR_STDCALL api_function( std::uint32_t slot, void* ) {
			return slot * 2;
		}

		std::uint32_t on_api( std::uint32_t slot, void* state ) {
			return g_api_hook.original( slot, state ) + 100;
		}

		// the pointer a module keeps to a function of Windows is replaced and given back; null is left alone.
		bool test_hook_of_kept_pointer( ) {
			const FakeModule module;
			auto* const      pointer =
			    reinterpret_cast< function_pointer_t< api_function_t >* >( module.at( FakeModule::store_at ) );
			if( g_api_hook.install< &on_api >( pointer, FakeModule::get( ) ) )
				return false;

			*pointer = &api_function;
			if( g_api_hook.install< &on_api >( pointer, Module{ } ) ||
			    !g_api_hook.install< &on_api >( pointer, FakeModule::get( ) ) || ( *pointer )( 3, nullptr ) != 106 )
				return false;

			return g_api_hook.remove( ) && *pointer == &api_function && g_api_hook.original( 3, nullptr ) == 0;
		}

		// a class whose table is found by a signature, for a slot in it.
		bool test_method_table( ) {
			game_panel_t          panel;
			void** const          methods = vmt_of( &panel );
			FakeModule            module;
			MethodTable< IPanel > table{ &FakeModule::get, "C7 06 [? ? ? ?] 89 5E 04" };
			if( &table->Scale )
				return false;

			module.write( FakeModule::store_at, "\xc7\x06", 2 );
			module.write( FakeModule::store_at + 2, &methods, sizeof( methods ) );
			module.write( FakeModule::store_at + 6, "\x89\x5e\x04", 3 );

			return ( &table->Scale ).m_slot == methods + 1;
		}

		// the same by the function in one of its slots, which only that table may have.
		bool test_method_table_by_function( ) {
			FakeModule            module;
			void* const           function = module.at( FakeModule::add_at );
			MethodTable< IPanel > table{ &FakeModule::get, add_signature, on_linux( linux_add_signature ), 1 };
			if( &table->Mix )
				return false;

			module.write( FakeModule::store_at + sizeof( void* ), &function, sizeof( function ) );
			if( Address{ ( &table->Mix ).m_slot } != Address{ module.at( FakeModule::store_at ) } )
				return false;

			module.write( FakeModule::store_at + 0x10, &function, sizeof( function ) );
			return !&table->Mix;
		}

		// writes what a compiler keeps about a class into the module, with a table of one function. each returns where
		// the table is.
		std::uint8_t* write_msvc_class( FakeModule& module, const char* name ) {
			std::uint8_t* const type     = module.at( 0x400 );
			std::uint8_t* const locator  = module.at( 0x440 );
			std::uint8_t* const function = module.at( FakeModule::add_at );
			const void* const   of_type[]{ nullptr, nullptr, nullptr, type, function };
			const void* const   table[]{ locator, function };

			module.write( 0x408, name, std::strlen( name ) + 1 );
			module.write( 0x440, of_type, sizeof( of_type ) );
			module.write( 0x480, table, sizeof( table ) );

			return module.at( 0x484 );
		}

		std::uint8_t* write_gcc_class( FakeModule& module, const char* name ) {
			std::uint8_t* const type     = module.at( 0x540 );
			std::uint8_t* const function = module.at( FakeModule::add_at );
			const void* const   of_type[]{ function, module.at( 0x500 ) };
			const void* const   table[]{ nullptr, type, function };

			module.write( 0x500, name, std::strlen( name ) + 1 );
			module.write( 0x540, of_type, sizeof( of_type ) );
			module.write( 0x580, table, sizeof( table ) );

			return module.at( 0x588 );
		}

		// the same by the class's name, as either compiler writes it down.
		bool test_method_table_by_name( ) {
			constexpr const char* msvc_name{ ".?AVIPanel@@" };
			constexpr const char* gcc_name{ "6IPanel" };

			FakeModule            module;
			MethodTable< IPanel > msvc{ &FakeModule::get, class_name( msvc_name ), on_linux( msvc_name ) };
			MethodTable< IPanel > gcc{ &FakeModule::get, class_name( gcc_name ), on_linux( gcc_name ) };
			if( &msvc->Mix || &gcc->Mix )
				return false;

			const Address msvc_table = write_msvc_class( module, msvc_name );
			const Address gcc_table  = write_gcc_class( module, gcc_name );
			return Address{ ( &msvc->Mix ).m_slot } == msvc_table && Address{ ( &gcc->Mix ).m_slot } == gcc_table;
		}

		// whether a hook takes a callback; one of the wrong type doesn't compile.
		template < typename hook_t, auto callback, typename = void >
		struct takes_t : std::false_type {};

		template < typename hook_t, auto callback >
		struct takes_t< hook_t, callback,
		                std::void_t< decltype( std::declval< hook_t& >( ).template install< callback >(
		                    std::declval< function_address_t< int( counter_t*, int ) > >( ) ) ) > > : std::true_type {};

		int wrong_argument( counter_t*, float ) {
			return 0;
		}

		int wrong_object( IPanel*, int ) {
			return 0;
		}

		void wrong_result( counter_t*, int ) {
		}

		int too_few( counter_t* ) {
			return 0;
		}

		static_assert( takes_t< add_hook_t, &on_add >::value );
		static_assert( !takes_t< add_hook_t, &wrong_argument >::value );
		static_assert( !takes_t< add_hook_t, &wrong_object >::value );
		static_assert( !takes_t< add_hook_t, &wrong_result >::value );
		static_assert( !takes_t< add_hook_t, &too_few >::value );

		constexpr test_t tests[]{
		    { "signature_marks", test_marks },
		    { "signature_numbered_marks", test_numbered_marks },
		    { "function_found", test_function_found },
		    { "function_not_found", test_function_not_found },
		    { "signature_leads", test_leads },
		    { "signature_marked_code", test_marked_code },
		    { "called_function", test_called_function },
		    { "global", test_global },
		    { "function_hook", test_function_hook },
		    { "function_hook_patched_over", test_function_hook_patched_over },
		    { "free_function", test_free_function },
		    { "open_arguments", test_open_arguments },
		    { "virtual", test_virtual },
		    { "virtual_on_one_os", test_virtual_on_one_os },
		    { "virtual_starts_with", test_virtual_starts_with },
		    { "virtual_hook", test_virtual_hook },
		    { "virtual_hook_on_top", test_virtual_hook_on_top },
		    { "virtual_hook_caller", test_virtual_hook_caller },
		    { "virtual_open_arguments", test_virtual_open_arguments },
		    { "hook_in_table", test_hook_in_table },
		    { "hook_at_call", test_hook_at_call },
		    { "hook_of_kept_pointer", test_hook_of_kept_pointer },
		    { "method_table", test_method_table },
		    { "method_table_by_function", test_method_table_by_function },
		    { "method_table_by_name", test_method_table_by_name },
		};
	}

	test_table_t typed_hooks_tests( ) noexcept {
		return make_table( tests );
	}
}
