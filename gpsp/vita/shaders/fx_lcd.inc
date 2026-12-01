/* fx_lcd.inc -- the LCD look: every source pixel is a lit cell with a dark
 * edge one to one and a half output pixels wide (the grid between cells),
 * the picture a little brighter to make up for the light the grid takes.
 * Body of the fragment program (fx_common.inc has the dialect). */
   float2 cell = frac(vTexcoord * V_XY(SourceSize));
   float4 c = tex2D(Source, vTexcoord);
   float ex = abs(cell.x - 0.5f) * 2.0f;
   float ey = abs(cell.y - 0.5f) * 2.0f;
   /* one output pixel is 2 / OutScale in these units (the cell's half is 1) */
   float wx = 3.0f / max(OutScale.x, 1.0f);
   float wy = 3.0f / max(OutScale.y, 1.0f);
   float edge = max(smoothstep(1.0f - wx, 1.0f, ex), smoothstep(1.0f - wy, 1.0f, ey));
   float k = OutScale.z;
   float m = (1.0f - 0.7f * k * edge) * (1.0f + 0.15f * k);
   return float4(c.x * m, c.y * m, c.z * m, 1.0f);
