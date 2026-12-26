package com.voicetasks

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.time.LocalDate
import java.time.LocalTime
import java.util.Locale

class GermanParsingTest {

    // A Friday.
    private val today = LocalDate.of(2026, 10, 30)
    private val now = today.atTime(14, 10)
    private val german = SpokenLanguage.GERMAN

    private fun date(phrase: String) = DateResolver.resolve(phrase, today, german)
    private fun time(phrase: String) = TimeResolver.find(phrase, german)?.time
    private fun relative(phrase: String) = RelativeTimeResolver.find(phrase, now, german)?.dateTime
    private fun rules(text: String, places: List<Place> = emptyList()) = RuleParser.parse(text, now, places, german).single()

    @Test
    fun relativeDays() {
        assertEquals(today, date("heute Abend"))
        assertEquals(LocalDate.of(2026, 10, 31), date("morgen"))
        assertEquals(LocalDate.of(2026, 10, 31), date("morgen früh"))
        assertEquals(LocalDate.of(2026, 11, 1), date("übermorgen"))
        assertEquals(today, date("heute Morgen"))
        assertNull(date("am Morgen"))
        assertEquals(LocalDate.of(2026, 11, 13), date("in zwei Wochen"))
        assertEquals(LocalDate.of(2026, 11, 2), date("in 3 Tagen"))
        assertEquals(LocalDate.of(2026, 11, 30), date("in einem Monat"))
    }

    @Test
    fun weekdays() {
        assertEquals(LocalDate.of(2026, 11, 2), date("am Montag"))
        assertEquals(LocalDate.of(2026, 11, 2), date("Montagabend"))
        assertEquals(today, date("diesen Freitag"))
        assertEquals(LocalDate.of(2026, 11, 6), date("bis nächsten Freitag"))
        assertEquals(LocalDate.of(2026, 11, 2), date("nächste Woche"))
        assertEquals(LocalDate.of(2026, 11, 4), date("nächste Woche Mittwoch"))
        assertEquals(LocalDate.of(2026, 11, 4), date("Mittwoch nächster Woche"))
        assertEquals(LocalDate.of(2026, 10, 31), date("am Wochenende"))
    }

    @Test
    fun calendarDates() {
        assertEquals(LocalDate.of(2026, 11, 3), date("am 3. November"))
        assertEquals(LocalDate.of(2026, 11, 3), date("dritten November"))
        assertEquals(LocalDate.of(2026, 11, 21), date("am einundzwanzigsten November"))
        assertEquals(LocalDate.of(2027, 3, 5), date("5. März"))
        assertEquals(LocalDate.of(2026, 12, 24), date("24.12."))
        assertEquals(LocalDate.of(2027, 12, 24), date("24.12.2027"))
        assertEquals(LocalDate.of(2026, 11, 3), date("am 3.11"))
        assertEquals(LocalDate.of(2026, 11, 1), date("am ersten"))
        assertEquals(LocalDate.of(2026, 11, 15), date("bis zum 15."))
        assertEquals(LocalDate.of(2026, 10, 31), date("Ende des Monats"))
    }

    @Test
    fun ignoresNonDates() {
        assertNull(date("3 Bücher kaufen"))
        assertNull(date("den ersten Entwurf schreiben"))
        assertNull(date("um 8.10 Uhr"))
        assertNull(date("Mama anrufen"))
    }

    @Test
    fun clockTimes() {
        assertEquals(LocalTime.of(15, 0), time("um 15 Uhr"))
        assertEquals(LocalTime.of(8, 30), time("um 8:30 Uhr"))
        assertEquals(LocalTime.of(8, 30), time("um 8 Uhr 30"))
        assertEquals(LocalTime.of(8, 0), time("um 8 Uhr 2 Pakete abholen"))
        assertEquals(LocalTime.of(20, 0), time("um acht Uhr abends"))
        assertEquals(LocalTime.of(20, 0), time("heute Abend um 8"))
        assertEquals(LocalTime.of(7, 0), time("morgen früh um 7"))
        assertEquals(LocalTime.of(7, 0), time("um 7 Uhr morgens"))
        assertEquals(LocalTime.of(15, 0), time("um drei"))
        assertEquals(LocalTime.of(13, 0), time("um ein Uhr"))
        assertEquals(LocalTime.of(9, 30), time("um halb zehn"))
        assertEquals(LocalTime.of(12, 30), time("halb eins"))
        assertEquals(LocalTime.of(15, 15), time("viertel nach drei"))
        assertEquals(LocalTime.of(8, 50), time("zehn vor neun"))
        assertEquals(LocalTime.of(9, 25), time("fünf vor halb zehn"))
        assertEquals(LocalTime.of(9, 45), time("dreiviertel zehn"))
    }

    @Test
    fun partsOfTheDay() {
        assertEquals(LocalTime.of(9, 0), time("morgen früh"))
        assertEquals(LocalTime.of(9, 0), time("am Morgen"))
        assertEquals(LocalTime.NOON, time("morgen Mittag"))
        assertEquals(LocalTime.of(15, 0), time("Dienstagnachmittag"))
        assertEquals(LocalTime.of(19, 0), time("heute Abend"))
    }

    @Test
    fun ignoresNonTimes() {
        assertNull(time("morgen"))
        assertNull(time("bis 3. Mai"))
        assertNull(time("vor 2 Tagen"))
        assertNull(time("Abendessen kochen"))
        assertNull(time("um ein Buch bitten"))
    }

    @Test
    fun relativeTimes() {
        assertEquals(now.plusMinutes(20), relative("in 20 Minuten"))
        assertEquals(now.plusMinutes(25), relative("in fünfundzwanzig Minuten"))
        assertEquals(now.plusMinutes(60), relative("in einer Stunde"))
        assertEquals(now.plusMinutes(30), relative("in einer halben Stunde"))
        assertEquals(now.plusMinutes(15), relative("in einer Viertelstunde"))
        assertEquals(now.plusMinutes(90), relative("in anderthalb Stunden"))
        assertEquals(now.plusMinutes(150), relative("in 2,5 Stunden"))
        assertEquals(now.plusMinutes(75), relative("in einer Stunde und 15 Minuten"))
        assertNull(relative("in zwei Tagen"))
    }

    @Test
    fun ruleParserReadsWholeSentences() {
        val dentist = rules("Erinnere mich morgen um 15 Uhr an den Zahnarzt, das ist dringend, Hashtag Gesundheit")
        assertEquals("Zahnarzt", dentist.text)
        assertEquals(LocalDate.of(2026, 10, 31), dentist.due)
        assertEquals(LocalTime.of(15, 0), dentist.time)
        assertEquals(Priority.HIGH, dentist.priority)
        assertEquals(listOf("gesundheit"), dentist.tags)

        assertEquals("Sam anrufen", rules("erinnere mich daran, Sam anzurufen").text)
        assertEquals("Milch kaufen", rules("Erinnere mich bitte daran, am Montag Milch zu kaufen").text)
        assertEquals("Den Müll rausbringen", rules("ich muss heute Abend noch den Müll rausbringen").text)

        val bike = rules("Ich muss das Fahrrad reparieren, nicht so wichtig")
        assertEquals("Das Fahrrad reparieren", bike.text)
        assertEquals(Priority.LOW, bike.priority)
        // "Tag" is "day", not a tag.
        assertEquals(emptyList<String>(), rules("Tag der offenen Tür planen").tags)
    }

    @Test
    fun places() {
        val market = Place("Supermarkt", 1.0, 1.0)
        val home = Place("Home", 2.0, 2.0)
        val task = rules("Milch kaufen, wenn ich im Supermarkt bin", listOf(market, home))
        assertEquals("Milch kaufen", task.text)
        assertEquals(market, task.place)

        val trash = rules("Wenn ich nach Hause komme, muss ich den Müll rausbringen", listOf(market, home))
        assertEquals("Den Müll rausbringen", trash.text)
        assertEquals(home, trash.place)
    }

    @Test
    fun notes() {
        assertEquals("Das WLAN-Passwort ist blau42.", RuleParser.parseNote("Notiz: das WLAN-Passwort ist blau42", german))
        assertEquals("Hochbeete am Zaun.", RuleParser.parseNote("Idee, Hochbeete am Zaun", german))
        assertNull(RuleParser.parseNote("Milch kaufen", german))
    }

    @Test
    fun modelReply() {
        val reply = """{"tasks":[
            {"text":"Sam anrufen","when":"am Montag um halb zehn","priority":"high","tags":[]},
            {"text":"Miete zahlen am ersten","when":"","priority":"","tags":[]}
        ]}"""
        val tasks = LlmPrompt.parse(reply, now, transcript = "Sam anrufen, dringend", language = german)!!
        assertEquals(ParsedTask("Sam anrufen", LocalDate.of(2026, 11, 2), Priority.HIGH, time = LocalTime.of(9, 30)), tasks[0])
        assertEquals(ParsedTask("Miete zahlen", LocalDate.of(2026, 11, 1)), tasks[1])
    }

    @Test
    fun promptIsFilledIn() {
        val prompt = LlmPrompt.build("Milch kaufen", now, language = german)
        assertTrue("Sam eine E-Mail schreiben" in prompt)
        for (language in SpokenLanguage.entries) {
            val filled = LlmPrompt.build("x", now, language = language)
            for (slot in listOf("VERB_RULE", "LANGUAGE_RULE", "WORKED_EXAMPLE", "FOLDER_RULE")) assertTrue(slot !in filled)
        }
    }

    @Test
    fun languageIsDetectedFromTheText() {
        val english = SpokenLanguage.ENGLISH
        assertEquals(german, SpokenLanguage.detect("morgen um 8 Sam anrufen", english))
        assertEquals(german, SpokenLanguage.detect("Büro putzen", english))
        assertEquals(english, SpokenLanguage.detect("remind me to call Sam at 3 pm", german))
        assertEquals(german, SpokenLanguage.detect("Pizza", german))
        assertEquals("de-AT", german.speechTag(Locale.forLanguageTag("de-AT")))
        assertEquals("de-DE", german.speechTag(Locale.US))
    }
}
