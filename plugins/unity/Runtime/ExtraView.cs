// The phone's view of the app's content: rendered from the phone's pose with
// a transparent background, packed into one video frame, read back, encoded
// on the headset and sent. Each frame carries the moment its content stands
// for (the display time of the app's frame it was drawn in) and the time of
// the phone pose it was drawn from, so the phone lays it over the camera
// image taken at that moment and turns it by how far the phone turned in
// between (DESIGN.md, "How one frame travels"). Rendering, packing, readback
// and encoding are proven by spikes 1 and 5 (DESIGN.md, "What it does each
// frame"); this is the same sequence on the core's encoder and link.
//
// Threads: rendering and readback on the main thread; the encoder lives on
// a worker thread of its own, which submits frames and sends the packets.

using System;
using System.Collections;
using System.Collections.Concurrent;
using System.Threading;
using Unity.Collections;
using Unity.Collections.LowLevel.Unsafe;
using UnityEngine;
using UnityEngine.Experimental.Rendering;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;

namespace Onlooker
{
    // How much of the work the view does. Always Encode, except in the bench,
    // which measures the cost of each stage against none at all. Readback:
    // rendered, packed and read back, but not given to the encoder.
    internal enum ViewStage { Off, Render, Readback, Encode }

    internal sealed unsafe class ExtraView : IDisposable
    {
        public readonly int Width, Height;

        public ViewStage Stage = ViewStage.Encode;

        // Bench only: render at the set rate from this pose (the wearer's
        // head), whether or not the phone's poses keep coming, so every stage
        // draws the same content at the same rate.
        public Func<Pose> BenchPose;

        // One picture: where to draw it from, and the times it carries.
        public struct Shot
        {
            public double Time;         // phone clock: the moment the frame's content stands for
            public double PoseTime;     // phone clock: when the phone was at the pose
            public double Key;          // phone clock: the phone's key image it is for
            public Vector3 Position;    // Unity's world
            public Quaternion Rotation;
        }

        // After each picture is drawn: on the main thread, in the frame it
        // was drawn.
        public event Action<Shot> FrameRendered;

        readonly Camera cam;
        readonly RenderTexture target, packed;
        readonly Material packMaterial;
        readonly CommandBuffer pack;
        readonly NativeArray<byte>[] frames;
        readonly int frameSize;
        readonly ConcurrentQueue<int> free = new ConcurrentQueue<int>();
        readonly BlockingCollection<(double time, double poseTime, int buffer)> inbox = new BlockingCollection<(double, double, int)>(Tuning.MaxReadbacks);
        readonly Thread worker;
        readonly IntPtr link;
        volatile bool running = true;
        int pending;
        double lastKey;
        float benchRender;

        // Counted for the report. Rendered and lost on the main thread; the
        // rest on the worker.
        public long Rendered, Lost, ReadBack;
        long submitted, refused, sent, sentBytes, leftOut;
        volatile string encoderName = "";
        volatile string encoderError = "";

        public string EncoderName => encoderName;
        public string EncoderError => encoderError;
        public long Submitted => Interlocked.Read(ref submitted);
        public long Refused => Interlocked.Read(ref refused);
        public long Sent => Interlocked.Read(ref sent);
        public long SentBytes => Interlocked.Read(ref sentBytes);
        public long LeftOut => Interlocked.Read(ref leftOut);

        // `intr` is the phone's lens: fx, fy, cx, cy, width, height in pixels.
        public ExtraView(float[] intr, IntPtr link, Camera main)
        {
            this.link = link;
            Width = Tuning.Width & ~1;
            Height = Mathf.RoundToInt(Width * intr[5] / intr[4] / 2f) * 2;
            frameSize = (int)Native.onlooker_packed_frame_size(Width, Height);

            target = new RenderTexture(Width, Height, Tuning.DepthBits, RenderTextureFormat.ARGB32)
            {
                name = "Onlooker View",
                antiAliasing = Tuning.Msaa,
            };
            target.Create();
            packed = new RenderTexture(Width, Height * 3, 0, GraphicsFormat.R8_UNorm) { name = "Onlooker Packed" };
            packed.Create();

            var shader = Resources.Load<Shader>("OnlookerPack");
            packMaterial = new Material(shader);
            packMaterial.SetTexture("_Source", target);
            packMaterial.SetVector("_Size", new Vector4(Width, Height, 0f, 0f));
            packMaterial.SetFloat("_Flip", 0f);   // right on Vulkan (spike 5); not checked on OpenGL ES
            pack = new CommandBuffer { name = "Onlooker Pack" };
            pack.SetRenderTarget(packed);
            pack.DrawProcedural(Matrix4x4.identity, packMaterial, 0, MeshTopology.Triangles, 3);

            frames = new NativeArray<byte>[Tuning.ReadbackBuffers];
            for (int i = 0; i < frames.Length; i++)
            {
                frames[i] = new NativeArray<byte>(frameSize, Allocator.Persistent);
                free.Enqueue(i);
            }

            // A plain camera, not stereo, drawing what the wearer's camera
            // draws, over a transparent background. Post-processing off: with
            // it on, URP drops the alpha (spike 1). HDR off: the target is 8
            // bits a channel, and with HDR on URP draws into its own HDR
            // buffer first, which by default has no alpha channel.
            var go = new GameObject("Onlooker Camera") { hideFlags = HideFlags.HideInHierarchy };
            UnityEngine.Object.DontDestroyOnLoad(go);
            cam = go.AddComponent<Camera>();
            cam.stereoTargetEye = StereoTargetEyeMask.None;
            cam.clearFlags = CameraClearFlags.SolidColor;
            cam.backgroundColor = new Color(0f, 0f, 0f, 0f);
            cam.allowHDR = false;
            cam.nearClipPlane = main != null ? main.nearClipPlane : 0.05f;
            cam.farClipPlane = main != null ? main.farClipPlane : 30f;
            cam.cullingMask = main != null ? main.cullingMask : ~0;
            cam.targetTexture = target;
            cam.enabled = false;
            var data = cam.GetUniversalAdditionalCameraData();
            data.allowXRRendering = false;
            data.renderPostProcessing = false;
            SetProjection(intr);

            worker = new Thread(EncodeLoop) { IsBackground = true, Name = "Onlooker encoder" };
            worker.Start();
            Log.Info($"picture {Width}x{Height} at {Tuning.Fps} a second, {Tuning.VideoCodec} at {Tuning.Bitrate / 1000000} Mbit/s, " +
                     $"{SystemInfo.graphicsDeviceType}, {Pipeline()}");
        }

        // The app's render pipeline, for the log. URP is the one the first
        // release supports (DESIGN.md, "Not proven", item 6).
        static string Pipeline()
        {
            var asset = GraphicsSettings.currentRenderPipeline;
            if (asset == null) return "built-in pipeline";
            return asset is UniversalRenderPipelineAsset urp ? $"URP ({urp.name}, HDR {(urp.supportsHDR ? "on" : "off")})" : asset.GetType().Name;
        }

        // The phone's lens as a projection (DESIGN.md, "What it does each frame").
        void SetProjection(float[] k)
        {
            float fx = k[0], fy = k[1], cx = k[2], cy = k[3], w = k[4], h = k[5];
            float n = cam.nearClipPlane, f = cam.farClipPlane;
            var m = Matrix4x4.zero;
            m[0, 0] = 2f * fx / w;
            m[0, 2] = 1f - 2f * cx / w;
            m[1, 1] = 2f * fy / h;
            m[1, 2] = 2f * cy / h - 1f;
            m[2, 2] = -(f + n) / (f - n);
            m[2, 3] = -2f * f * n / (f - n);
            m[3, 2] = -1f;
            cam.projectionMatrix = m;
        }

        // Whether the app's frame now being built is one to draw the phone's
        // view in, and from where: `afterKey` is the key image of the picture
        // drawn last. The core decides (onlooker_aligner_picture): one
        // picture for each of the phone's key images, in the frame whose
        // moment is nearest to it.
        public delegate bool NextShot(double afterKey, out Shot shot);

        // Runs as a coroutine on the session's object: asks in every frame
        // of the app whether this is one to draw in, and draws only while
        // the phone is taking video.
        public IEnumerator Render(NextShot next, Func<bool> sending)
        {
            var endOfFrame = new WaitForEndOfFrame();
            while (running)
            {
                yield return null;
                if (Stage == ViewStage.Off) continue;
                bool encode = Stage == ViewStage.Encode;
                bool readback = Stage >= ViewStage.Readback;
                if (readback && (!sending() || pending >= Tuning.MaxReadbacks)) continue;
                bool bench = BenchPose != null;
                if (!next(lastKey, out var shot))
                {
                    // The bench goes on at the set rate if the phone's poses
                    // have stopped.
                    if (!bench || lastKey <= 0 || Time.unscaledTime < benchRender) continue;
                    shot.Key = shot.Time = shot.PoseTime = lastKey + 1.0 / Tuning.Fps;
                }
                lastKey = shot.Key;
                benchRender = Time.unscaledTime + 1.5f / Tuning.Fps;
                if (bench)
                {
                    var head = BenchPose();
                    shot.Position = head.position;
                    shot.Rotation = head.rotation;
                }
                double time = shot.Time, poseTime = shot.PoseTime;

                cam.transform.SetPositionAndRotation(shot.Position, shot.Rotation);
                cam.enabled = true;
                yield return endOfFrame;
                cam.enabled = false;
                Rendered++;
                FrameRendered?.Invoke(shot);
                if (!readback) continue;

                if (!free.TryDequeue(out int buffer))
                {
                    Lost++;
                    continue;
                }
                Graphics.ExecuteCommandBuffer(pack);
                pending++;
                var array = frames[buffer];
                AsyncGPUReadback.RequestIntoNativeArray(ref array, packed, 0, GraphicsFormat.R8_UNorm, request =>
                {
                    pending--;
                    if (!encode && !request.hasError)
                    {
                        ReadBack++;
                        free.Enqueue(buffer);
                    }
                    else if (request.hasError || !running || !inbox.TryAdd((time, poseTime, buffer)))
                    {
                        free.Enqueue(buffer);
                        Lost++;
                    }
                });
            }
        }

        // The worker: owns the encoder. A new video connection to the phone
        // gets a new encoder, so the phone's decoder starts from the stream's
        // settings and a key frame.
        void EncodeLoop()
        {
            IntPtr encoder = IntPtr.Zero;
            ulong connection = 0;
            var message = new byte[256];
            try
            {
                while (running)
                {
                    HeadsetLinkState s;
                    Native.onlooker_headset_link_get_state(link, &s);
                    if (encoder != IntPtr.Zero && s.video_connections != connection)
                    {
                        Native.onlooker_encoder_destroy(encoder);
                        encoder = IntPtr.Zero;
                    }
                    if (encoder == IntPtr.Zero && s.video_open != 0)
                    {
                        var settings = new EncoderSettings
                        {
                            codec = (int)Tuning.VideoCodec, width = Width, height = Height, fps = Tuning.Fps, bitrate = Tuning.Bitrate,
                        };
                        IntPtr made;
                        Status status;
                        fixed (byte* m = message)
                            status = Native.onlooker_encoder_create(&settings, &made, m, (UIntPtr)message.Length);
                        if (status != Status.Ok)
                        {
                            fixed (byte* m = message) encoderError = $"{status}: {Native.Text(m, message.Length)}";
                            Log.Error("no encoder: " + encoderError);
                            Thread.Sleep(1000);
                            continue;
                        }
                        encoder = made;
                        connection = s.video_connections;
                        EncoderInfo info;
                        Native.onlooker_encoder_get_info(encoder, &info);
                        encoderName = Native.Text(info.name, 128);
                        Log.Info($"encoder {encoderName}, stride {info.luma_stride}, {info.luma_rows} rows, " +
                                 $"{(info.full_settings != 0 ? "all settings taken" : "plain settings only")}");
                    }

                    if (inbox.TryTake(out var frame, 10))
                    {
                        if (encoder != IntPtr.Zero)
                        {
                            var data = (byte*)NativeArrayUnsafeUtility.GetUnsafeReadOnlyPtr(frames[frame.buffer]);
                            var status = Native.onlooker_encoder_submit(encoder, data, (UIntPtr)frameSize, frame.time, frame.poseTime);
                            if (status == Status.Ok) Interlocked.Increment(ref submitted);
                            else if (status == Status.NoResult) Interlocked.Increment(ref refused);
                            else
                            {
                                Log.Error($"the encoder broke ({status}); starting a new one");
                                Native.onlooker_encoder_destroy(encoder);
                                encoder = IntPtr.Zero;
                            }
                        }
                        free.Enqueue(frame.buffer);
                    }

                    if (encoder == IntPtr.Zero) continue;
                    byte* packet;
                    UIntPtr size;
                    while (Native.onlooker_encoder_next_packet(encoder, 0, &packet, &size) == Status.Ok)
                    {
                        if (Native.onlooker_headset_link_send_video(link, packet, size) == Status.Ok)
                        {
                            Interlocked.Increment(ref sent);
                            Interlocked.Add(ref sentBytes, (long)size);
                        }
                        else Interlocked.Increment(ref leftOut);
                    }
                }
            }
            catch (Exception e)
            {
                Log.Error("encoder thread stopped: " + e);
            }
            finally
            {
                if (encoder != IntPtr.Zero) Native.onlooker_encoder_destroy(encoder);
            }
        }

        public void Dispose()
        {
            running = false;
            worker.Join(1500);
            AsyncGPUReadback.WaitAllRequests();
            foreach (var f in frames)
                if (f.IsCreated) f.Dispose();
            if (cam != null) UnityEngine.Object.Destroy(cam.gameObject);
            target.Release();
            packed.Release();
            pack.Release();
            UnityEngine.Object.Destroy(packMaterial);
        }
    }
}
