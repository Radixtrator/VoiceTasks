package com.voicetasks

import android.util.Log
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

        // Acknowledge at once: parsing can take a few seconds, longer than the watch waits for an ack.
        coroutineScope.launch {
            val (ok, reply) = if (text.isBlank()) {
                false to "Didn't catch that"
            } else {
                runCatching { TaskSaver.save(applicationContext, text) }
                    .fold({ true to "${it.summary}\n(${it.engine.label})" }, { false to "Couldn't save: ${it.message}" })
            }
            sendResult(watch, ok, reply)
        }
        return ReceiveResult.Ack
    }

    private suspend fun sendResult(watch: WatchIdentifier, ok: Boolean, reply: String) {
        val sender = DefaultPebbleSender(applicationContext)
        try {
            val result = sender.sendDataToPebble(
                WATCHAPP_UUID,
                mapOf(
                    KEY_RESULT to PebbleDictionaryItem.Text(reply.take(MAX_REPLY)),
                    KEY_OK to PebbleDictionaryItem.UInt8(if (ok) 1u else 0u),
                ),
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

        // The watch's inbox is sized for this.
        const val MAX_REPLY = 400
    }
}
