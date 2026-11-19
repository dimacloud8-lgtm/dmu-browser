package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class SettingsPrivacyTest {
    @Test
    fun defaults() {
        val s = Settings()
        assertTrue(s.fingerprintProtection)
        assertFalse(s.approximateLocation)
        assertEquals(30, s.permissionAutoRevokeDays)
    }

    @Test
    fun roundTripAndClamp() {
        val s = Settings(fingerprintProtection = false, approximateLocation = true, permissionAutoRevokeDays = 90)
        val back = Settings.fromJson(s.toJson())
        assertFalse(back.fingerprintProtection)
        assertTrue(back.approximateLocation)
        assertEquals(90, back.permissionAutoRevokeDays)
        assertEquals(365, Settings.fromJson("{\"permissionAutoRevokeDays\":9999}").permissionAutoRevokeDays)
        assertEquals(30, Settings.fromJson("{\"permissionAutoRevokeDays\":\"x\"}").permissionAutoRevokeDays)
    }
}
