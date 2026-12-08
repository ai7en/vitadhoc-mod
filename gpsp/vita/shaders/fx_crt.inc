/* fx_crt.inc -- the CRT look: scanlines whose beam widens with brightness,
 * a horizontal softening toward the neighbouring pixel, and an RGB aperture
 * mask three output pixels wide.  The beam is worked out in linear light
 * (gamma 2.2) and written back.  Params switch on: dither merge (the two
 * neighbours blended in, which turns the alternating columns of Mega Drive
 * games into the colour they stand for) and the rounded fade at the
 * screen's edge.  Body of the fragment program (fx_common.inc has the
 * dialect). */
   float2 cell = frac(vTexcoord * V_XY(SourceSize));
   float k = OutScale.z;
   float4 c0 = tex2D(Source, vTexcoord);
   float4 cl = tex2D(Source, float2(vTexcoord.x - SourceSize.z, vTexcoord.y));
   float4 cn = tex2D(Source, float2(vTexcoord.x + SourceSize.z, vTexcoord.y));
   /* the neighbour the pixel's centre leans toward */
   float4 c1 = cl;
   float side = step(0.5f, cell.x);
   c1 = float4(lerp(cl.x, cn.x, side), lerp(cl.y, cn.y, side),
               lerp(cl.z, cn.z, side), 1.0f);
   float wmix = smoothstep(0.15f, 0.5f, abs(cell.x - 0.5f)) * 0.5f;
   float dm = 0.5f * Params.w;
   float r0 = lerp(c0.x, 0.5f * (cl.x + cn.x), dm);
   float g0 = lerp(c0.y, 0.5f * (cl.y + cn.y), dm);
   float b0 = lerp(c0.z, 0.5f * (cl.z + cn.z), dm);
   float r = pow(lerp(r0, c1.x, wmix), 2.2f);
   float g = pow(lerp(g0, c1.y, wmix), 2.2f);
   float b = pow(lerp(b0, c1.z, wmix), 2.2f);
   float lum = max(r, max(g, b));
   float dy = cell.y - 0.5f;
   float beam = exp(-lerp(16.0f, 5.0f, lum) * dy * dy);
   beam = lerp(1.0f, beam, k) * (1.0f + 0.25f * k * (1.0f - lum));
   /* the aperture mask: red, green, blue columns across three output pixels */
   float ph = frac(vTexcoord.x * SourceSize.x * OutScale.x / 3.0f) * 3.0f;
   float ms = 0.3f * k;
   float sr = 1.0f - step(1.0f, ph);
   float sg = step(1.0f, ph) * (1.0f - step(2.0f, ph));
   float sb = step(2.0f, ph);
   float mr = lerp(1.0f - ms, 1.0f, sr) * (1.0f + ms * 0.4f);
   float mg = lerp(1.0f - ms, 1.0f, sg) * (1.0f + ms * 0.4f);
   float mb = lerp(1.0f - ms, 1.0f, sb) * (1.0f + ms * 0.4f);
   /* the edge fade: a rounded shape, dark at the corners */
   float nx = abs(vTexcoord.x - 0.5f) * 2.0f;
   float ny = abs((vTexcoord.y - Frame.x) * Frame.y - 0.5f) * 2.0f;
   float fd = pow(pow(nx, 4.0f) + pow(ny, 4.0f), 0.25f);
   float fade = 1.0f - Params.z * smoothstep(0.80f, 1.15f, fd);
   float gam = 1.0f / 2.2f;
   return float4(pow(r * beam * mr * fade, gam), pow(g * beam * mg * fade, gam),
                 pow(b * beam * mb * fade, gam), 1.0f);
