// The startup film's shaders. The bytecode in splash_shaders.h is built from this file:
//   fxc /nologo /O3 /T vs_4_0 /E vs_main /Vn splash_vertex_shader /Fh vs.h splash.hlsl
//   fxc /nologo /O3 /T ps_4_0 /E ps_main /Vn splash_pixel_shader /Fh ps.h splash.hlsl
// A picture is 1920 x 1080. Below it are another 960 x 540 that say where one sees through the film: white is what lies
// behind its window.
Texture2D< float >  luma : register( t0 );
Texture2D< float2 > chroma : register( t1 );
SamplerState        smooth_sampler : register( s0 );

cbuffer picture : register( b0 ) {
	float  shown;      // 0 to 1: the whole film fades in and out
	float  with_hole;  // 1 where the film can have a hole
	float2 corner;     // the picture's, in the window
	float  scale;      // the picture's
};

static const float2 picture_size = float2( 1920, 1080 );
static const float2 stored_size  = float2( 1920, 1620 );

// one triangle over the whole target.
float4 vs_main( uint vertex : SV_VertexID ) : SV_Position {
	const float2 place = float2( ( vertex << 1 ) & 2, vertex & 2 );
	return float4( place * float2( 2, -2 ) + float2( -1, 1 ), 0, 1 );
}

// the brightness at a place in the picture: a cubic curve over 4 x 4 pixels that keeps edges sharp on a larger screen,
// where the sampler's straight line blurs them. the middle of a pixel gives that pixel as it is. the 4 corners count for
// next to nothing, so they aren't read.
float sharp_luma( float2 place ) {
	const float2 along = frac( place - 0.5 );
	const float2 pixel = place - along;

	// how much each of the 4 pixels in a direction counts. the outer two take away.
	const float2 left   = 1 - along;
	const float2 first  = -along * left * left;
	const float2 fourth = -along * along * left;
	const float2 middle = 1 - first - fourth;
	const float2 third  = along * along * ( 3 - 2 * along ) - first;

	// what is stored below the picture isn't read.
	const float2 last   = picture_size - 0.5;
	const float2 low    = ( pixel - 1 ) / stored_size;
	const float2 centre = min( pixel + third / middle, last ) / stored_size;
	const float2 high   = min( pixel + 2, last ) / stored_size;

	float light = luma.Sample( smooth_sampler, centre ) * ( middle.x * middle.y );
	light += luma.Sample( smooth_sampler, float2( low.x, centre.y ) ) * ( first.x * middle.y );
	light += luma.Sample( smooth_sampler, float2( high.x, centre.y ) ) * ( fourth.x * middle.y );
	light += luma.Sample( smooth_sampler, float2( centre.x, low.y ) ) * ( middle.x * first.y );
	light += luma.Sample( smooth_sampler, float2( centre.x, high.y ) ) * ( middle.x * fourth.y );

	const float counted = middle.x * middle.y + ( first.x + fourth.x ) * middle.y + middle.x * ( first.y + fourth.y );

	return light / counted;
}

float4 ps_main( float4 position : SV_Position ) : SV_Target {
	const float2 pixel = ( position.xy - corner ) / scale;

	// BT.709 in the range a film uses, to RGB.
	const float  y      = ( sharp_luma( pixel ) * 255 - 16 ) / 219;
	const float2 at     = float2( pixel.x, min( pixel.y, picture_size.y - 1 ) ) / stored_size;
	const float2 uv     = ( chroma.Sample( smooth_sampler, at ) * 255 - 128 ) / 224;
	float3       colour = y + float3( 1.5748 * uv.y, -0.1873 * uv.x - 0.4681 * uv.y, 1.8556 * uv.x );

	// eight bits show steps in a dark even place: a little noise hides them.
	const float noise = frac( 52.9829189 * frac( dot( position.xy, float2( 0.06711056, 0.00583715 ) ) ) );
	colour            = saturate( colour + ( noise - 0.5 ) / 255 );

	// where one sees through. its first and last steps are noise of the encoder.
	const float2 hole_pixel = clamp( pixel / 2, 0.5, float2( 959.5, 539.5 ) ) + float2( 0, picture_size.y );
	const float  stored     = ( luma.Sample( smooth_sampler, hole_pixel / stored_size ) * 255 - 16 ) / 219;
	const float  hole       = with_hole * saturate( stored * 1.03 - 0.015 );

	// what is behind the window shows as much as the hole is open, and the film's light goes on top of it.
	return float4( colour, 1 - hole ) * shown;
}
