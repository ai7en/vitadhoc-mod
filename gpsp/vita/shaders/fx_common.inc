/* fx_common.inc -- the GPU looks (video_vita.c, gx_draw): the dialect the
 * programs are written in.  The text is original to Retro Adhoc (MIT, like
 * the rest of the main app's own code); it is not derived from any other
 * shader.
 *
 * One small dialect that is valid Cg (the Vita compiles it at run time:
 * vback_vita2d.c, g_prelude_cg) and valid C++ (the host twin runs it per
 * pixel: vback_soft_prog.cpp, the same text).  The dialect: float, float2,
 * float3, float4 and their constructors; .x .y .z .w; V_XY / V_ZW for
 * swizzles; tex2D (point sampling, clamped); frac, floor, lerp, step,
 * smoothstep, sign, abs, min, max, exp, pow on scalars; float literals with
 * an f.  Every program has the same inputs:
 *
 *   float2 vTexcoord      this output pixel's place in Source, 0..1
 *   sampler2D Source      the game's picture, point sampled
 *   float4 SourceSize     width, height, 1/width, 1/height of Source
 *   float4 OutScale       xy: output pixels per source pixel; z: strength
 *                         (0..1)
 *   float4 Params         the look's switches: x RGB sub-pixel stripes
 *                         (LCD) / 0; y ghost echo (LCD); z edge fade
 *                         strength; w paper background (LCD) or dither
 *                         merge (CRT)
 *   float4 Frame          x: the picture's first row / height; y: height /
 *                         rows drawn -- with vTexcoord.x, the place on the
 *                         screen, 0..1 both ways
 */
