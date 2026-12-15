// A see-through sheet that writes depth, as Meta's drawn hands do
// (Interaction SDK's OculusHand shader: the Transparent queue, with a pass
// that writes depth; read 2026-12-14). In the test scene to show that a
// picture's distances are the solid content's alone (PROTOCOL.md,
// "Distances"). One pass, so URP draws it too. The test app's content,
// not Onlooker's.
Shader "TestApp/Veil"
{
    SubShader
    {
        Tags { "RenderType" = "Transparent" "Queue" = "Transparent" }
        Pass
        {
            ZWrite On
            Blend SrcAlpha OneMinusSrcAlpha, One OneMinusSrcAlpha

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

            fixed4 frag(v2f i) : SV_Target { return fixed4(1, 1, 1, 0.35); }
            ENDCG
        }
    }
}
