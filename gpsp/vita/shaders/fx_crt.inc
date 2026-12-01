/* fx_crt.inc -- the CRT look: scanlines whose beam widens with brightness,
 * a horizontal softening toward the neighbouring pixel, and an RGB aperture
 * mask three output pixels wide.  The beam is worked out in linear light
 * (gamma 2.2) and written back.  Body of the fragment program
 * (fx_common.inc has the dialect). */
   float2 cell = frac(vTexcoord * V_XY(SourceSize));
   float k = OutScale.z;
   float4 c0 = tex2D(Source, vTexcoord);
   float side = sign(cell.x - 0.5f);
   float4 c1 = tex2D(Source, float2(vTexcoord.x + side * SourceSize.z, vTexcoord.y));
   float wmix = smoothstep(0.15f, 0.5f, abs(cell.x - 0.5f)) * 0.5f;
   float r = pow(lerp(c0.x, c1.x, wmix), 2.2f);
   float g = pow(lerp(c0.y, c1.y, wmix), 2.2f);
   float b = pow(lerp(c0.z, c1.z, wmix), 2.2f);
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
   float gam = 1.0f / 2.2f;
   return float4(pow(r * beam * mr, gam), pow(g * beam * mg, gam),
                 pow(b * beam * mb, gam), 1.0f);
