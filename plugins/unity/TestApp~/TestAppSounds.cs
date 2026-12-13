// Sounds for the mixed reality test scene, from Interaction SDK's sample
// clips: a grab and a release on things picked up, a knock when they land,
// a hover and a press on the panels' buttons. An app's own sounds, as a
// developer would add them; nothing here knows Onlooker exists.

using Oculus.Interaction;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.UI;

public class TestAppSounds : MonoBehaviour
{
    /// On a thing to pick up: its grabbable. Empty on a panel.
    public PointableElement pointable;
    public AudioClip[] grab, release, impact, hover, press;

    /// Contacts slower than this (m/s) make no sound: things at rest touch
    /// all the time. Chosen, not measured.
    const float QuietImpact = 0.3f;
    /// A knock at this speed (m/s) or faster plays at full volume. Chosen.
    const float LoudImpact = 2f;
    /// Knocks closer together than this (s) are heard as one. Chosen.
    const float ImpactGap = 0.08f;

    AudioSource source;
    float lastImpact;

    void Awake()
    {
        source = gameObject.AddComponent<AudioSource>();
        source.playOnAwake = false;
        source.spatialBlend = 1f;
        source.minDistance = 0.3f;
        source.maxDistance = 8f;
    }

    void Start()
    {
        if (pointable != null) pointable.WhenPointerEventRaised += OnPointer;
        // Buttons hear the pointer through a handler of their own: an
        // EventTrigger would also take drags and stop the panels' scrolling.
        foreach (var s in GetComponentsInChildren<Selectable>(true))
            s.gameObject.AddComponent<TestAppButtonSound>().owner = this;
    }

    void OnDestroy()
    {
        if (pointable != null) pointable.WhenPointerEventRaised -= OnPointer;
    }

    void OnPointer(PointerEvent e)
    {
        if (e.Type == PointerEventType.Select) Play(grab, 1f);
        else if (e.Type == PointerEventType.Unselect) Play(release, 0.8f);
    }

    void OnCollisionEnter(Collision c)
    {
        float speed = c.relativeVelocity.magnitude;
        if (speed < QuietImpact || Time.time - lastImpact < ImpactGap) return;
        lastImpact = Time.time;
        Play(impact, Mathf.InverseLerp(QuietImpact, LoudImpact, speed) * 0.9f + 0.1f);
    }

    public void Hovered() => Play(hover, 0.4f);
    public void Pressed() => Play(press, 0.8f);

    void Play(AudioClip[] clips, float volume)
    {
        if (clips == null || clips.Length == 0) return;
        source.pitch = Random.Range(0.95f, 1.05f);
        source.PlayOneShot(clips[Random.Range(0, clips.Length)], volume);
    }
}

/// Added to each button at start; passes hover and press to the panel's sounds.
public class TestAppButtonSound : MonoBehaviour, IPointerEnterHandler, IPointerDownHandler
{
    public TestAppSounds owner;
    public void OnPointerEnter(PointerEventData _) => owner.Hovered();
    public void OnPointerDown(PointerEventData _) => owner.Pressed();
}
