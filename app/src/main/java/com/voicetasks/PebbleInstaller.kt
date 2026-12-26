package com.voicetasks

import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import androidx.core.content.FileProvider
import java.io.File

/** Hands the watchapp bundled in this app to the Pebble app, which installs it on the watch. */
object PebbleInstaller {

    private const val ASSET = "VoiceTasks.pbw"
    private const val PEBBLE_APP = "coredevices.coreapp"

    /** False in local builds made without building `pebble/` first. */
    fun isBundled(context: Context): Boolean = ASSET in context.assets.list("").orEmpty()

    /** Opens the watchapp in the Pebble app. Returns false if that isn't installed. */
    fun install(context: Context): Boolean {
        val file = File(context.cacheDir, "pebble/$ASSET")
        file.parentFile?.mkdirs()
        context.assets.open(ASSET).use { input -> file.outputStream().use { input.copyTo(it) } }
        val uri = FileProvider.getUriForFile(context, "${context.packageName}.files", file)
        val intent = Intent(Intent.ACTION_VIEW)
            .setDataAndType(uri, "application/octet-stream")
            .setPackage(PEBBLE_APP)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        return try {
            context.startActivity(intent)
            true
        } catch (_: ActivityNotFoundException) {
            false
        }
    }
}
