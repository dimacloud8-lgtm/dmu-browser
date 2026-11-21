package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class BackgroundFitTest {
    @Test
    fun coverPlacementFollowsFocalPoint() {
        // 400×200 у полі 100×100: масштаб 0.5 → 200×100, надлишок по ширині 100
        val left = BackgroundFit.layout(400, 200, 100, 100, "cover", 100, 0, 50)
        eq(0f, left.left)
        eq(200f, left.width)
        eq(-100f, BackgroundFit.layout(400, 200, 100, 100, "cover", 100, 100, 50).left)
        eq(-50f, BackgroundFit.layout(400, 200, 100, 100, "cover", 100, 50, 50).left)
    }

    @Test
    fun containStretchCenterAndZoom() {
        val contain = BackgroundFit.layout(400, 200, 100, 100, "contain", 100, 50, 50)
        eq(100f, contain.width)
        eq(50f, contain.height)
        eq(25f, contain.top)
        val stretch = BackgroundFit.layout(400, 200, 100, 100, "stretch", 100, 50, 50)
        eq(100f, stretch.width); eq(100f, stretch.height)
        val center = BackgroundFit.layout(400, 200, 100, 100, "center", 100, 50, 50)
        eq(400f, center.width); eq(-150f, center.left)
        eq(400f, BackgroundFit.layout(400, 200, 100, 100, "cover", 200, 0, 50).width)
        // значення поза межами обмежуються
        eq(600f, BackgroundFit.layout(400, 200, 100, 100, "cover", 9_999, 0, 0).width)
        eq(0f, BackgroundFit.layout(400, 200, 100, 100, "cover", 100, -50, 0).left)
        val empty = BackgroundFit.layout(0, 0, 100, 100, "cover", 100, 50, 50)
        eq(100f, empty.width)
    }

    @Test
    fun libraryNamesAreSafe() {
        assertTrue(BackgroundFit.isValidName("bg_1731000000000.gif"))
        assertTrue(BackgroundFit.isValidName("bg_1731000000000.jpg"))
        assertFalse(BackgroundFit.isValidName("../bg_1731000000000.jpg"))
        assertFalse(BackgroundFit.isValidName("bg_1731000000000.jpg/../x"))
        assertFalse(BackgroundFit.isValidName("bg_1731000000000.svg"))
        assertFalse(BackgroundFit.isValidName(""))
    }

    @Test
    fun detectsFormatsAndAnimation() {
        val gif2 = ("GIF89a").toByteArray(Charsets.ISO_8859_1) +
            byteArrayOf(1, 0, 1, 0, 0x80.toByte(), 0, 0, 0, 0, 0, 0xFF.toByte(), 0xFF.toByte(), 0xFF.toByte()) +
            frame() + frame() + byteArrayOf(0x3B)
        assertEquals("gif", BackgroundFit.kind(gif2))
        assertTrue(BackgroundFit.isAnimated(gif2))
        val gif1 = "GIF89a".toByteArray(Charsets.ISO_8859_1) +
            byteArrayOf(1, 0, 1, 0, 0x80.toByte(), 0, 0, 0, 0, 0, 0xFF.toByte(), 0xFF.toByte(), 0xFF.toByte()) + frame() + byteArrayOf(0x3B)
        assertFalse(BackgroundFit.isAnimated(gif1))
        val webpAnim = "RIFF".toByteArray() + byteArrayOf(40, 0, 0, 0) + "WEBPVP8X".toByteArray() + byteArrayOf(10, 0, 0, 0, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0)
        assertEquals("webp", BackgroundFit.kind(webpAnim))
        assertTrue(BackgroundFit.isAnimated(webpAnim))
        val jpeg = byteArrayOf(0xFF.toByte(), 0xD8.toByte()) + ByteArray(20)
        assertEquals("jpg", BackgroundFit.kind(jpeg))
        assertFalse(BackgroundFit.isAnimated(jpeg))
        assertNull(BackgroundFit.kind("<svg xmlns='http://www.w3.org/2000/svg'/>".toByteArray()))
        assertNull(BackgroundFit.kind(ByteArray(3)))
    }

    @Test
    fun settingsRoundTripAndValidation() {
        val s = Settings(
            startBackground = "custom", backgroundImage = "bg_1731000000000.gif", backgroundFit = "contain",
            backgroundZoom = 180, backgroundPosX = 10, backgroundPosY = 90, backgroundBlur = 8,
        )
        val back = Settings.fromJson(s.toJson())
        assertEquals(s.backgroundImage, back.backgroundImage)
        assertEquals("contain", back.backgroundFit)
        assertEquals(180, back.backgroundZoom)
        assertEquals(8, back.backgroundBlur)
        val bad = Settings.fromJson(
            """{"backgroundImage":"../../etc/passwd","backgroundFit":"x;}","backgroundZoom":5,"backgroundPosX":500,"backgroundBlur":-4}""",
        )
        assertEquals("", bad.backgroundImage)
        assertEquals("cover", bad.backgroundFit)
        assertEquals(100, bad.backgroundZoom)
        assertEquals(100, bad.backgroundPosX)
        assertEquals(0, bad.backgroundBlur)
    }

    private fun eq(expected: Float, actual: Float) = assertEquals(expected, actual, 0.001f)

    private fun frame(): ByteArray =
        byteArrayOf(0x2C, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 2, 0x44, 0x01, 0)
}
