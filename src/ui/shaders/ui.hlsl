// The UI's shaders. The bytecode in ui_shaders.h is built from this file:
//   fxc /nologo /O3 /T vs_2_0 /E vs_main /Vn ui_vertex_shader /Fh vs.h ui.hlsl
//   fxc /nologo /O3 /T ps_2_0 /E ps_textured /Vn ui_textured_shader /Fh ps_t.h ui.hlsl
//   fxc /nologo /O3 /T ps_2_0 /E ps_tilted /Vn ui_tilted_shader /Fh ps_i.h ui.hlsl
//   fxc /nologo /O3 /T ps_2_0 /E ps_colour /Vn ui_colour_shader /Fh ps_c.h ui.hlsl
//   fxc /nologo /O3 /T ps_2_0 /E ps_hidden /Vn ui_hidden_shader /Fh ps_h.h ui.hlsl
// Shaders rather than the fixed-function pipeline: the game itself only draws
// with shaders, and DXVK builds a fixed-function shader for every state
// combination it meets, which can hitch the first frames.

row_major float4x4 projection : register( c0 );
float4             translation : register( c4 );
sampler2D          ui_texture : register( s0 );
// the world overlay's look where a wall hides it (#408): x the dash's period
// and y its length in pixels, z what a fill keeps of its colour, w an edge.
float4 hidden_look : register( c0 );
// a tilted picture's size in pixels.
float2 picture_size : register( c0 );

struct vertex_t {
	float3 position : POSITION;
	float4 colour : COLOR0;
	float2 uv : TEXCOORD0;
};

struct pixel_t {
	float4 position : POSITION;
	float4 colour : COLOR0;
	float2 uv : TEXCOORD0;
};

pixel_t vs_main( vertex_t input ) {
	pixel_t output;
	// z is the depth buffer's value the world overlay is tested at; the UI's
	// own vertices have 0 and draw without a depth test.
	output.position = mul( float4( input.position.xy + translation.xy, input.position.z, 1.0f ), projection );
	output.colour   = input.colour;
	output.uv       = input.uv;

	return output;
}

float4 ps_textured( pixel_t input ) : COLOR0 {
	return tex2D( ui_texture, input.uv ) * input.colour;
}

// what stands tilted, whose pixels fall between the screen's: a cubic curve over 4 x 4 of them that keeps the edges of
// text sharp, where the sampler's straight line blurs them. a pixel that falls on the screen's own comes out as it is.
// the 4 corners count for next to nothing, so they aren't read.
float4 ps_tilted( pixel_t input ) : COLOR0 {
	const float2 place = input.uv * picture_size - 0.5f;
	const float2 along = frac( place );
	const float2 pixel = place - along + 0.5f;

	// how much each of the 4 pixels in a direction counts. the outer two take away: at 0.75 a tilted letter is
	// nearly as sharp as one drawn at twice the size and made smaller.
	const float  sharpness = 0.75f;
	const float2 left      = 1.0f - along;
	const float2 first     = -sharpness * along * left * left;
	const float2 fourth    = -sharpness * along * along * left;
	const float2 middle    = 1.0f - first - fourth;
	const float2 third     = along * along * ( 3.0f - 2.0f * along ) - first;

	const float2 low    = ( pixel - 1.0f ) / picture_size;
	const float2 centre = ( pixel + third / middle ) / picture_size;
	const float2 high   = ( pixel + 2.0f ) / picture_size;

	float4 colour = tex2D( ui_texture, centre ) * ( middle.x * middle.y );
	colour += tex2D( ui_texture, float2( low.x, centre.y ) ) * ( first.x * middle.y );
	colour += tex2D( ui_texture, float2( high.x, centre.y ) ) * ( fourth.x * middle.y );
	colour += tex2D( ui_texture, float2( centre.x, low.y ) ) * ( middle.x * first.y );
	colour += tex2D( ui_texture, float2( centre.x, high.y ) ) * ( middle.x * fourth.y );

	const float counted = middle.x * middle.y + ( first.x + fourth.x ) * middle.y + middle.x * ( first.y + fourth.y );

	return saturate( colour / counted ) * input.colour;
}

float4 ps_colour( pixel_t input ) : COLOR0 {
	return input.colour;
}

// the world overlay behind a wall: fills dimmed, edges (uv.y 1, uv.x the
// pixels along them) dimmed and dashed, each dash with a pixel of soft end.
float4 ps_hidden( pixel_t input ) : COLOR0 {
	const float from_middle = abs( frac( input.uv.x / hidden_look.x ) - 0.5f ) * hidden_look.x;
	const float dash        = saturate( hidden_look.y * 0.5f - from_middle + 0.5f );
	const float keep        = lerp( hidden_look.z, hidden_look.w * dash, input.uv.y );

	return input.colour * keep;
}
