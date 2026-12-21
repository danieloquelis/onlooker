package dev.onlooker.app.experiment

/**
 * The people-mask experiment's pass marks, written before the first run.
 * Each says what it rests on.
 */
object MaskMarks {
    /** The camera gives 30 images a second (Marks.FRAMES_A_SECOND_MIN). Making masks must not slow it. */
    const val FRAMES_A_SECOND_MIN = 29.0

    /** A mask for every camera image: as many a second as the camera gives. */
    const val MASKS_A_SECOND_MIN = 29.0

    /** One mask made before the next camera image comes, ms, 95 in 100. */
    const val MASK_MS_MAX = 33.0

    /**
     * From the camera taking an image to its mask being ready, ms, 95 in
     * 100. The phone holds each camera image until the headset's picture
     * for it comes (DESIGN.md, "How one frame travels"), so a mask this old
     * is still in time. Chosen: the same as the camera image's own mark
     * (Marks.AGE_MS_MAX).
     */
    const val MASK_AGE_MS_MAX = 100.0

    /** After three minutes of masks: Android's thermal status, 0 none to 6. Chosen: no more than light (1). */
    const val THERMAL_MAX = 1

    /**
     * A person standing 1.5 to 2.5 m away, whole body in the picture: the
     * share of saved stills, judged by eye, where the mask covers head,
     * arms, hands and legs with no hole bigger than a hand and no patch of
     * the room bigger than a hand marked as person. Chosen. This one is a
     * judgement, not a measurement.
     */
    const val WHOLE_BODY_SHARE_MIN = 0.9
}
