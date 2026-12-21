// The phone's view of the app's content: rendered from the phone's pose with
// a transparent background, packed into one video frame, read back, encoded
// on the headset and sent. Each frame carries the moment its content stands
// for (the display time of the app's frame it was drawn in) and the time of
// the phone pose it was drawn from, so the phone lays it over the camera
// image taken at that moment and turns it by how far the phone turned in
// between (DESIGN.md, "How one frame travels"; the details of rendering,
// packing, readback and encoding are under "What it does each frame").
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
using UnityEngine.Rendering.RenderGraphModule;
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
        // The phone asked to be told where the wearer's head is (TellWearer),
        // and the head: the app's main camera. Main thread.
        bool tellWearer;
        readonly Transform wearer;
        readonly RenderTexture target, packed;
        readonly Material packMaterial;
        readonly CommandBuffer pack;
        // The distances a picture can carry (PROTOCOL.md, "Distances"), from
        // the view's own depth: in URP by a pass of the package's on its
        // camera, which asks URP for the depth; in the built-in pipeline
        // from the target's depth buffer. Made the first time a phone asks.
        RenderTexture distanceTexture;
        Material distanceMaterial;
        CommandBuffer distanceDraw;   // built-in pipeline
        DistancePass distancePass;    // URP
        bool distancesOn;             // main thread
        DrawnHands hands;             // made with the camera
        volatile bool encodeDistances;   // what the next encoder's packets say of their frames
        readonly NativeArray<byte>[] frames;
        readonly int frameSize;
        readonly ConcurrentQueue<int> free = new ConcurrentQueue<int>();
        readonly BlockingCollection<(double time, double poseTime, int buffer, bool distances)> inbox =
            new BlockingCollection<(double, double, int, bool)>(Tuning.MaxReadbacks);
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
            wearer = main != null ? main.transform : null;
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
            packMaterial.SetFloat("_Flip", 0f);   // right on Vulkan (Quest 3); not checked on OpenGL ES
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
            // it on, URP drops the alpha. HDR off: the target is 8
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
            hands = new DrawnHands(cam);
            var data = cam.GetUniversalAdditionalCameraData();
            data.allowXRRendering = false;
            data.renderPostProcessing = false;
            SetProjection(intr);

            worker = new Thread(EncodeLoop) { IsBackground = true, Name = "Onlooker encoder" };
            worker.Start();
            Log.Info($"picture {Width}x{Height} at {Tuning.Fps} a second, {Tuning.VideoCodec} at {Tuning.Bitrate / 1000000} Mbit/s, " +
                     $"{SystemInfo.graphicsDeviceType}, {Pipeline()}");
        }

        // Whether the pictures go without the hands the headset draws for
        // the wearer (PROTOCOL.md, `noh`). The phone asks, and may change
        // its mind. Main thread.
        public void LeaveOutHands(bool on) => hands.LeaveOut(on);

        // The phone's word on wearer packets (`wr` in its `info`): with each
        // picture drawn from now on, it is told where the wearer's head is.
        // Main thread.
        public void TellWearer(bool on)
        {
            if (on == tellWearer) return;
            tellWearer = on;
            if (!on) Log.Info("the wearer's place: no longer sent");
            else if (wearer != null) Log.Info("the wearer's place: sent with each picture");
            else Log.Warning("the wearer's place: asked for, but the app has no main camera to take it from");
        }

        // Whether the pictures carry how far their content is from the
        // phone's lens. The phone asks (its `info`), and may change its
        // mind. Main thread.
        public void SetDistances(bool on)
        {
            if (on == distancesOn) return;
            distancesOn = on;
            bool urp = GraphicsSettings.currentRenderPipeline is UniversalRenderPipelineAsset;
            if (on && distanceTexture == null) MakeDistances(urp);
            packMaterial.SetFloat("_HasDistances", on ? 1f : 0f);
            if (urp)
            {
                RenderPipelineManager.beginCameraRendering -= AddDistancePass;
                if (on) RenderPipelineManager.beginCameraRendering += AddDistancePass;
            }
            else
            {
                cam.RemoveCommandBuffer(DistancesAt, distanceDraw);
                if (on) cam.AddCommandBuffer(DistancesAt, distanceDraw);
            }
            if (!on) Log.Info("distances off");
        }

        // Built-in pipeline: the distances are read once the solid content
        // is drawn and before the see-through content (PROTOCOL.md,
        // "Distances").
        const CameraEvent DistancesAt = CameraEvent.BeforeForwardAlpha;

        void MakeDistances(bool urp)
        {
            distanceTexture = new RenderTexture(Width / 2, Height / 2, 0, GraphicsFormat.R8_UNorm)
            {
                name = "Onlooker Distances",
                filterMode = FilterMode.Point,
            };
            distanceTexture.Create();
            distanceMaterial = new Material(Resources.Load<Shader>("OnlookerDistance"));
            distanceMaterial.SetVector("_Out", new Vector4(Width / 2, Height / 2, 0f, 0f));
            distanceMaterial.SetVector("_Planes", new Vector4(cam.nearClipPlane, cam.farClipPlane, SystemInfo.usesReversedZBuffer ? 1f : 0f, 0f));
            // The levels are the core's: at 0 m, a metre's worth, and the far one.
            float zero = Native.onlooker_depth_level(0f), range = Native.onlooker_depth_range();
            float far = Native.onlooker_depth_level(range);
            distanceMaterial.SetVector("_Levels", new Vector4(zero, (far - zero) / range, far, 0f));
            packMaterial.SetTexture("_Distances", distanceTexture);

            string how;
            if (urp)
            {
                distancePass = new DistancePass(distanceMaterial, distanceTexture);
                how = "a pass on the view's camera, before the see-through content";
            }
            else
            {
                // The target's own depth, part-way through the view: the
                // camera runs this between its solid and its see-through
                // content, then goes on drawing into the target. The depth
                // has several samples a pixel; the graphics driver brings
                // them down to one (Quest 3, Vulkan: it does, DESIGN.md,
                // "Depth").
                distanceMaterial.SetTexture("_Depth", target, RenderTextureSubElement.Depth);
                how = "the target's depth, before the see-through content";
                distanceDraw = new CommandBuffer { name = "Onlooker Distances" };
                distanceDraw.SetRenderTarget(distanceTexture);
                distanceDraw.DrawProcedural(Matrix4x4.identity, distanceMaterial, 0, MeshTopology.Triangles, 3);
                distanceDraw.SetRenderTarget(BuiltinRenderTextureType.CameraTarget);
            }
            Log.Info($"distances on: from {how}; {Width / 2}x{Height / 2}, up to {range:F1} m; " +
                     $"depth of {Tuning.Msaa} samples brought down to one by the driver: {(SystemInfo.supportsMultisampleResolveDepth ? "yes" : "no")}; " +
                     $"depth 1 is the {(SystemInfo.usesReversedZBuffer ? "near" : "far")} plane");
        }

        void AddDistancePass(ScriptableRenderContext context, Camera camera)
        {
            if (camera == cam) camera.GetUniversalAdditionalCameraData().scriptableRenderer.EnqueuePass(distancePass);
        }

        // The app's render pipeline, for the log. URP is the one the first
        // release supports (DESIGN.md, "In someone else's app").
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
                if (tellWearer && readback) SendWearer(time);
                hands.Look();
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
                bool withDistances = distancesOn;
                encodeDistances = withDistances;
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
                    else if (request.hasError || !running || !inbox.TryAdd((time, poseTime, buffer, withDistances)))
                    {
                        free.Enqueue(buffer);
                        Lost++;
                    }
                });
            }
        }

        // Tells the phone where the wearer's head is for the picture stamped
        // `time` (PROTOCOL.md, "The wearer's place"): in the frame of the
        // phone's camera, which is this camera's with z the other way
        // (PROTOCOL.md, "Coordinates"), metres. A phone with no depth sensor
        // takes its people to stand that far.
        //
        // Called as the picture is drawn, so it reaches the phone before the
        // picture, which goes through the encoder. The link leaves it out
        // when there is no connection. Main thread.
        void SendWearer(double time)
        {
            if (wearer == null) return;
            Vector3 at = cam.transform.InverseTransformPoint(wearer.position);
            Wearer w;
            w.timestamp = time;
            w.head[0] = at.x;
            w.head[1] = at.y;
            w.head[2] = -at.z;
            Native.onlooker_headset_link_send_wearer(link, &w);
        }

        // The worker: owns the encoder. A new video connection to the phone
        // gets a new encoder, so the phone's decoder starts from the stream's
        // settings and a key frame.
        void EncodeLoop()
        {
            IntPtr encoder = IntPtr.Zero;
            ulong connection = 0;
            bool encoderDistances = false;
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
                        encoderDistances = encodeDistances;
                        var settings = new EncoderSettings
                        {
                            codec = (int)Tuning.VideoCodec, width = Width, height = Height, fps = Tuning.Fps, bitrate = Tuning.Bitrate,
                            distances = encoderDistances ? 1 : 0,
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
                                 $"{(info.full_settings != 0 ? "all settings taken" : "plain settings only")}" +
                                 (encoderDistances ? ", frames with distances" : ""));
                    }

                    if (inbox.TryTake(out var frame, 10))
                    {
                        // Every packet's header says whether its frame has
                        // distances: a frame of the other kind gets a new
                        // encoder, and is itself left out.
                        if (encoder != IntPtr.Zero && frame.distances != encoderDistances)
                        {
                            Native.onlooker_encoder_destroy(encoder);
                            encoder = IntPtr.Zero;
                        }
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
            hands.Dispose();
            if (cam != null) UnityEngine.Object.Destroy(cam.gameObject);
            target.Release();
            packed.Release();
            pack.Release();
            UnityEngine.Object.Destroy(packMaterial);
            if (distancePass != null)
            {
                RenderPipelineManager.beginCameraRendering -= AddDistancePass;
                distancePass.Dispose();
            }
            distanceDraw?.Release();
            if (distanceTexture != null) distanceTexture.Release();
            if (distanceMaterial != null) UnityEngine.Object.Destroy(distanceMaterial);
        }
    }

    // URP: draws the distances from the depth URP hands a pass that asks for
    // it. Added to the view's camera only, from the package's own code: the
    // app's renderer and its settings are not touched.
    //
    // The pass runs once the solid content and the sky are drawn, before the
    // see-through content. URP copies the depth no later than the earliest
    // pass that reads it (UniversalRenderer, CalculateDepthCopySchedule), so
    // the copy is the solid content's alone. Run after the see-through
    // content instead, the pass is handed a depth with Meta's drawn hands
    // in it, which are see-through and write depth.
    internal sealed class DistancePass : ScriptableRenderPass, IDisposable
    {
        static readonly int DepthId = Shader.PropertyToID("_Depth");
        readonly Material material;
        readonly RTHandle output;
        readonly MaterialPropertyBlock block = new MaterialPropertyBlock();

        sealed class PassData
        {
            public TextureHandle Depth;
            public Material Material;
            public MaterialPropertyBlock Block;
        }

        public DistancePass(Material material, RenderTexture output)
        {
            this.material = material;
            this.output = RTHandles.Alloc(output);
            renderPassEvent = RenderPassEvent.AfterRenderingSkybox;
            ConfigureInput(ScriptableRenderPassInput.Depth);
        }

        public override void RecordRenderGraph(RenderGraph graph, ContextContainer frame)
        {
            var depth = frame.Get<UniversalResourceData>().cameraDepthTexture;
            if (!depth.IsValid()) return;
            var to = graph.ImportTexture(output);
            using (var builder = graph.AddRasterRenderPass<PassData>("Onlooker Distances", out var data))
            {
                data.Depth = depth;
                data.Material = material;
                data.Block = block;
                builder.UseTexture(depth, AccessFlags.Read);
                builder.SetRenderAttachment(to, 0, AccessFlags.WriteAll);
                builder.AllowPassCulling(false);
                builder.SetRenderFunc((PassData d, RasterGraphContext context) =>
                {
                    d.Block.SetTexture(DepthId, (RTHandle)d.Depth);
                    context.cmd.DrawProcedural(Matrix4x4.identity, d.Material, 0, MeshTopology.Triangles, 3, 1, d.Block);
                });
            }
        }

        public void Dispose() => output.Release();
    }
}
