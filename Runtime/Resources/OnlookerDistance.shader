// The depth experiment (DESIGN.md, "Depth"): turns the extra view's depth
// into distances the video can carry. One value for each two by two pixels
// of the view: how far the nearest thing drawn there is from the lens,
// along the way the lens looks, as a video level over 255. The levels are
// the core's (onlooker_depth_level in core/include/onlooker/onlooker.h),
// handed in; nothing here knows the range.
Shader "Hidden/Onlooker/Distance"
{
    SubShader
    {
        Cull Off ZWrite Off ZTest Always

        Pass
        {
            HLSLPROGRAM
            #pragma vertex vert
            #pragma fragment frag
            #pragma multi_compile_local _ ONLOOKER_DEPTH_MS

            #if defined(ONLOOKER_DEPTH_MS)
            Texture2DMS<float> _Depth;
            #else
            Texture2D<float> _Depth;
            #endif
            float4 _Out;      // width and height of the target
            float4 _Planes;   // near and far plane in metres; 1 if depth 1 is the near plane
            float4 _Levels;   // the level at 0 m, levels a metre, the far level

            struct Varyings { float4 position : SV_Position; };

            // One triangle that covers the whole target.
            Varyings vert(uint id : SV_VertexID)
            {
                Varyings o;
                float2 corner = float2((id << 1) & 2, id & 2);
                o.position = float4(corner * 2.0 - 1.0, 0.5, 1.0);
                return o;
            }

            // Metres from the lens, or a negative number where nothing was drawn.
            float Metres(int2 pixel)
            {
                #if defined(ONLOOKER_DEPTH_MS)
                float d = _Depth.Load(pixel, 0);
                #else
                float d = _Depth.Load(int3(pixel, 0));
                #endif
                float near = _Planes.x, far = _Planes.y;
                if (_Planes.z > 0.5) d = 1.0 - d;   // now 0 at the near plane, 1 at the far one
                if (d >= 1.0) return -1.0;
                return near * far / (far - d * (far - near));
            }

            float4 frag(Varyings i) : SV_Target
            {
                uint width, height, samples;
                #if defined(ONLOOKER_DEPTH_MS)
                _Depth.GetDimensions(width, height, samples);
                #else
                _Depth.GetDimensions(width, height);
                #endif
                // The depth's pixels under this one: two by two when the
                // depth is the view's size.
                float2 scale = float2(width, height) / _Out.xy;
                int2 first = int2(floor(i.position.xy) * scale);
                int2 last = int2(width, height) - 1;
                float nearest = -1.0;
                for (int dy = 0; dy < 2; dy++)
                    for (int dx = 0; dx < 2; dx++)
                    {
                        float m = Metres(min(first + int2(dx, dy), last));
                        if (m >= 0.0 && (nearest < 0.0 || m < nearest)) nearest = m;
                    }
                float level = nearest < 0.0 ? _Levels.z : clamp(_Levels.x + _Levels.y * nearest, _Levels.x, _Levels.z);
                return float4(level / 255.0, 0.0, 0.0, 1.0);
            }
            ENDHLSL
        }
    }
}
