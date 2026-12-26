#pragma once

#include <type_traits>
#include <utility>

// the plain function pointers the client calls back through, and binding a member function to one.
namespace p2sr {

	// prints one console line (console_print_line in the game); the shape
	// of every p2sr_status and command output.
	using print_fn_t = void ( * )( void* context, const char* line );

	// runs one console line the way the console runs it (EngineBridge::run_command);
	// false when it couldn't.
	using run_command_fn_t = bool ( * )( void* context, const char* command );

	namespace detail {
		// the class a pointer to member belongs to.
		template < typename member_t >
		struct member_owner_t;

		template < typename type_t, typename owner_t >
		struct member_owner_t< type_t owner_t::* > {
			using type = owner_t;
		};

		// walk the path (a data member is stepped into, a member function without
		// arguments called for the object it returns), then call the last one, a member function.
		template < auto member, auto... rest, typename object_t, typename... args_t >
		decltype( auto ) call_member( object_t& object, args_t&&... arguments ) {
			if constexpr( sizeof...( rest ) == 0 )
				return ( object.*member )( std::forward< args_t >( arguments )... );
			else if constexpr( std::is_member_function_pointer_v< decltype( member ) > )
				return call_member< rest... >( ( object.*member )( ), std::forward< args_t >( arguments )... );
			else
				return call_member< rest... >( object.*member, std::forward< args_t >( arguments )... );
		}

		template < auto first, auto... rest >
		struct member_callback_t {
			using owner_t = typename member_owner_t< decltype( first ) >::type;

			template < typename return_t, typename... args_t >
			using function_t = return_t ( * )( void*, args_t... );

			template < typename return_t, typename... args_t >
			static return_t call( void* context, args_t... arguments ) {
				return static_cast< return_t >( call_member< first, rest... >(
				    *static_cast< owner_t* >( context ), std::forward< args_t >( arguments )... ) );
			}

			template < typename return_t, typename... args_t >
			constexpr operator function_t< return_t, args_t... >( ) const noexcept {
				return &call< return_t, args_t... >;
			}
		};
	}

	// a plain callback of the void* context shape (docs/style.md) that calls a member function of the context
	// object, so a sources table binds one in a line instead of a lambda that casts the context back:
	//     sources.m_partner = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::coop_partner >;

	// the path names data members, and member functions that return a reference, from the context's class down to
	// the object whose member function takes the callback's arguments. it converts to any callback type that
	// function can serve; a callback that returns void drops the function's result.
	template < auto... path >
	inline constexpr detail::member_callback_t< path... > member_callback{ };

}
