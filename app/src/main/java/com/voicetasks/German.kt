package com.voicetasks

import java.time.DateTimeException
import java.time.DayOfWeek
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.LocalTime
import java.time.temporal.ChronoUnit
import java.time.temporal.TemporalAdjusters

/*
 * The German counterparts of DateResolver, TimeResolver and RelativeTimeResolver, which call
 * these when the note is in German.
 */

/** Word edges that also work next to umlauts, where `\b` differs between Android and the JVM. */
internal const val EDGE_START = """(?<![\p{L}\p{N}])"""
internal const val EDGE_END = """(?![\p{L}\p{N}])"""

internal fun germanRegex(pattern: String) = Regex(pattern, RegexOption.IGNORE_CASE)

private fun alternatives(words: Collection<String>) =
    words.sortedByDescending { it.length }.joinToString("|") { Regex.escape(it) }

private object GermanWords {
    private val units = listOf("ein", "zwei", "drei", "vier", "fünf", "sechs", "sieben", "acht", "neun")
    private val teens = listOf(
        "zehn", "elf", "zwölf", "dreizehn", "vierzehn", "fünfzehn", "sechzehn", "siebzehn", "achtzehn", "neunzehn",
    )
    private val tens = listOf(
        "zwanzig" to 20, "dreißig" to 30, "dreissig" to 30, "vierzig" to 40, "fünfzig" to 50,
        "sechzig" to 60, "siebzig" to 70, "achtzig" to 80, "neunzig" to 90,
    )

    /** "eins" to "neunundneunzig". */
    val numbers: Map<String, Int> = buildMap {
        units.forEachIndexed { i, w -> put(w, i + 1) }
        listOf("eins", "eine", "einen", "einem", "einer").forEach { put(it, 1) }
        put("zwo", 2)
        teens.forEachIndexed { i, w -> put(w, i + 10) }
        for ((word, value) in tens) {
            put(word, value)
            units.forEachIndexed { i, unit -> put("${unit}und$word", value + i + 1) }
        }
        put("ein paar", 3)
        put("paar", 3)
    }

    /** "erste", "dritten", "einundzwanzigster": every ending of 1st to 31st. */
    val ordinals: Map<String, Int> = buildMap {
        val stems = mutableMapOf("erst" to 1, "zweit" to 2, "dritt" to 3, "siebt" to 7, "siebent" to 7, "acht" to 8)
        for ((word, n) in numbers) {
            if (n in 4..19 && n != 7 && n != 8) stems["${word}t"] = n
            if (n in 20..31) stems["${word}st"] = n
        }
        for ((stem, n) in stems) for (ending in listOf("e", "en", "er")) put(stem + ending, n)
    }

    val months = mapOf(
        "januar" to 1, "jänner" to 1, "februar" to 2, "märz" to 3, "april" to 4, "mai" to 5, "juni" to 6, "juno" to 6,
        "juli" to 7, "august" to 8, "september" to 9, "oktober" to 10, "november" to 11, "dezember" to 12,
    )

    val weekdays = mapOf(
        "montag" to DayOfWeek.MONDAY, "dienstag" to DayOfWeek.TUESDAY, "mittwoch" to DayOfWeek.WEDNESDAY,
        "donnerstag" to DayOfWeek.THURSDAY, "freitag" to DayOfWeek.FRIDAY, "samstag" to DayOfWeek.SATURDAY,
        "sonnabend" to DayOfWeek.SATURDAY, "sonntag" to DayOfWeek.SUNDAY,
    )

    val NUMBER = """\d+|${alternatives(numbers.keys)}"""
    val ORDINAL = alternatives(ordinals.keys)
    val MONTH = alternatives(months.keys)
    val WEEKDAY = alternatives(weekdays.keys)

    fun number(word: String): Int? = word.toIntOrNull() ?: numbers[word.lowercase().replace(Regex("""\s+"""), " ")]
    fun ordinal(word: String): Int? = word.trimEnd('.').toIntOrNull() ?: ordinals[word.lowercase()]
}

internal object GermanDates {

    // Lead-ins that belong to the date, so they get stripped along with it.
    private const val UNTIL = """(?:(?:fällig|spätestens|bis|für|vor|ab)\s+)*"""
    private const val LEAD = """$UNTIL(?:(?:am|zum|den|dem|der)\s+)?"""
    private const val DAY_PART = """(?:\s*(?:früh|morgen|vormittag|mittag|nachmittag|abend|nacht))?"""
    private const val NEXT = """(?:nächste|kommende)[nrsm]?"""
    private val MONTH = GermanWords.MONTH
    private val WEEKDAY = GermanWords.WEEKDAY

    private class Rule(pattern: String, val resolve: (MatchResult, LocalDate) -> LocalDate?) {
        val regex = germanRegex(EDGE_START + pattern)
    }

    private val rules = listOf(
        Rule("""$UNTIL(?:übermorgen)$DAY_PART$EDGE_END""") { _, t -> t.plusDays(2) },
        // "am Morgen" and "jeden Morgen" mean the morning, not tomorrow.
        Rule("""$UNTIL(?<!am\s)(?<!jeden\s)(?<!guten\s)morgen$DAY_PART$EDGE_END""") { _, t -> t.plusDays(1) },
        Rule("""${UNTIL}heute$DAY_PART$EDGE_END""") { _, t -> t },
        Rule("""in\s+(${GermanWords.NUMBER})\s+(tag|woche|monat)e?n?$EDGE_END""") { m, t ->
            val n = GermanWords.number(m.groupValues[1])?.toLong() ?: return@Rule null
            when (m.groupValues[2].lowercase()) {
                "tag" -> t.plusDays(n)
                "woche" -> t.plusWeeks(n)
                else -> t.plusMonths(n)
            }
        },
        // "nächste Woche Freitag", "Freitag nächster Woche"
        Rule("""$UNTIL$NEXT\s+woche\s+(?:am\s+)?($WEEKDAY)$DAY_PART$EDGE_END""") { m, t -> nextWeek(t, m.groupValues[1]) },
        Rule("""$LEAD($WEEKDAY)$DAY_PART\s+$NEXT\s+woche$EDGE_END""") { m, t -> nextWeek(t, m.groupValues[1]) },
        Rule("""$LEAD(?:(diese[nrsm]?|$NEXT)\s+)?($WEEKDAY)$DAY_PART$EDGE_END""") { m, t ->
            val modifier = m.groupValues[1].lowercase()
            DateResolver.weekday(
                t,
                GermanWords.weekdays.getValue(m.groupValues[2].lowercase()),
                when {
                    modifier.startsWith("diese") -> "this"
                    modifier.startsWith("nächste") -> "next"
                    else -> ""
                },
            )
        },
        Rule("""$UNTIL(?:anfang\s+)?$NEXT\s+woche$EDGE_END""") { _, t -> t.with(TemporalAdjusters.next(DayOfWeek.MONDAY)) },
        Rule("""$UNTIL(?:(?:am|zum|übers|dieses|$NEXT)\s+)*wochenende$EDGE_END""") { _, t ->
            t.with(TemporalAdjusters.nextOrSame(DayOfWeek.SATURDAY))
        },
        Rule("""$UNTIL(?:(?:am|zum)\s+)?ende\s+$NEXT\s+woche$EDGE_END""") { _, t -> nextWeek(t, "freitag") },
        Rule("""$UNTIL(?:(?:am|zum)\s+)?ende\s+(?:der|dieser)\s+woche$EDGE_END""") { _, t ->
            t.with(TemporalAdjusters.nextOrSame(DayOfWeek.FRIDAY))
        },
        Rule("""$UNTIL$NEXT\s+monat$EDGE_END""") { _, t -> t.plusMonths(1).withDayOfMonth(1) },
        Rule("""$UNTIL(?:(?:am|zum)\s+)?(?:ende\s+(?:des|diesen|dieses)\s+monats|monatsende)$EDGE_END""") { _, t ->
            t.with(TemporalAdjusters.lastDayOfMonth())
        },
        // "3. November", "am dritten November 2027"
        Rule("""$LEAD(\d{1,2}\.?|${GermanWords.ORDINAL})\s*($MONTH)(?:\s+(\d{4}))?$EDGE_END""") { m, t ->
            dayMonth(t, GermanWords.ordinal(m.groupValues[1]), GermanWords.months.getValue(m.groupValues[2].lowercase()), m.groupValues[3])
        },
        // "3.11.", "03.11.2026", "3.11.26"
        Rule("""$LEAD(\d{1,2})\.\s?(\d{1,2})\.(?:\s?(\d{4})|(\d{2}))?$EDGE_END""") { m, t ->
            val year = m.groupValues[3].ifEmpty { m.groupValues[4].let { if (it.isEmpty()) it else "20$it" } }
            dayMonth(t, m.groupValues[1].toInt(), m.groupValues[2].toInt(), year)
        },
        // Without the last dot it could be a time ("8.10 Uhr"), so it needs an "am" or "bis zum".
        Rule("""$UNTIL(?:am|zum)\s+(\d{1,2})\.(\d{1,2})$EDGE_END(?!\.|\s*uhr)""") { m, t ->
            dayMonth(t, m.groupValues[1].toInt(), m.groupValues[2].toInt(), "")
        },
        // "am 3.", "am dritten", "bis zum ersten"
        Rule("""$UNTIL(?:am|zum|den)\s+(\d{1,2})\.(?!\s?\d)""") { m, t -> DateResolver.dayOfMonth(t, m.groupValues[1].toInt()) },
        Rule("""$UNTIL(?:am|bis\s+zum)\s+(\d{1,2}|${GermanWords.ORDINAL})$EDGE_END(?![.:]\d|\s*uhr|\s+(?:tag|mal|punkt|advent)$EDGE_END)""") { m, t ->
            DateResolver.dayOfMonth(t, GermanWords.ordinal(m.groupValues[1]))
        },
        Rule("""$LEAD(\d{4})-(\d{2})-(\d{2})$EDGE_END""") { m, _ ->
            date(m.groupValues[1].toInt(), m.groupValues[2].toInt(), m.groupValues[3].toInt())
        },
    )

    fun find(text: String, today: LocalDate): DateResolver.Match? = rules
        .flatMap { rule ->
            rule.regex.findAll(text).mapNotNull { m -> rule.resolve(m, today)?.let { DateResolver.Match(m.range, it) } }
        }
        .minWithOrNull(compareBy<DateResolver.Match> { it.range.first }.thenByDescending { it.range.last })

    private fun nextWeek(today: LocalDate, weekday: String): LocalDate =
        today.with(TemporalAdjusters.next(DayOfWeek.MONDAY))
            .with(TemporalAdjusters.nextOrSame(GermanWords.weekdays.getValue(weekday.lowercase())))

    private fun dayMonth(today: LocalDate, day: Int?, month: Int, year: String): LocalDate? =
        if (year.isEmpty()) DateResolver.monthDay(today, month, day) else day?.let { date(year.toInt(), month, it) }

    private fun date(year: Int, month: Int, day: Int): LocalDate? =
        try {
            LocalDate.of(year, month, day)
        } catch (_: DateTimeException) {
            null
        }
}

internal object GermanTimes {

    private enum class DayPart { MORNING, LATER, NIGHT }

    private const val LEAD = """(?:(?:um|gegen|ab|bis|vor|so\s+um)\s+)"""
    private const val PART_WORD = """(?:morgens|früh|vormittags?|mittags?|nachmittags?|abends?|nachts?)"""
    private const val PART = """(?:(?:am|in\s+der)\s+)?$PART_WORD"""
    private const val BEFORE = """(?:$PART\s+)?"""
    private const val AFTER = """(?:\s+$PART$EDGE_END|\s+am\s+morgen$EDGE_END)?"""

    private val WEEKDAY = GermanWords.WEEKDAY
    private val hours = GermanWords.numbers.filter { (word, n) -> n in 1..24 && word !in setOf("paar", "ein paar", "eine", "einen", "einem", "einer") }
    // "um ein Uhr" is a time, "um ein Buch" isn't.
    private val HOUR_UHR = """\d{1,2}|${alternatives(hours.keys)}"""
    private val HOUR = """\d{1,2}|${alternatives(hours.keys - "ein")}"""
    // Minutes after "Uhr" are only read in fives, so "um 8 Uhr 2 Pakete abholen" stays 8:00.
    private val MINUTES_UHR = """[1-5][05]|${alternatives(GermanWords.numbers.filterValues { it in 5..55 && it % 5 == 0 }.keys)}"""
    private val CLOCK_MINUTES = """viertel|${GermanWords.NUMBER}"""
    private const val UNITS = """(?:tage?n?|wochen?|monate?n?|stunden?|minuten?|jahre?n?|euro|prozent|personen|leute|grad)"""

    private class Rule(pattern: String, val resolve: (MatchResult) -> Pair<Int, Int>?) {
        val regex = germanRegex(EDGE_START + pattern)
    }

    /** Clock times as (hour, minute); [find] works out which half of the day is meant. */
    private val clockRules = listOf(
        // "um 15 Uhr", "8:30 Uhr", "um acht Uhr dreißig"
        Rule("""$BEFORE$LEAD?($HOUR_UHR)(?:[:.](\d{2}))?\s*uhr(?:\s+($MINUTES_UHR))?$EDGE_END$AFTER""") { m ->
            val hour = GermanWords.number(m.groupValues[1]) ?: return@Rule null
            hour to (m.groupValues[2].toIntOrNull() ?: GermanWords.number(m.groupValues[3]) ?: 0)
        },
        // "um 8:30", "gegen 8.30"
        Rule("""$BEFORE$LEAD(\d{1,2})[:.](\d{2})$EDGE_END(?!\.\d)$AFTER""") { m -> m.groupValues[1].toInt() to m.groupValues[2].toInt() },
        // "um 8", "gegen acht", but not "bis 3. Mai" or "vor 2 Tagen"
        Rule(
            """$BEFORE$LEAD($HOUR)$EDGE_END(?![:/-]|\.\s*\d|\.?\s*(?:${GermanWords.MONTH})$EDGE_END|\s*$UNITS$EDGE_END|\s+(?:vor|nach)\s)$AFTER""",
        ) { m -> GermanWords.number(m.groupValues[1])?.let { it to 0 } },
        // "halb acht" is 7:30; "fünf vor halb acht" is 7:25
        Rule("""$BEFORE$LEAD?(?:($CLOCK_MINUTES)\s+(vor|nach)\s+)?halb\s+($HOUR)$EDGE_END(?:\s*uhr$EDGE_END)?$AFTER""") { m ->
            val hour = GermanWords.number(m.groupValues[3]) ?: return@Rule null
            val offset = if (m.groupValues[1].isEmpty()) 0 else clockMinutes(m.groupValues[1]) ?: return@Rule null
            shift(hour, if (m.groupValues[2].lowercase() == "vor") -30 - offset else -30 + offset)
        },
        // "viertel nach drei", "zehn vor acht", "20 Minuten nach 4"
        Rule("""$BEFORE$LEAD?($CLOCK_MINUTES)\s+(?:minuten\s+)?(vor|nach)\s+($HOUR)$EDGE_END(?!\s*$UNITS$EDGE_END)(?:\s*uhr$EDGE_END)?$AFTER""") { m ->
            val hour = GermanWords.number(m.groupValues[3]) ?: return@Rule null
            val minutes = clockMinutes(m.groupValues[1]) ?: return@Rule null
            shift(hour, if (m.groupValues[2].lowercase() == "vor") -minutes else minutes)
        },
        // Regional: "viertel acht" is 7:15, "dreiviertel acht" is 7:45
        Rule("""$BEFORE$LEAD?(drei)?viertel\s+($HOUR)$EDGE_END(?:\s*uhr$EDGE_END)?$AFTER""") { m ->
            GermanWords.number(m.groupValues[2])?.let { shift(it, if (m.groupValues[1].isEmpty()) -45 else -15) }
        },
    )

    /** Parts of the day, used as a time when no clock time is said. */
    private val partRules = listOf(
        """(?:vormittags?)""" to LocalTime.of(10, 0),
        """(?:mittags?|mittagspause)""" to LocalTime.NOON,
        """(?:nachmittags?)""" to LocalTime.of(15, 0),
        """(?:abends?)""" to LocalTime.of(19, 0),
        """(?:nachts?)""" to LocalTime.of(22, 0),
        """(?:früh|morgens)""" to LocalTime.of(9, 0),
    ).map { (words, time) ->
        germanRegex("""$EDGE_START(?:(?:am|in\s+der|zu|gegen)\s+)?(?:$WEEKDAY)?$words$EDGE_END""") to time
    } + (germanRegex("""$EDGE_START(?:am|heute|$WEEKDAY)\s*morgen$EDGE_END""") to LocalTime.of(9, 0))

    private val MORNING = germanRegex(
        """$EDGE_START(?:$WEEKDAY)?(?:früh|morgens|vormittags?)$EDGE_END|$EDGE_START(?:am|heute|$WEEKDAY)\s*morgen$EDGE_END""",
    )
    private val LATER = germanRegex("""$EDGE_START(?:$WEEKDAY)?(?:mittags?|nachmittags?|abends?)$EDGE_END""")
    private val NIGHT = germanRegex("""$EDGE_START(?:$WEEKDAY)?nachts?$EDGE_END""")

    fun find(text: String): TimeResolver.Match? {
        val part = when {
            MORNING.containsMatchIn(text) -> DayPart.MORNING
            LATER.containsMatchIn(text) -> DayPart.LATER
            NIGHT.containsMatchIn(text) -> DayPart.NIGHT
            else -> null
        }
        // A clock time beats a part of the day: "morgen früh um 7" is 7:00.
        return first(
            clockRules.flatMap { rule ->
                rule.regex.findAll(text).mapNotNull { m ->
                    rule.resolve(m)?.let { (h, min) -> timeOfDay(h, min, part) }?.let { TimeResolver.Match(m.range, it) }
                }
            },
        ) ?: first(partRules.flatMap { (regex, time) -> regex.findAll(text).map { TimeResolver.Match(it.range, time) } })
    }

    private fun first(matches: List<TimeResolver.Match>) =
        matches.minWithOrNull(compareBy<TimeResolver.Match> { it.range.first }.thenByDescending { it.range.last })

    private fun clockMinutes(word: String): Int? =
        if (word.lowercase() == "viertel") 15 else GermanWords.number(word)?.takeIf { it in 1..59 }

    private fun shift(hour: Int, minutes: Int): Pair<Int, Int> {
        val total = Math.floorMod(hour * 60 + minutes, 24 * 60)
        // "halb eins" is 12:30, not 0:30.
        return (if (total < 60 && hour == 1) 12 else total / 60) to total % 60
    }

    private fun timeOfDay(hour: Int, minute: Int, part: DayPart?): LocalTime? {
        if (hour !in 0..24 || minute !in 0..59) return null
        val h = hour % 24
        val adjusted = when (part) {
            DayPart.MORNING -> h
            DayPart.LATER -> if (h in 1..10) h + 12 else h
            DayPart.NIGHT -> if (h in 6..11) h + 12 else h
            // Same guess as in English: 1–7 almost always means afternoon or evening.
            null -> if (h in 1..7) h + 12 else h
        }
        return LocalTime.of(adjusted, minute)
    }
}

internal object GermanRelativeTimes {

    private const val ABOUT = """(?:(?:etwa|ungefähr|circa|ca\.?|rund|so)\s+)?"""
    private const val HOURS = """(?:stunden?|std\.?)"""
    private const val MINUTES = """(?:minuten?|min\.?)"""

    // "anderthalb", "zweieinhalb"
    private val halves: Map<String, Double> = mapOf("anderthalb" to 1.5, "eineinhalb" to 1.5, "einundeinhalb" to 1.5) +
        GermanWords.numbers.filterValues { it in 2..12 }.map { (word, n) -> "${word}einhalb" to n + 0.5 }
    private val NUMBER = """\d+(?:[.,]\d+)?|${alternatives(halves.keys)}|${GermanWords.NUMBER}"""

    private class Rule(pattern: String, val minutes: (MatchResult) -> Double?) {
        val regex = germanRegex("""${EDGE_START}in\s+$ABOUT$pattern$EDGE_END""")
    }

    private val rules = listOf(
        // "in 2 Stunden", "in anderthalb Stunden", "in einer Stunde und 15 Minuten"
        Rule("""($NUMBER)\s+$HOURS(?:\s+(?:und\s+)?($NUMBER)\s+$MINUTES)?""") { m ->
            number(m.groupValues[1])?.let { it * 60 + (number(m.groupValues[2]) ?: 0.0) }
        },
        Rule("""($NUMBER)\s+$MINUTES""") { m -> number(m.groupValues[1]) },
        Rule("""(?:einer\s+)?halben\s+stunde""") { 30.0 },
        Rule("""(?:einer\s+)?(drei)?\s?viertel\s?stunde""") { m -> if (m.groupValues[1].isEmpty()) 15.0 else 45.0 },
    )

    fun find(text: String, now: LocalDateTime): RelativeTimeResolver.Match? = rules
        .flatMap { rule ->
            rule.regex.findAll(text).mapNotNull { m ->
                rule.minutes(m)?.takeIf { it > 0 }?.let {
                    RelativeTimeResolver.Match(m.range, now.plusSeconds((it * 60).toLong()).truncatedTo(ChronoUnit.MINUTES))
                }
            }
        }
        .minWithOrNull(compareBy<RelativeTimeResolver.Match> { it.range.first }.thenByDescending { it.range.last })

    private fun number(word: String): Double? =
        word.replace(',', '.').toDoubleOrNull() ?: halves[word.lowercase()] ?: GermanWords.number(word)?.toDouble()
}
