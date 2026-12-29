// The display adjustments' final pass (platform/display_adjustments.h). The
// bytecode in platform/monitor_gamma_shader.h is built from this file:
//   fxc /nologo /T ps_2_0 /E main /Vn monitor_gamma_shader /Fh ps.h monitor_gamma.hlsl
// DXVK applies D3D9's hardware gamma ramp only to a fullscreen swap chain, so
// in a window this tiny final pass reproduces Source's monitor-gamma curve on
// the completed back buffer and applies Quake-style p2sr_intensity brightness
// scaling.
sampler2D frame_sampler : register( s0 );

// x stores mat_monitorgamma / Source's neutral 2.2 reference.
// y stores p2sr_intensity, a linear RGB multiplier applied before the curve.
float4 gamma_curve : register( c0 );

float4 main( float2 texture_coordinate : TEXCOORD0 ) : COLOR0 {
	float4 color = tex2D( frame_sampler, texture_coordinate );
	color.rgb    = pow( saturate( color.rgb * gamma_curve.y ), gamma_curve.xxx );
	return color;
}
