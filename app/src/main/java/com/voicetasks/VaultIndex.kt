package com.voicetasks

import android.content.Context
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.IOException
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter

/** A spoken note, filed as its own Obsidian note: [folder]/[title].md. Blank [folder] means unsorted. */
data class ParsedNote(val title: String, val text: String, val folder: String = "")

/** One line of the vault index: a folder and what belongs in it. */
data class IndexEntry(val folder: String, val description: String = "")

/**
 * The vault index: a note the user keeps in the vault, listing the folders spoken notes can go to,
 * one per line, each with what belongs there:
 *
 *     - Projects/Garden: plans and ideas for the garden
 *     - Reference/Recipes: recipes and cooking tips
 *
 * The model reads it to pick a folder for each note.
 */
object VaultIndex {

    // Keeps the prompt within what the on-device models accept.
    private const val MAX_ENTRIES = 60
    private const val MAX_DESCRIPTION = 120

    private val ITEM = Regex("""^\s*[-*+]\s+(.+)$""")
    private val SEPARATOR = Regex("""\s*(?::|\s[-–—]\s)\s*""")

    fun parse(markdown: String): List<IndexEntry> {
        var inFrontmatter = false
        return markdown.lines().withIndex().mapNotNull { (i, line) ->
            if (line.trim() == "---" && (i == 0 || inFrontmatter)) {
                inFrontmatter = !inFrontmatter
                return@mapNotNull null
            }
            if (inFrontmatter) return@mapNotNull null
            val item = ITEM.find(line)?.groupValues?.get(1) ?: return@mapNotNull null
            val split = SEPARATOR.find(item)
            val folder = cleanFolder(if (split != null) item.substring(0, split.range.first) else item)
            val description = split?.let { item.substring(it.range.last + 1).trim().take(MAX_DESCRIPTION) }.orEmpty()
            folder.takeIf { it.isNotEmpty() }?.let { IndexEntry(it, description) }
        }.distinctBy { it.folder.lowercase() }.take(MAX_ENTRIES)
    }

    /** "`[[Projects/Garden/]]`" → "Projects/Garden". */
    fun cleanFolder(value: String): String =
        VaultWriter.splitPath(value.trim().removePrefix("`").removeSuffix("`").removePrefix("[[").removeSuffix("]]"))
            .joinToString("/")

    /** The folder from [entries] that [answer] names, ignoring case, or "" when it names none. */
    fun match(answer: String, entries: List<IndexEntry>): String {
        val wanted = cleanFolder(answer).lowercase()
        if (wanted.isEmpty()) return ""
        return entries.firstOrNull { it.folder.lowercase() == wanted }?.folder.orEmpty()
    }

    /** A starter index listing [folders], for the user to describe. */
    fun template(folders: List<String>): String = buildString {
        appendLine("# Voice Tasks index")
        appendLine()
        appendLine("Voice Tasks files each spoken note into one of the folders below. After each folder,")
        appendLine("write what belongs there: the clearer the description, the better the sorting.")
        appendLine("Delete folders you never want notes in. Notes that fit nowhere go to the")
        appendLine("folder for unsorted notes in Voice Tasks' settings.")
        appendLine()
        folders.forEach { appendLine("- $it: ") }
    }

    /** Reads the index from the vault; empty when there's no vault or no index note. */
    suspend fun load(context: Context): List<IndexEntry> = withContext(Dispatchers.IO) {
        val settings = Settings(context)
        val vault = settings.vaultUri ?: return@withContext emptyList()
        runCatching { VaultWriter(context).readPath(vault, settings.indexPath) }.getOrNull()
            ?.let { parse(it) }
            .orEmpty()
    }

    /**
     * Creates the index note from the vault's folders. Returns false, writing nothing, when it
     * already exists. Throws [IOException] if the vault can't be read or written.
     */
    suspend fun create(context: Context): Boolean = withContext(Dispatchers.IO) {
        val settings = Settings(context)
        val vault = settings.vaultUri ?: throw IOException("Choose your Obsidian vault folder first")
        val writer = VaultWriter(context)
        if (writer.readPath(vault, settings.indexPath) != null) return@withContext false
        writer.writeNew(vault, settings.indexPath, template(writer.listFolders(vault)))
        true
    }
}

/** A filed note: the date it was made in the properties, then what was said. */
object NoteFormatter {
    private val TIMESTAMP = DateTimeFormatter.ofPattern("yyyy-MM-dd'T'HH:mm")

    fun format(note: ParsedNote, created: LocalDateTime): String = buildString {
        appendLine("---")
        appendLine("created: ${created.format(TIMESTAMP)}")
        appendLine("source: voice")
        appendLine("---")
        appendLine(note.text)
    }

    /** A title from the note's first words, for when the model gave none. */
    fun fallbackTitle(text: String): String =
        text.trim().trimEnd('.', '!', '?').split(Regex("""\s+""")).take(6).joinToString(" ").ifEmpty { "Voice note" }
}
