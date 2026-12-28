package com.remotecompanion.android.update

import kotlin.test.assertFalse
import kotlin.test.assertTrue
import org.junit.Test

class UpdateCheckerTest {

    @Test
    fun `higher patch version is newer`() {
        assertTrue(UpdateChecker.isNewer("1.7.1", "1.7.0"))
    }

    @Test
    fun `higher minor version is newer`() {
        assertTrue(UpdateChecker.isNewer("1.8.0", "1.7.9"))
    }

    @Test
    fun `identical versions are not newer`() {
        assertFalse(UpdateChecker.isNewer("1.7.0", "1.7.0"))
    }

    @Test
    fun `older version is not newer`() {
        assertFalse(UpdateChecker.isNewer("1.6.9", "1.7.0"))
    }

    @Test
    fun `missing trailing components are treated as zero`() {
        assertFalse(UpdateChecker.isNewer("1.7", "1.7.0"))
        assertTrue(UpdateChecker.isNewer("1.7.1", "1.7"))
    }

    @Test
    fun `non numeric suffixes are ignored`() {
        assertTrue(UpdateChecker.isNewer("1.8.0-beta", "1.7.0"))
        assertFalse(UpdateChecker.isNewer("1.7.0-beta", "1.7.0"))
    }

    @Test
    fun `later build of the same day is newer`() {
        assertTrue(UpdateChecker.isNewer("26.12.28-2", "26.12.28-1"))
        assertTrue(UpdateChecker.isNewer("26.12.28-10", "26.12.28-9"))
        assertFalse(UpdateChecker.isNewer("26.12.28-1", "26.12.28-1"))
    }

    @Test
    fun `later day is newer whatever its build`() {
        assertTrue(UpdateChecker.isNewer("26.12.28-1", "26.12.03-10"))
        assertTrue(UpdateChecker.isNewer("27.01.01-1", "26.12.31-5"))
    }

    @Test
    fun `date is newer than the numbers before it`() {
        assertTrue(UpdateChecker.isNewer("26.12.28-1", "1.8.2"))
        assertFalse(UpdateChecker.isNewer("1.8.2", "26.12.28-1"))
    }

    @Test
    fun `double digit components compare numerically not lexically`() {
        assertTrue(UpdateChecker.isNewer("1.10.0", "1.9.0"))
        assertFalse(UpdateChecker.isNewer("1.9.0", "1.10.0"))
    }
}
