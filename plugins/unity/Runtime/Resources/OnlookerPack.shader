// Turns the extra view (colour with alpha) into one video frame, already in
// the layout the core's encoder takes, one byte per pixel
// (onlooker_packed_frame_size in core/include/onlooker/onlooker.h):
//
//   rows 0 to H-1        brightness of the colour, top row first
//   rows H to 2H-1       alpha, as brightness
//   rows 2H to 2.5H-1    colour difference of the colour half, at half size,
//                        blue and red taking turns along the row
//   rows 2.5H to 3H-1    colour difference of the alpha half: none (grey).
//                        When the phone asks for distances (DESIGN.md,
//                        "Depth") the blue of each pair is a distance
//                        instead, as OnlookerDistance.shader made it.
//
// The source holds colour multiplied by alpha, in linear light. The video
// holds the same colour with the sRGB curve, BT.709 weights, video range.
// Checked on a Quest 3 with Vulkan: the phone's picture matches.
Shader "Hidden/Onlooker/Pack"
{
    SubShader
    {
        Cull Off ZWrite Off ZTest Always

        Pass
        {
            HLSLPROGRAM
            #pragma vertex vert
            #pragma fragment frag

            Texture2D _Source;
            Texture2D _Distances;    // half the view's size; used if _HasDistances is 1
            float _HasDistances;
            SamplerState sampler_point_clamp;
            SamplerState sampler_linear_clamp;
            float4 _Size;   // width and height of the view
            float _Flip;    // 1 if the first row in memory is not the top row

            struct Varyings { float4 position : SV_Position; };

            // One triangle that covers the whole target.
            Varyings vert(uint id : SV_VertexID)
            {
                Varyings o;
                float2 corner = float2((id << 1) & 2, id & 2);
                o.position = float4(corner * 2.0 - 1.0, 0.5, 1.0);
                return o;
            }

            float3 VideoCurve(float3 c)
            {
                c = saturate(c);
                return lerp(c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055, step(0.0031308, c));
            }

            float4 frag(Varyings i) : SV_Target
            {
                float w = _Size.x, h = _Size.y;
                float x = floor(i.position.x);
                float row = floor(i.position.y);
                if (_Flip > 0.5) row = 3.0 * h - 1.0 - row;

                float value = 128.0;
                if (row < 2.0 * h)
                {
                    // The view's own rows run bottom to top.
                    float y = row < h ? row : row - h;
                    float4 c = _Source.SampleLevel(sampler_point_clamp, float2((x + 0.5) / w, 1.0 - (y + 0.5) / h), 0);
                    float level = row < h ? dot(VideoCurve(c.rgb), float3(0.2126, 0.7152, 0.0722)) : saturate(c.a);
                    value = 16.0 + 219.0 * level;
                }
                else if (row < 2.5 * h)
                {
                    // One value for each block of two by two pixels.
                    float y = row - 2.0 * h;
                    float pair = floor(x * 0.5);
                    float4 c = _Source.SampleLevel(sampler_linear_clamp, float2((2.0 * pair + 1.0) / w, 1.0 - (2.0 * y + 1.0) / h), 0);
                    float3 e = VideoCurve(c.rgb);
                    float blue = dot(e, float3(-0.1146, -0.3854, 0.5));
                    float red = dot(e, float3(0.5, -0.4542, -0.0458));
                    value = 128.0 + 224.0 * (x - 2.0 * pair < 0.5 ? blue : red);
                }
                else if (_HasDistances > 0.5)
                {
                    float y = row - 2.5 * h;
                    float pair = floor(x * 0.5);
                    if (x - 2.0 * pair < 0.5)
                        value = 255.0 * _Distances.SampleLevel(sampler_point_clamp, float2((2.0 * pair + 1.0) / w, 1.0 - (2.0 * y + 1.0) / h), 0).r;
                }
                return float4(value / 255.0, 0.0, 0.0, 1.0);
            }
            ENDHLSL
        }
    }
}
