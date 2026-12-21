package dev.onlooker.app.session

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Test
import java.io.File
import java.nio.file.Files

class TakeLogTest {
    @Test fun aLineHasItsTypeItsTimeAndItsFields() {
        assertEquals(
            """{"t":"picture","pt":12.500000,"turned":true,"count":3,"turn":0.250000,"why":"late"}""",
            TakeLog.line("picture", 12.5, "turned" to true, "count" to 3, "turn" to 0.25f, "why" to "late"),
        )
    }

    @Test fun wholeNumbersStayWholeAndLongOnesToo() {
        assertEquals("""{"t":"n","pt":0.000000,"a":7,"b":9000000000}""", TakeLog.line("n", 0.0, "a" to 7, "b" to 9_000_000_000L))
    }

    @Test fun whatIsNotANumberIsZero() {
        assertEquals(
            """{"t":"n","pt":0,"a":0,"b":0}""",
            TakeLog.line("n", Double.NaN, "a" to Double.POSITIVE_INFINITY, "b" to Float.NaN),
        )
    }

    @Test fun textIsEscaped() {
        assertEquals(
            """{"t":"x","pt":1.000000,"file":"a\"b\\c\nd","none":"null"}""",
            TakeLog.line("x", 1.0, "file" to "a\"b\\c\nd", "none" to null),
        )
    }

    @Test fun eachLineReachesTheFileAtOnce() {
        val folder = Files.createTempDirectory("takelog").toFile()
        try {
            var now = 1.0
            val log = TakeLog.open(folder) { now }
            assertNotNull(log)
            log!!.write("start", "core" to "0.1")
            now = 2.0
            log.write("world", "id" to "abc")
            log.writeAt("hello", 1.5, "reset" to true)
            // Read before close: the lines are there already.
            val lines = log.file.readLines()
            assertEquals(
                listOf(
                    """{"t":"start","pt":1.000000,"core":"0.1"}""",
                    """{"t":"world","pt":2.000000,"id":"abc"}""",
                    """{"t":"hello","pt":1.500000,"reset":true}""",
                ),
                lines,
            )
            log.close()
            // After close a line is dropped, without a fault.
            log.write("late")
            assertEquals(3, log.file.readLines().size)
        } finally {
            folder.listFiles()?.forEach(File::delete)
            folder.delete()
        }
    }
}
