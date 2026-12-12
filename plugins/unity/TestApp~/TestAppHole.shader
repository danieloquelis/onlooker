// A hole that shows passthrough, as Meta's "Passthrough Window Tutorial"
// makes one (checked 2026-12-12): it writes nothing but zero, colour and
// alpha, so the room shows through wherever it is drawn. Built-in shader
// code; URP draws it too, as a pass with no LightMode tag. The test app's
// content, not Onlooker's.
Shader "TestApp/PassthroughHole"
{
    SubShader
    {
        Tags { "RenderType" = "Opaque" }
        Pass
        {
            BlendOp RevSub
            Blend One Zero, Zero Zero

            CGPROGRAM
            #pragma vertex vert
            #pragma fragment frag
            #include "UnityCG.cginc"

            struct appdata { float4 vertex : POSITION; UNITY_VERTEX_INPUT_INSTANCE_ID };
            struct v2f { float4 vertex : SV_POSITION; UNITY_VERTEX_OUTPUT_STEREO };

            v2f vert(appdata v)
            {
                v2f o;
                UNITY_SETUP_INSTANCE_ID(v);
                UNITY_INITIALIZE_OUTPUT(v2f, o);
                UNITY_INITIALIZE_VERTEX_OUTPUT_STEREO(o);
                o.vertex = UnityObjectToClipPos(v.vertex);
                return o;
            }

            fixed4 frag(v2f i) : SV_Target { return 0; }
            ENDCG
        }
    }
}
