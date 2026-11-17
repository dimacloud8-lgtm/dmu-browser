package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class FileUtilsTest {
    @Test fun sanitizes() {
        assertEquals("passwd", FileUtils.sanitizeFileName("../../etc/passwd"))
        assertEquals("a_b.txt", FileUtils.sanitizeFileName("a:b.txt"))
        assertEquals("download", FileUtils.sanitizeFileName(".."))
        assertEquals("download", FileUtils.sanitizeFileName("   "))
        assertEquals("_CON.txt", FileUtils.sanitizeFileName("CON.txt"))
        assertEquals("report.pdf", FileUtils.sanitizeFileName("C:\\x\\report.pdf"))
        assertTrue(FileUtils.sanitizeFileName("x".repeat(500) + ".pdf").length <= 180)
    }

    @Test fun uniqueNames() {
        val existing = setOf("a.txt", "a (1).txt")
        assertEquals("a (2).txt", FileUtils.uniqueFileName("a.txt") { it in existing })
        assertEquals("b.txt", FileUtils.uniqueFileName("b.txt") { it in existing })
    }

    @Test fun dangerous() {
        assertTrue(FileUtils.isDangerousFileName("setup.APK"))
        assertTrue(FileUtils.isDangerousFileName("x.sh"))
        assertFalse(FileUtils.isDangerousFileName("photo.jpg"))
        assertFalse(FileUtils.isDangerousFileName("noext"))
    }
}
