package com.voicetasks

import java.util.Locale

/** The languages tasks can be dictated in. */
enum class SpokenLanguage(val label: String) {
    ENGLISH("English"),
    GERMAN("Deutsch");

    /** The tag for the speech recognizer, keeping the phone's own variant (en-GB, de-AT) when it has one. */
    fun speechTag(phone: Locale = Locale.getDefault()): String {
        val code = if (this == GERMAN) "de" else "en"
        if (phone.language == code && phone.country.isNotEmpty()) return "$code-${phone.country}"
        return if (this == GERMAN) "de-DE" else "en-US"
    }

    companion object {
        fun ofPhone(phone: Locale = Locale.getDefault()): SpokenLanguage =
            if (phone.language == "de") GERMAN else ENGLISH

        // Common words that exist in only one of the two. "in", "am", "an", "so", "die", "was" and
        // "tag" are left out because they're words in both.
        private val ENGLISH_WORDS = (
            "the a to my me i i'm it it's is and at on of for with when get by from that this need have remind call buy " +
                "today tomorrow tonight next week month day morning afternoon evening noon hour hours minutes " +
                "monday tuesday wednesday thursday friday saturday sunday urgent important note idea remember"
            ).split(' ').toSet()
        private val GERMAN_WORDS = (
            "der das den dem des ein eine einen einem einer ich mich mir mein meine meinen meiner es ist und um im zum zur " +
                "vom von mit für bis bei beim auf nach wenn sobald muss soll sollte bitte noch nicht daran dass erinnere erinner " +
                "heute morgen übermorgen abend mittag früh nächste nächsten nächster kommenden woche wochen monat tage tagen " +
                "stunde stunden minuten uhr halb viertel montag dienstag mittwoch donnerstag freitag samstag sonnabend sonntag " +
                "wochenende dringend wichtig eilig notiz idee kaufen anrufen schreiben machen"
            ).split(' ').toSet()
        private val WORD = Regex("""[\p{L}'’]+""")

        /**
         * The language of [text]. Watches transcribe in their own language, so the text decides;
         * [fallback] is used when it has no telling words.
         */
        fun detect(text: String, fallback: SpokenLanguage): SpokenLanguage {
            val words = WORD.findAll(text).map { it.value.lowercase().replace('’', '\'') }.toList()
            val english = words.count { it in ENGLISH_WORDS }
            val german = words.count { w -> w in GERMAN_WORDS || w.any { it in "äöüß" } }
            return when {
                german > english -> GERMAN
                english > german -> ENGLISH
                else -> fallback
            }
        }
    }
}
