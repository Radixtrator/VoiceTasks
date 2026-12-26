package com.voicetasks

import java.time.LocalDateTime

/**
 * The no-AI fallback: turns the whole transcript into one task, pulling out a date,
 * a priority and any spoken tags. Used when no on-device model is available or the
 * model's answer can't be read.
 */
object RuleParser {

    private fun rx(pattern: String) = Regex(pattern, RegexOption.IGNORE_CASE)

    private val TAG = rx("""(?:\bhashtag\s+|\btag(?:\s+it)?(?:\s+(?:as|with))?\s+|#)([\p{L}\p{N}_/-]+)""")

    private const val SET = """(?:(?:(?:mark|make|set)\s+(?:it|this)\s+(?:as\s+)?|it'?s\s+|this\s+is\s+)?)"""

    // Checked in order, so "not urgent" is seen before "urgent".
    private val PRIORITIES = listOf(
        rx("""\b${SET}(?:the\s+)?lowest\s+priority\b""") to Priority.LOWEST,
        rx("""\b$SET(?:low\s+priority|not\s+(?:urgent|important)|no\s+rush|whenever)\b""") to Priority.LOW,
        rx("""\b${SET}(?:medium|normal)\s+priority\b""") to Priority.MEDIUM,
        rx("""\b$SET(?:(?:super|really|very)\s+(?:urgent|important)|top\s+priority|highest\s+priority|critical|asap|as\s+soon\s+as\s+possible)\b""") to Priority.HIGHEST,
        rx("""\b$SET(?:urgent|important|high\s+priority)\b""") to Priority.HIGH,
    )

    private val TRAILING = rx("""(?:,?\s+(?:and|but|so|it'?s|it\s+is))+$""")
    private val FILLER = rx("""^(?:(?:ok(?:ay)?|um+|uh+|so|hey|and|also)\b[,\s]*)+""")
    private val LEAD_IN = rx(
        """^(?:(?:please\s+)?(?:remind\s+me\s+(?:to\s+)?|remember\s+to\s+|don'?t\s+forget\s+(?:to\s+)?|add\s+(?:a\s+)?(?:task\s+)?(?:to\s+)?|""" +
            """i\s+(?:need|have|want|ought|got)\s+to\s+|i\s+(?:gotta|should|must)\s+|i'?ve\s+got\s+to\s+|to\s*do\s+))+""",
    )

    // "Note that…", "idea:", "remember that…": what follows is a note, not a task.
    private val NOTE_LEAD_IN = rx(
        """^(?:(?:take|make)\s+a\s+note(?:\s+that)?|note(?:\s+to\s+self)?(?:\s+that)?|(?:an?\s+)?idea|""" +
            """remember\s+that|(?:write|jot)\s+(?:this\s+)?down(?:\s+that)?)\b[\s,:.-]*""",
    )

    // The German versions. "Tag" means "day" here, so only "Hashtag" marks a tag.
    private object German {
        val TAG = rx("""(?:${EDGE_START}(?:hashtag|schlagwort|stichwort)\s+|#)([\p{L}\p{N}_/-]+)""")

        private const val SET = """(?:(?:(?:es|das)\s+)?(?:ist|hat|mit)\s+|es\s+)?"""
        private const val VERY = """(?:sehr|super|extrem|äußerst|total|ganz|besonders)"""
        private const val URGENT = """(?:dringend|wichtig|eilig)"""

        private fun priority(words: String) = rx("""$EDGE_START$SET(?:$words)$EDGE_END""")

        val PRIORITIES = listOf(
            priority("""(?:die\s+)?(?:niedrigste|geringste)[rn]?\s+priorität""") to Priority.LOWEST,
            priority(
                """(?:niedrige|geringe)[rn]?\s+priorität|nicht\s+(?:(?:so|sehr|besonders)\s+)?$URGENT|unwichtig|keine\s+eile|eilt\s+nicht""",
            ) to Priority.LOW,
            priority("""(?:mittlere|normale)[rn]?\s+priorität""") to Priority.MEDIUM,
            priority(
                """$VERY\s+$URGENT|(?:die\s+)?(?:höchste|oberste)[rn]?\s+priorität|kritisch|asap|sofort|schnellstmöglich|""" +
                    """so\s+(?:schnell|bald)\s+wie\s+möglich""",
            ) to Priority.HIGHEST,
            priority("""$URGENT|hohe[rn]?\s+priorität|eilt""") to Priority.HIGH,
        )

        val FILLER = rx("""^(?:(?:ok(?:ay)?|ähm*|öhm*|hm+|also|so|hey|hallo|ach|oh|ja|und|dann|außerdem)$EDGE_END[,\s]*)+""")

        private const val ADVERBS = """(?:(?:noch|unbedingt|auch|mal|bitte|dann)\s+)*"""
        private const val MODAL = """(?:muss|müsste|soll|sollte|will|möchte)"""
        val REMINDER = rx(
            """^(?:bitte\s+)?(?:erinner[et]?\s+mich\s+(?:bitte\s+)?|vergiss\s+(?:bitte\s+)?nicht|nicht\s+vergessen|""" +
                """denke?\s+(?:bitte\s+)?(?:daran|dran))[\s,:]*""" +
                """(?:(?:daran|dran)[\s,]+)?(?:dass\s+ich\s+|an\s+(?:(?:den|die|das|meine?n?)\s+)?)?""",
        )
        val LEAD_IN = rx(
            """^(?:(?:ich\s+$MODAL|$MODAL\s+ich)\s+$ADVERBS|bitte\s+|(?:neue\s+)?aufgabe[\s:,]+|to[\s-]?do[\s:,]+)+""",
        )
        val TRAILING = rx("""(?:,?\s+(?:und|aber|also|bitte|es\s+ist|das\s+ist))+$""")

        val NOTE_LEAD_IN = rx(
            """^(?:(?:mache?|erstelle)\s+(?:(?:dir|mir)\s+)?eine\s+notiz|notiz(?:\s+an\s+mich)?|notiere?(?:\s+(?:dir|mir))?|""" +
                """(?:(?:eine|neue)\s+)?idee|merke?\s+dir|schreibe?\s+(?:(?:dir|mir|das|mal)\s+)*auf)(?:\s*,?\s*dass)?$EDGE_END[\s,:.-]*""",
        )

        private val ZU_VERB = rx("""\s+zu\s+(\p{L}+n)$""")
        private val PREFIX_ZU_VERB =
            rx("""(?<=\s|^)(ab|an|auf|aus|bei|durch|ein|her|hin|los|mit|nach|um|vor|vorbei|weg|weiter|zurück|zusammen)zu(\p{L}+n)$""")
        private val TRAILING_MODAL = rx("""\s+$MODAL$""")

        /** "erinnere mich daran, Sam anzurufen" → "Sam anrufen". */
        fun stripReminder(text: String): String {
            val lead = REMINDER.find(text) ?: return text
            var t = text.substring(lead.range.last + 1).trimEnd(' ', ',', '.', '!')
            t = TRAILING_MODAL.replace(t, "")
            t = ZU_VERB.replace(t, " $1")
            return PREFIX_ZU_VERB.replace(t, "$1$2")
        }
    }

    /** The note in [transcript] when it starts with "note that", "idea" or similar, otherwise null. */
    fun parseNote(transcript: String, language: SpokenLanguage = SpokenLanguage.ENGLISH): String? {
        val german = language == SpokenLanguage.GERMAN
        val text = (if (german) German.FILLER else FILLER).replace(transcript.trim(), "")
        val lead = (if (german) German.NOTE_LEAD_IN else NOTE_LEAD_IN).find(text) ?: return null
        return cleanNote(text.substring(lead.range.last + 1), language).ifEmpty { null }
    }

    /** Tidies note text: drops a leading "note that", collapses spaces, capitalizes, ends with a full stop. */
    fun cleanNote(text: String, language: SpokenLanguage = SpokenLanguage.ENGLISH): String {
        val german = language == SpokenLanguage.GERMAN
        var t = text.replace(Regex("""\s+"""), " ").trim()
        t = t.replace(Regex("""\s+([,.;:!?])"""), "$1")
        t = (if (german) German.FILLER else FILLER).replace(t, "")
        (if (german) German.NOTE_LEAD_IN else NOTE_LEAD_IN).find(t)?.let { t = t.substring(it.range.last + 1) }
        t = t.trim(' ', ',', ';', ':', '-')
        if (t.isEmpty()) return t
        if (t.last() !in ".!?") t += "."
        return t.replaceFirstChar { it.uppercaseChar() }
    }

    fun parse(
        transcript: String,
        now: LocalDateTime,
        places: List<Place> = emptyList(),
        language: SpokenLanguage = SpokenLanguage.ENGLISH,
    ): List<ParsedTask> {
        val german = language == SpokenLanguage.GERMAN
        val today = now.toLocalDate()
        var text = transcript.trim()
        if (text.isEmpty()) return emptyList()

        val tags = mutableListOf<String>()
        text = (if (german) German.TAG else TAG).replace(text) { tags += it.groupValues[1].lowercase(); " " }

        var priority: Priority? = null
        for ((regex, p) in if (german) German.PRIORITIES else PRIORITIES) {
            val m = regex.find(text) ?: continue
            priority = p
            text = text.removeRange(m.range)
            break
        }

        val place = PlaceResolver.find(text, places, language)
        place?.let { text = text.removeRange(it.range) }

        // "in 20 minutes" sets both the date and the time; otherwise look for each separately.
        val relative = RelativeTimeResolver.find(text, now, language)
        val date = if (relative == null) DateResolver.find(text, today, language) else null
        val time = if (relative == null) TimeResolver.find(text, language) else null
        text = text.removeRanges(listOfNotNull(relative?.range, date?.range, time?.range))

        val cleaned = clean(text, language).ifEmpty { clean(transcript, language) }
        return listOf(
            ParsedTask(
                cleaned,
                relative?.dateTime?.toLocalDate() ?: date?.date,
                priority,
                tags,
                relative?.dateTime?.toLocalTime() ?: time?.time,
                place?.place,
            ),
        )
    }

    /** Tidies task text: drops filler and "remind me to", collapses spaces, capitalizes. */
    fun clean(text: String, language: SpokenLanguage = SpokenLanguage.ENGLISH): String {
        val german = language == SpokenLanguage.GERMAN
        var t = text.replace(Regex("""\s+"""), " ").trim()
        t = t.replace(Regex("""\s+([,.;:!?])"""), "$1")
        if (german) {
            t = German.FILLER.replace(t.trimStart(' ', ',', '.', ';', ':', '-'), "")
            t = German.LEAD_IN.replace(German.stripReminder(t), "")
        } else {
            t = FILLER.replace(t, "")
            t = LEAD_IN.replace(t, "")
        }
        t = t.trim(' ', ',', '.', ';', ':', '-')
        t = t.replace(if (german) German.TRAILING else TRAILING, "")
        t = t.trim(' ', ',', '.', ';', ':', '-')
        return t.replaceFirstChar { it.uppercaseChar() }
    }
}
