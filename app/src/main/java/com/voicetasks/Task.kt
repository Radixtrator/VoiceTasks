package com.voicetasks

import java.time.LocalDate
import java.time.LocalTime
import java.time.ZonedDateTime
import java.time.format.DateTimeFormatter

enum class Priority(val emoji: String) {
    HIGHEST("🔺"),
    HIGH("⏫"),
    MEDIUM("🔼"),
    LOW("🔽"),
    LOWEST("⏬");

    val dataview: String get() = name.lowercase()

    companion object {
        fun parse(value: String?): Priority? =
            entries.firstOrNull { it.name.equals(value?.trim(), ignoreCase = true) }
    }
}

data class ParsedTask(
    val text: String,
    val due: LocalDate? = null,
    val priority: Priority? = null,
    val tags: List<String> = emptyList(),
    val time: LocalTime? = null,
    val place: Place? = null,
) {
    /**
     * Fills in a missing date with [today] and a missing time with [defaultTime].
     * Place tasks with no date or time are left alone: they're due when you get there.
     */
    fun withDueDefaults(today: LocalDate, defaultTime: LocalTime): ParsedTask =
        if (place != null && due == null && time == null) this else copy(due = due ?: today, time = time ?: defaultTime)

    /** Human-readable summary for the capture card and the parser test box. */
    val preview: String
        get() = buildString {
            append(text)
            priority?.let { append(' ').append(it.emoji) }
            due?.let { append(" · ").append(it) }
            time?.let { append(if (due == null) " · " else " ").append(it) }
            place?.let { append(" · 📍").append(it.name) }
        }
}

/**
 * The two field styles Obsidian Tasks (and TaskForge) understand.
 * In [EMOJI] lines a timed task also gets TaskForge's "⏰ HH:mm", which it turns into a notification.
 * Every line is marked to be archived when it's done ("🏁 archive" / "[onCompletion:: archive]"),
 * which TaskForge acts on so finished tasks don't pile up.
 */
enum class TaskFormat { EMOJI, DATAVIEW }

object TaskFormatter {

    private val HOUR_MINUTE = DateTimeFormatter.ofPattern("HH:mm")
    /** TaskForge's on-completion action: archive the task when it's ticked off. */
    const val ON_COMPLETION = "archive"

    fun format(task: ParsedTask, format: TaskFormat): String = buildString {
        append("- [ ] ").append(task.text)
        (cleanTags(task.tags) + listOfNotNull(task.place?.let { "place/${it.slug}" })).forEach { append(" #").append(it) }
        when (format) {
            TaskFormat.EMOJI -> {
                // Obsidian Tasks reads fields from the end of the line and stops at the first one it
                // doesn't know, so TaskForge's ⏰ has to come before priority and dates.
                if (task.due != null && task.time != null) append(" ⏰ ").append(task.time.format(HOUR_MINUTE))
                task.priority?.let { append(' ').append(it.emoji) }
                task.due?.let { append(" 📅 ").append(it) }
                append(" 🏁 ").append(ON_COMPLETION)
            }
            TaskFormat.DATAVIEW -> {
                task.priority?.let { append(" [priority:: ").append(it.dataview).append(']') }
                task.due?.let { append(" [due:: ").append(it).append(']') }
                append(" [onCompletion:: ").append(ON_COMPLETION).append(']')
            }
        }
    }

    // Obsidian tags can't contain spaces or be purely numeric.
    fun cleanTags(tags: List<String>): List<String> = tags
        .map { it.lowercase().replace(Regex("""[^\p{L}\p{N}_/-]"""), "") }
        .filter { it.isNotEmpty() && !it.all(Char::isDigit) }
        .distinct()
}

/** Notes go into the daily note as bullets stamped with the time they were said: "- 14:32 Idea…". */
object NoteFormatter {
    private val HOUR_MINUTE = DateTimeFormatter.ofPattern("HH:mm")

    fun format(note: String, time: LocalTime): String = "- ${time.format(HOUR_MINUTE)} $note"
}

/**
 * A TaskNotes task note: YAML properties only, with the title kept in the file name.
 * Uses task tag "task", status "open", and TaskForge's five priorities
 * (highest/high/medium/low/lowest, "none" when unset). A timed task gets a reminder at its due time,
 * in the TaskNotes plugin's reminder format. Like task lines, every note carries TaskForge's
 * on-completion action (onCompletion: archive), so TaskForge archives it when you mark it done;
 * the TaskNotes plugin ignores the key.
 */
object TaskNotesFormatter {

    private const val TASK_TAG = "task"
    private val TIMESTAMP = DateTimeFormatter.ofPattern("yyyy-MM-dd'T'HH:mm:ss.SSSXXX")
    private val HOUR_MINUTE = DateTimeFormatter.ofPattern("HH:mm")

    fun format(task: ParsedTask, now: ZonedDateTime): String = buildString {
        val timestamp = now.format(TIMESTAMP)
        appendLine("---")
        appendLine("status: open")
        appendLine("priority: ${task.priority?.dataview ?: "none"}")
        // Same shape TaskForge writes: a quoted local date-time, or a bare date.
        task.due?.let { due ->
            appendLine(task.time?.let { "due: \"${due}T${it.format(HOUR_MINUTE)}\"" } ?: "due: $due")
        }
        appendLine("tags:")
        (listOf(TASK_TAG) + TaskFormatter.cleanTags(task.tags)).distinct().forEach { appendLine("  - $it") }
        if (task.due != null && task.time != null) {
            appendLine("reminders:")
            appendLine("  - id: rem_${now.toInstant().toEpochMilli()}_due")
            appendLine("    type: relative")
            appendLine("    relatedTo: due")
            appendLine("    offset: PT0M")
        }
        task.place?.let {
            appendLine("contexts:")
            appendLine("  - ${it.slug}")
        }
        appendLine("onCompletion: ${TaskFormatter.ON_COMPLETION}")
        appendLine("dateCreated: $timestamp")
        appendLine("dateModified: $timestamp")
        appendLine("---")
    }
}
