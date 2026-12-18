package com.voicetasks

import android.content.Context
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.IOException
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.ZonedDateTime

/** Transcript in, tasks in the vault out. Shared by the capture card, the share sheet and the watch. */
object TaskSaver {

    data class Saved(
        val tasks: List<ParsedTask>,
        val destination: String,
        val engine: TaskParser.Engine,
        val notes: List<ParsedNote> = emptyList(),
    ) {
        /** "Added 2 tasks to Inbox.md and 1 note to Projects/Garden". */
        val summary: String
            get() {
                val folders = notes.map { it.folder }.distinct()
                val parts = buildList {
                    if (tasks.isNotEmpty()) add("${count(tasks.size, "task")} to $destination")
                    if (notes.isNotEmpty()) add(count(notes.size, "note") + if (folders.size == 1) " to ${folders[0]}" else "")
                }
                return if (parts.isEmpty()) "Nothing to add" else "Added ${parts.joinToString(" and ")}"
            }

        private fun count(n: Int, noun: String) = if (n == 1) "1 $noun" else "$n ${noun}s"
    }

    /**
     * Parses [transcript] the way [save] would, including the default date and time,
     * without writing anything.
     */
    suspend fun parse(context: Context, transcript: String, now: LocalDateTime = LocalDateTime.now()): TaskParser.Result {
        val today = now.toLocalDate()
        val result = TaskParser.parse(context, transcript, now)
        val defaultTime = Settings(context).defaultDueTimeOrNull ?: return result
        return result.copy(tasks = result.tasks.map { it.withDueDefaults(today, defaultTime) })
    }

    /** Where tasks will go with the current settings, for messages like "Added 2 tasks to Inbox.md". */
    fun destination(settings: Settings, today: LocalDate): String = when (settings.saveMode) {
        SaveMode.ONE_FILE -> VaultWriter.resolvePath(settings.inboxPath, today)
        SaveMode.FILE_PER_TASK ->
            VaultWriter.resolvePath(settings.taskFolder, today).trim('/').ifEmpty { "the vault" }.let { "$it/" }
    }

    /** Parses [transcript] and writes the tasks. Throws [IOException] if the vault can't be written. */
    suspend fun save(context: Context, transcript: String, now: LocalDateTime = LocalDateTime.now()): Saved {
        val today = now.toLocalDate()
        val settings = Settings(context)
        val vault = settings.vaultUri ?: throw IOException("Choose your Obsidian vault folder in Voice Tasks first")
        val result = parse(context, transcript, now)
        val lines = result.tasks.map { TaskFormatter.format(it, settings.format) }
        val writer = VaultWriter(context)

        val reminders = withContext(Dispatchers.IO) {
            // Notes the index had no folder for go to the unsorted folder.
            val unsorted = VaultWriter.splitPath(settings.notesFolder).joinToString("/")
            for ((folder, notes) in result.notes.groupBy { it.folder.ifEmpty { unsorted } }) {
                writer.createNotes(vault, folder, notes.map { it.title to NoteFormatter.format(it, now) }, today)
            }
            if (result.tasks.isEmpty()) return@withContext emptyList()
            when (settings.saveMode) {
                SaveMode.ONE_FILE -> {
                    val file = writer.append(vault, settings.inboxPath, lines, today)
                    result.tasks.zip(lines).mapNotNull { (task, line) ->
                        task.place?.let { PlaceReminder(it.id, task.text, file.toString(), line) }
                    }
                }
                SaveMode.FILE_PER_TASK -> {
                    val created = ZonedDateTime.now()
                    val notes = result.tasks.zip(lines) { task, line ->
                        task.text to when (settings.noteStyle) {
                            NoteStyle.TASK_LINE -> "$line\n"
                            NoteStyle.TASKNOTES -> TaskNotesFormatter.format(task, created)
                        }
                    }
                    val files = writer.createNotes(vault, settings.taskFolder, notes, today)
                    result.tasks.indices.mapNotNull { i ->
                        val task = result.tasks[i]
                        task.place?.let {
                            val line = if (settings.noteStyle == NoteStyle.TASK_LINE) lines[i] else null
                            PlaceReminder(it.id, task.text, files[i].toString(), line)
                        }
                    }
                }
            }
        }
        if (reminders.isNotEmpty()) PlaceReminders.add(context, reminders)
        return Saved(
            result.tasks,
            destination(settings, today),
            result.engine,
            result.notes.map { it.copy(folder = it.folder.ifEmpty { settings.notesFolder.trim('/').ifEmpty { "the vault" } }) },
        )
    }
}
