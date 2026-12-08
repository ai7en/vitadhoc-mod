/* fx_lcd.inc -- the LCD look: every source pixel is a lit cell with a dark
 * edge one to one and a half output pixels wide (the grid between cells),
 * the picture a little brighter to make up for the light the grid takes.
 * Params switch on: RGB stripes inside the cell (no vertical gap then), an
 * echo of the pixels to the left and above (a slow panel's trail), a paper
 * colour that dark pixels show, and a rounded fade at the screen's edge.
 * Body of the fragment program (fx_common.inc has the dialect). */
   float2 cell = frac(vTexcoord * V_XY(SourceSize));
   float4 c = tex2D(Source, vTexcoord);
   float k = OutScale.z;
   /* the echo: what the pixel to the left and the one above were */
   float4 gl = tex2D(Source, float2(vTexcoord.x - SourceSize.z, vTexcoord.y));
   float4 gu = tex2D(Source, float2(vTexcoord.x, vTexcoord.y - SourceSize.w));
   float gh = 0.22f * Params.y;
   float lr = lerp(c.x, 0.5f * (gl.x + gu.x), gh);
   float lg = lerp(c.y, 0.5f * (gl.y + gu.y), gh);
   float lb = lerp(c.z, 0.5f * (gl.z + gu.z), gh);
   /* the paper: dark pixels show a warm grey-green backing */
   float lum = max(lr, max(lg, lb));
   float pb = 0.12f * Params.w * (1.0f - lum);
   lr = lerp(lr, 0.80f, pb);
   lg = lerp(lg, 0.82f, pb);
   lb = lerp(lb, 0.62f, pb);
   /* the grid: one output pixel is 2 / OutScale in these units */
   float ex = abs(cell.x - 0.5f) * 2.0f;
   float ey = abs(cell.y - 0.5f) * 2.0f;
   float wx = 3.0f / max(OutScale.x, 1.0f);
   float wy = 3.0f / max(OutScale.y, 1.0f);
   float edgex = smoothstep(1.0f - wx, 1.0f, ex);
   float edgey = smoothstep(1.0f - wy, 1.0f, ey);
   float edge = lerp(max(edgex, edgey), edgey, Params.x);
   float m = (1.0f - 0.7f * k * edge) * (1.0f + 0.15f * k);
   /* RGB stripes: red, green, blue thirds of the cell */
   float sx = cell.x * 3.0f;
   float sr = 1.0f - step(1.0f, sx);
   float sg = step(1.0f, sx) * (1.0f - step(2.0f, sx));
   float sb = step(2.0f, sx);
   float ms = 0.5f * Params.x * k;
   float mr = lerp(1.0f - ms, 1.0f, sr) * (1.0f + ms * 0.5f);
   float mg = lerp(1.0f - ms, 1.0f, sg) * (1.0f + ms * 0.5f);
   float mb = lerp(1.0f - ms, 1.0f, sb) * (1.0f + ms * 0.5f);
   /* the edge fade: a rounded shape, dark at the corners */
   float nx = abs(vTexcoord.x - 0.5f) * 2.0f;
   float ny = abs((vTexcoord.y - Frame.x) * Frame.y - 0.5f) * 2.0f;
   float fd = pow(pow(nx, 4.0f) + pow(ny, 4.0f), 0.25f);
   float fade = 1.0f - Params.z * smoothstep(0.80f, 1.15f, fd);
   return float4(lr * m * mr * fade, lg * m * mg * fade, lb * m * mb * fade, 1.0f);
