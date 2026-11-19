package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Test

class VideoGesturesTest {
    @Test
    fun classifyByAxisAndSide() {
        val w = 1000f
        assertEquals(VideoGesture.None, VideoGestures.classify(100f, 5f, 5f, w, 20f))
        assertEquals(VideoGesture.Brightness, VideoGestures.classify(100f, 2f, -60f, w, 20f))
        assertEquals(VideoGesture.Volume, VideoGestures.classify(900f, 2f, 60f, w, 20f))
        assertEquals(VideoGesture.Seek, VideoGestures.classify(100f, 80f, 10f, w, 20f))
        assertEquals(VideoGesture.None, VideoGestures.classify(100f, 50f, 45f, w, 20f))   // діагональ
        assertEquals(VideoGesture.Volume, VideoGestures.classify(500f, 0f, 50f, w, 20f))  // середина: права половина
    }

    @Test
    fun levelFollowsDragUpAndIsClamped() {
        assertEquals(0.5f, VideoGestures.levelAfterDrag(0.5f, 0f, 1000f), 0.001f)
        assertEquals(1f, VideoGestures.levelAfterDrag(0.5f, -800f, 1000f), 0.001f)
        assertEquals(0f, VideoGestures.levelAfterDrag(0.5f, 800f, 1000f), 0.001f)
        assertEquals(0.75f, VideoGestures.levelAfterDrag(0.5f, -200f, 1000f), 0.001f)
        assertEquals(0.4f, VideoGestures.levelAfterDrag(0.4f, 100f, 0f), 0.001f)
    }

    @Test
    fun seekMapsWidthToSpanAndFormats() {
        assertEquals(60, VideoGestures.seekSeconds(500f, 1000f))
        assertEquals(-120, VideoGestures.seekSeconds(-5000f, 1000f))
        assertEquals(0, VideoGestures.seekSeconds(10f, 0f))
        assertEquals("+15 с", VideoGestures.formatSeek(15))
        assertEquals("−15 с", VideoGestures.formatSeek(-15))
        assertEquals(35, VideoGestures.percent(0.349f))
    }

    @Test
    fun videoSettingsDefaultsAndClamps() {
        val d = Settings.fromJson("{}")
        assertEquals(100, d.videoRate)
        assertEquals(false, d.videoAutoFullscreen)
        assertEquals(true, d.videoGestures && d.videoPip && d.videoBackground)
        val s = Settings.fromJson("""{"videoRate":1,"videoAutoFullscreen":true,"videoPip":false}""")
        assertEquals(50, s.videoRate)
        assertEquals(true, s.videoAutoFullscreen)
        assertEquals(false, s.videoPip)
    }
}
