// The test app's colour effect, drawn over the whole picture by a URP
// full-screen pass (TestAppSetup.UseUrp). Takes away some green and blue,
// so a white object comes out pink, and keeps alpha. The test app's
// content, not Onlooker's.
Shader "TestApp/Tint"
{
    SubShader
    {
        Tags { "RenderPipeline" = "UniversalPipeline" }
        ZWrite Off ZTest Always Cull Off
        Pass
        {
            Name "Tint"
            HLSLPROGRAM
            #pragma vertex Vert
            #pragma fragment Frag
            #include "Packages/com.unity.render-pipelines.universal/ShaderLibrary/Core.hlsl"
            #include "Packages/com.unity.render-pipelines.core/Runtime/Utilities/Blit.hlsl"

            half4 Frag(Varyings input) : SV_Target
            {
                UNITY_SETUP_STEREO_EYE_INDEX_POST_VERTEX(input);
                half4 c = SAMPLE_TEXTURE2D_X(_BlitTexture, sampler_LinearClamp, input.texcoord);
                return half4(c.rgb * half3(1.0, 0.55, 0.65), c.a);
            }
            ENDHLSL
        }
    }
}
