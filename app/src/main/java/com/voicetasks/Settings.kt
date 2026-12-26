package com.voicetasks

import android.content.Context
import android.net.Uri
import androidx.core.content.edit
import androidx.core.net.toUri
import java.time.LocalTime
import java.time.format.DateTimeFormatter

class Settings(context: Context) {

    private val prefs = context.getSharedPreferences("settings", Context.MODE_PRIVATE)

    var vaultUri: Uri?
        get() = prefs.getString(KEY_VAULT, null)?.toUri()
        set(value) = prefs.edit { putString(KEY_VAULT, value?.toString()) }

    var inboxPath: String
        get() = prefs.getString(KEY_INBOX, null) ?: DEFAULT_INBOX
        set(value) = prefs.edit { putString(KEY_INBOX, value) }

    var format: TaskFormat
        get() = prefs.getString(KEY_FORMAT, null)?.let { runCatching { TaskFormat.valueOf(it) }.getOrNull() }
            ?: TaskFormat.EMOJI
        set(value) = prefs.edit { putString(KEY_FORMAT, value.name) }

    var saveMode: SaveMode
        get() = prefs.getString(KEY_SAVE_MODE, null)?.let { runCatching { SaveMode.valueOf(it) }.getOrNull() }
            ?: SaveMode.ONE_FILE
        set(value) = prefs.edit { putString(KEY_SAVE_MODE, value.name) }

    /** Folder inside the vault for [SaveMode.FILE_PER_TASK]; blank means the vault's top level. */
    var taskFolder: String
        get() = prefs.getString(KEY_TASK_FOLDER, null) ?: DEFAULT_TASK_FOLDER
        set(value) = prefs.edit { putString(KEY_TASK_FOLDER, value) }

    var noteStyle: NoteStyle
        get() = prefs.getString(KEY_NOTE_STYLE, null)?.let { runCatching { NoteStyle.valueOf(it) }.getOrNull() }
            ?: NoteStyle.TASK_LINE
        set(value) = prefs.edit { putString(KEY_NOTE_STYLE, value.name) }

    /** The language the phone listens for, and the one assumed when a note's text doesn't give it away. */
    var language: SpokenLanguage
        get() = prefs.getString(KEY_LANGUAGE, null)?.let { runCatching { SpokenLanguage.valueOf(it) }.getOrNull() }
            ?: SpokenLanguage.ofPhone()
        set(value) = prefs.edit { putString(KEY_LANGUAGE, value.name) }

    /** Listen for English and German at once; [language] is then only the first guess. */
    var eitherLanguage: Boolean
        get() = SpeechLanguages.canSwitch && prefs.getBoolean(KEY_EITHER_LANGUAGE, true)
        set(value) = prefs.edit { putBoolean(KEY_EITHER_LANGUAGE, value) }

    /** The vault index note (see [VaultIndex]), relative to the vault. */
    var indexPath: String
        get() = prefs.getString(KEY_INDEX, null) ?: DEFAULT_INDEX
        set(value) = prefs.edit { putString(KEY_INDEX, value) }

    /** Folder for notes the index has no place for; blank means the vault's top level. */
    var notesFolder: String
        get() = prefs.getString(KEY_NOTES_FOLDER, null) ?: DEFAULT_NOTES_FOLDER
        set(value) = prefs.edit { putString(KEY_NOTES_FOLDER, value) }

    /** "19:00" by default; blank turns the defaults off. */
    var defaultDueTime: String
        get() = prefs.getString(KEY_DEFAULT_TIME, null) ?: DEFAULT_DUE_TIME
        set(value) = prefs.edit { putString(KEY_DEFAULT_TIME, value) }

    /** The parsed [defaultDueTime], or null when it's blank or not a valid time. */
    val defaultDueTimeOrNull: LocalTime?
        get() = parseTime(defaultDueTime)

    companion object {
        const val DEFAULT_INBOX = "Inbox.md"
        const val DEFAULT_INDEX = "Voice Tasks Index.md"
        const val DEFAULT_NOTES_FOLDER = "Inbox"
        private const val KEY_LANGUAGE = "language"
        private const val KEY_EITHER_LANGUAGE = "either_language"
        private const val KEY_INDEX = "index_path"
        private const val KEY_NOTES_FOLDER = "notes_folder"
        const val DEFAULT_DUE_TIME = "19:00"
        private const val KEY_DEFAULT_TIME = "default_due_time"

        fun parseTime(value: String): LocalTime? =
            runCatching { LocalTime.parse(value.trim(), DateTimeFormatter.ofPattern("H:mm")) }.getOrNull()
        private const val KEY_NOTE_STYLE = "note_style"
        const val DEFAULT_TASK_FOLDER = "Tasks"
        private const val KEY_VAULT = "vault"
        private const val KEY_INBOX = "inbox"
        private const val KEY_FORMAT = "format"
        private const val KEY_SAVE_MODE = "save_mode"
        private const val KEY_TASK_FOLDER = "task_folder"
    }
}

enum class SaveMode {
    /** Append every task as a line in one file, like Inbox.md. */
    ONE_FILE,

    /** Create a new note for each task, named after it. */
    FILE_PER_TASK,
}

/** What goes inside each note in [SaveMode.FILE_PER_TASK]. */
enum class NoteStyle {
    /** A single Obsidian Tasks line, in the chosen [TaskFormat]. */
    TASK_LINE,

    /** TaskNotes properties (status, priority, due, tags…) in the frontmatter. */
    TASKNOTES,
}
