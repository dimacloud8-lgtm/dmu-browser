package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class BackgroundsTest {
    @Test
    fun animatedAndLightIdsAreKnown() {
        assertTrue(Backgrounds.ids.containsAll(Backgrounds.animatedIds))
        assertTrue(Backgrounds.ids.containsAll(Backgrounds.lightIds))
        assertTrue(Backgrounds.animatedIds.all { it.startsWith("anim_") })
        assertTrue(Backgrounds.animatedIds.intersect(Backgrounds.lightIds).isEmpty())
    }

    @Test
    fun startBackgroundSurvivesRoundTrip() {
        for (id in Backgrounds.ids) {
            val restored = Settings.fromJson(Settings(startBackground = id).toJson())
            assertEquals(id, restored.startBackground)
        }
    }

    @Test
    fun unknownBackgroundFallsBackToDefault() {
        val restored = Settings.fromJson("""{"startBackground":"../../etc/passwd","backgroundDim":900}""")
        assertEquals(Settings().startBackground, restored.startBackground)
        assertEquals(80, restored.backgroundDim)
        assertFalse("anim_x" in Backgrounds.ids)
    }
}
