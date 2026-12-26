package com.voicetasks

import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.speech.RecognitionSupport
import android.speech.RecognitionSupportCallback
import android.speech.RecognizerIntent
import android.speech.SpeechRecognizer
import androidx.annotation.RequiresApi
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.asExecutor
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlin.coroutines.resume

/** Which languages the phone's speech recognizer listens for. */
object SpeechLanguages {

    /** Recognizers can switch language while you talk from Android 14 on. */
    val canSwitch: Boolean get() = Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE

    /** A listening request for [language], or, with [either], for whichever language is spoken, trying [language] first. */
    fun intent(language: SpokenLanguage, either: Boolean): Intent =
        Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
            .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
            .putExtra(RecognizerIntent.EXTRA_LANGUAGE, language.speechTag())
            .apply {
                if (either && canSwitch) {
                    val tags = ArrayList(SpokenLanguage.entries.map { it.speechTag() })
                    putExtra(RecognizerIntent.EXTRA_ENABLE_LANGUAGE_DETECTION, true)
                    putStringArrayListExtra(RecognizerIntent.EXTRA_LANGUAGE_DETECTION_ALLOWED_LANGUAGES, tags)
                    putExtra(RecognizerIntent.EXTRA_ENABLE_LANGUAGE_SWITCH, RecognizerIntent.LANGUAGE_SWITCH_QUICK_RESPONSE)
                    putStringArrayListExtra(RecognizerIntent.EXTRA_LANGUAGE_SWITCH_ALLOWED_LANGUAGES, tags)
                }
            }

    /** The languages whose on-device speech pack still has to be downloaded; empty when that can't be told. */
    suspend fun missing(context: Context): List<SpokenLanguage> {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU || !SpeechRecognizer.isOnDeviceRecognitionAvailable(context)) {
            return emptyList()
        }
        return SpokenLanguage.entries.filter { language ->
            val support = support(context, language) ?: return@filter false
            val code = language.speechTag().substringBefore('-')
            fun List<String>.covers() = any { it.substringBefore('-').equals(code, ignoreCase = true) }
            !support.installedOnDeviceLanguages.covers() && support.supportedOnDeviceLanguages.covers()
        }
    }

    /** Asks Android to download the speech pack for [language]; Android may show its own dialog. */
    @RequiresApi(Build.VERSION_CODES.TIRAMISU)
    fun download(context: Context, language: SpokenLanguage) {
        val recognizer = SpeechRecognizer.createOnDeviceSpeechRecognizer(context)
        recognizer.triggerModelDownload(intent(language, either = false))
        // The request is sent once the recognizer has connected; destroying it right away would drop it.
        Handler(Looper.getMainLooper()).postDelayed({ recognizer.destroy() }, 10_000)
    }

    @RequiresApi(Build.VERSION_CODES.TIRAMISU)
    private suspend fun support(context: Context, language: SpokenLanguage): RecognitionSupport? =
        withContext(Dispatchers.Main) {
            val recognizer = SpeechRecognizer.createOnDeviceSpeechRecognizer(context)
            try {
                suspendCancellableCoroutine { done ->
                    recognizer.checkRecognitionSupport(
                        intent(language, either = false),
                        Dispatchers.Main.asExecutor(),
                        object : RecognitionSupportCallback {
                            override fun onSupportResult(support: RecognitionSupport) {
                                if (done.isActive) done.resume(support)
                            }
                            override fun onError(error: Int) {
                                if (done.isActive) done.resume(null)
                            }
                        },
                    )
                }
            } finally {
                recognizer.destroy()
            }
        }
}
