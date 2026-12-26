package com.voicetasks

import android.util.Log
import androidx.core.content.edit
import io.rebble.pebblekit2.client.BasePebbleListenerService
import io.rebble.pebblekit2.client.DefaultPebbleSender
import io.rebble.pebblekit2.common.model.PebbleDictionary
import io.rebble.pebblekit2.common.model.PebbleDictionaryItem
import io.rebble.pebblekit2.common.model.ReceiveResult
import io.rebble.pebblekit2.common.model.WatchIdentifier
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import org.json.JSONArray
import java.time.Instant
import java.time.LocalDateTime
import java.time.ZoneId
import java.util.UUID

/**
 * Receives transcripts dictated in the Voice Tasks Pebble app (the `pebble` folder), saves them
 * like any other capture, and sends the result back so the watch can show "Added 2 tasks…".
 *
 * The Pebble app binds this service while the watchapp is open, so Voice Tasks doesn't need to be running.
 */
class PebbleCaptureService : BasePebbleListenerService() {

    override val coroutineScope: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.Default)

    override suspend fun onMessageReceived(
        watchappUUID: UUID,
        data: PebbleDictionary,
        watch: WatchIdentifier,
    ): ReceiveResult {
        if (watchappUUID != WATCHAPP_UUID) return ReceiveResult.Nack
        val text = (data[KEY_TEXT] as? PebbleDictionaryItem.Text)?.value ?: return ReceiveResult.Nack

        // Older watchapps send only the text.
        val id = (data[KEY_ID] as? PebbleDictionaryItem.UInt32)?.value
        val said = (data[KEY_TIME] as? PebbleDictionaryItem.UInt32)?.value
        // A note that waited on the watch still means "tomorrow" as of when it was said.
        val now = said?.let { LocalDateTime.ofInstant(Instant.ofEpochSecond(it.toLong()), ZoneId.systemDefault()) }
            ?: LocalDateTime.now()

        // Acknowledge at once: parsing can take a few seconds, longer than the watch waits for an ack.
        coroutineScope.launch {
            val (ok, reply) = if (text.isBlank()) {
                false to "Didn't catch that"
            } else {
                runCatching { saveOnce(id?.let { "${watch.value}/$it" }, text, now) }
                    .fold({ true to it }, { false to "Couldn't save: ${it.message}" })
            }
            sendResult(watch, id, ok, reply)
        }
        return ReceiveResult.Ack
    }

    /**
     * Saves a note and returns the reply for the watch. The watch sends a note again when it got no
     * answer, even if the note was saved, so replies are remembered by [key] and a repeat gets the
     * same reply without being written twice. One at a time, so a repeat waits for the first try.
     */
    private suspend fun saveOnce(key: String?, text: String, now: LocalDateTime): String = saveLock.withLock {
        val replies = getSharedPreferences("pebble_replies", MODE_PRIVATE)
        val done = JSONArray(replies.getString("replies", null) ?: "[]")
        val entries = (0 until done.length()).map { done.getJSONArray(it) }
        if (key != null) entries.firstOrNull { it.getString(0) == key }?.let { return it.getString(1) }

        val saved = TaskSaver.save(applicationContext, text, now)
        val reply = "${saved.summary}\n(${saved.engine.label})"
        if (key != null) {
            val kept = entries.takeLast(REMEMBERED_REPLIES - 1) + JSONArray(listOf(key, reply))
            replies.edit(commit = true) { putString("replies", JSONArray(kept).toString()) }
        }
        reply
    }

    private suspend fun sendResult(watch: WatchIdentifier, id: UInt?, ok: Boolean, reply: String) {
        val sender = DefaultPebbleSender(applicationContext)
        try {
            val result = sender.sendDataToPebble(
                WATCHAPP_UUID,
                buildMap {
                    put(KEY_RESULT, PebbleDictionaryItem.Text(reply.take(MAX_REPLY)))
                    put(KEY_OK, PebbleDictionaryItem.UInt8(if (ok) 1u else 0u))
                    if (id != null) put(KEY_ID, PebbleDictionaryItem.UInt32(id))
                },
                listOf(watch),
            )
            Log.d(TAG, "Sent the result to the Pebble: $result")
        } catch (e: Exception) {
            Log.w(TAG, "Couldn't send the result to the Pebble", e)
        } finally {
            sender.close()
        }
    }

    private companion object {
        const val TAG = "PebbleCapture"

        // Must match pebble/package.json: its uuid, and its messageKeys, which the SDK numbers from 10000.
        val WATCHAPP_UUID: UUID = UUID.fromString("6c1f3b52-8e4a-4d7b-9a35-2f0c9e71d4a8")
        val KEY_TEXT = 10000u
        val KEY_RESULT = 10001u
        val KEY_OK = 10002u
        val KEY_ID = 10003u
        val KEY_TIME = 10004u

        val saveLock = Mutex()

        // The watch keeps far fewer notes than this, so a repeat is always recognized.
        const val REMEMBERED_REPLIES = 30

        // The watch's inbox is sized for this.
        const val MAX_REPLY = 400
    }
}
