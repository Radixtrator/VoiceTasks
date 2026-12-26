# Voice Tasks

Dictate tasks on your Android phone or Wear OS watch and have them land in your Obsidian vault,
ready for [TaskForge](https://taskforge.md/), the Obsidian Tasks plugin, or TaskNotes.

Press a button, say something like

> "Remind me to email Sam on Monday at 10, it's urgent. Buy milk when I get to the grocery store,
> and take the trash out in an hour."

and about a second later you have three tasks, each with the right due date, time, priority and place.

Everything runs on the device. Speech recognition uses Android's on-device recognizer, and parsing
uses Gemini Nano when the phone has it. Nothing is sent to a server.

## Features

- **One tap to capture:** the phone's assistant gesture or button, a Quick Settings tile, a launcher shortcut you can map to Samsung's side
  key, a share target, or the watch app. The capture card works on a foldable's cover screen.
- **Several tasks in one breath:** the on-device model splits a rambling note into separate tasks.
- **Tasks and notes, filed by an index:** ideas and facts ("note that the wifi password is
  blue42", "idea: raised beds along the fence") are told apart from things to do. Each becomes its
  own note, with a short title, in the folder that fits it best. The model picks the folder from an
  index note in your vault (`Voice Tasks Index.md`), where each line is a folder and what belongs
  there: `- Projects/Garden: plans and ideas for the garden`. Settings › Notes can create a starter
  index from your folders. Notes that fit nowhere go to `Inbox`. Without a model, a note needs to
  start with "note", "idea" or "remember that", and goes to `Inbox`.
- **Natural dates and times:** "tomorrow", "next Friday", "the 1st", "November 3rd", "at 3 pm",
  "quarter to six", "in 20 minutes", "in an hour and a half". Phrases the built-in rules don't know
  ("first thing tomorrow", "end of day") are worked out by Gemini Nano.
- **English and German:** speak either one; on Android 14+ the recognizer is asked to switch by
  itself. You can also fix one language in settings or with 🌐 on the capture card. German dates
  and times work too: "übermorgen", "nächsten Freitag", "am 3. November", "um halb acht",
  "in anderthalb Stunden", "wenn ich im Supermarkt bin".
- **Default due time:** tasks with no date are due today, and tasks with no time get a default
  (19:00 unless you change it).
- **Reminders:** every task with a due time gets a reminder at that time. Emoji-style task lines
  carry TaskForge's `⏰ 19:00`, which TaskForge notifies for, and TaskNotes notes get a
  `reminders` entry at the due time.
- **Archived when done:** every task carries TaskForge's on-completion action, so TaskForge
  archives it when you mark it done: `🏁 archive` on emoji lines, `[onCompletion:: archive]` on
  Dataview lines, and `onCompletion: archive` in TaskNotes frontmatter. The Obsidian Tasks and
  TaskNotes plugins don't archive on their own; tick tasks off in TaskForge.
- **Place reminders:** save places like "gym" or "home", then say "…when I get to the gym". You get
  a notification listing that place's open tasks when you arrive. Tasks completed elsewhere are skipped.
- **Your format:**
  - One file (`Inbox.md`, or `Daily/{date}.md`) with one Obsidian Tasks line per task, emoji or
    Dataview style.
  - One note per task, either as a single task line or as a TaskNotes note (status, priority,
    due date and time, tags and contexts in the frontmatter).
- **Galaxy Watch / Wear OS:** a tile and app that send what you say to the phone. Captures made
  away from the phone are queued and delivered when it's back in range.
- **Pebble (Round 2, Time Round, Time, Pebble 2, Time 2):** a watchapp that starts listening as
  soon as it opens and shows "Added 2 tasks to Inbox.md" when the phone has saved them. Parsing
  uses the same on-device model and writes the same formats, TaskNotes included.

## How it works

```
mic ─► on-device speech-to-text ─► Gemini Nano (or Gemma, or simple rules) ─► tasks ─► vault
                                     └─ copies out date/time/place words; the app's own code
                                        turns them into exact dates, with Nano's answer as a fallback
```

- **Speech:** Android's `SpeechRecognizer`, on-device when a language pack is installed. It keeps
  listening through short pauses and stops after about 1.5 seconds of silence.
- **Parsing:** [ML Kit's GenAI Prompt API](https://developers.google.com/ml-kit/genai) runs Gemini
  Nano through AICore. On phones without Nano you can import a Gemma model
  (`gemma3-1b-it-int4.task`, MediaPipe LLM Inference). With neither, a rule-based parser handles one
  task per note.
- **Dates:** the model copies out the phrase as spoken; `DateResolver`, `TimeResolver` and
  `RelativeTimeResolver` do the arithmetic, because small models are unreliable at it. When part of
  the phrase is left unexplained, the model's own date and time are used, within sanity limits.
- **Writing:** the vault folder is picked once through Android's folder picker (Storage Access
  Framework). Files are appended to or created; nothing is ever overwritten.
- **Places:** one geofence per saved place through Play services. Geofences are re-registered after
  a reboot or an app update.
- **Watch:** the `wear` module sends the transcript to the phone through the Wear OS Data Layer, and
  the phone's `WatchCaptureService` saves it and replies with the result.

## Building

Requirements: Android Studio (or the Android SDK with JDK 17+). The phone app needs Android 12+,
the watch app Wear OS 3+.

```bash
./gradlew :app:assembleDebug :wear:assembleDebug
adb -s <phone> install -r app/build/outputs/apk/debug/app-debug.apk
adb -s <watch> install -r wear/build/outputs/apk/debug/wear-debug.apk
```

Both apps must share the package name and signing key for the Data Layer to connect them; building
both on the same machine does this.

Tests cover the date, time, place and model-reply parsing:

```bash
./gradlew :app:testDebugUnitTest
```

## Installing and updating with Obtainium

Every `v1.2.3` tag builds signed APKs on GitHub Actions and attaches them to a
[release](https://github.com/Radixtrator/VoiceTasks/releases): `VoiceTasks-1.2.3-phone.apk` and
`VoiceTasks-1.2.3-wear.apk`.

In [Obtainium](https://github.com/ImranR98/Obtainium), add an app with the source URL
`https://github.com/Radixtrator/VoiceTasks` and set **Filter APKs by regular expression** to
`phone`, so it installs the phone APK and ignores the watch one. Obtainium then offers each new
release as an update. Install the watch APK with `adb` (Obtainium can't install to a watch).

To publish a release, tag a commit and push the tag:

```bash
git tag v1.2.3
git push origin v1.2.3
```

The version code comes from the tag (`v1.2.3` → 10203), so tags must keep going up.

**Signing:** releases are signed with the same debug keystore as local builds, so a GitHub
release installs over an `adb` build and back. The workflow reads it from the
`SIGNING_KEYSTORE_BASE64` repository secret; if that machine's keystore changes, update the secret:

```bash
base64 -w0 ~/.android/debug.keystore | gh secret set SIGNING_KEYSTORE_BASE64
```

## Setup on the phone

1. Open **Voice Tasks** and choose your vault folder.
2. Under **Where tasks go**, pick one file or a note per task, and the folder or file name.
3. Under **Parser**, check that Gemini Nano says *Ready*; tap *Download* if it offers one.
   Without Nano, import a Gemma `.task` model from
   [litert-community on Hugging Face](https://huggingface.co/litert-community).
4. Tap **Add Quick Settings tile**. On Samsung phones you can also map the side key: Settings ›
   Advanced features › Side button › Double press › Open app › **Quick Task**.
5. To open it like Google Assistant: tap **Set as digital assistant** and choose Voice Tasks as the
   default digital assistant app. It then opens with the assistant gesture (corner swipe or long
   press on Home or power, depending on the phone), from the lock screen too.
6. For place reminders: allow location (choose *Allow all the time*) and notifications, then add
   places by name, with your current location or coordinates pasted from Google Maps.

The **Test the parser** box at the bottom of the settings screen shows exactly what a sentence
would produce without writing anything.

## Setup on the watch

Install the watch app, then add the **Quick Task** tile, or map a key to it (on a Galaxy Watch:
Settings › Advanced features › Customize keys › Home key double press › **Quick Task**).

## Setup on a Pebble

Needs the Core Devices Pebble app on the phone (it supports PebbleKit 2) and Voice Tasks set up
as above.

1. In Voice Tasks on the phone, tap **Install on Pebble** and confirm in the Pebble app. Do this again
   after updating Voice Tasks. (Releases also have the watchapp as `VoiceTasks-…-pebble.pbw`.)
2. Open **Voice Tasks** on the watch once. The Pebble app asks whether Voice Tasks may talk to
   it; allow it.
3. Optional: in the watch's Settings › Quick Launch, put Voice Tasks on a long press.

Opening the app starts dictation, and no button press is needed after that: when recording ends, the
phone saves the note, the watch shows the result, then goes back to the watchface. Recording ends
2 seconds after you stop talking on PebbleOS builds with silence detection (added on 2026-12-16;
v4.48.4 doesn't have it), and after 15 seconds on older ones, where Select ends it sooner.

On the home screen:

- **Select** dictates.
- **Up** opens the last 5 notes. Open one to read or delete it (from the watch only, not from Obsidian).
- **Down** turns review on or off. With review on you see the text first: Up says it again, Select
  saves it, Down adds to it.

If the phone can't be reached or can't save, the note stays on the watch as "waiting". It goes out
after your next note or when the phone reconnects, and "tomorrow" still counts from when you said it.

Speech-to-text is done by the Pebble app; to speak either German or English, set its Settings ›
Speech Recognition › Spoken Language to **Automatic**. Voice Tasks only gets the text.

The watchapp's look, icons and several screens come from [Brain Dump](https://github.com/adrienthiery/pebble-brain-dump-app)
by Adrien Thiery, used with permission.

Build it yourself with the [Pebble SDK](https://developer.repebble.com/): `cd pebble && pebble build`.
Do that before building the phone app, which bundles the result.

## Limitations

- Dataview-style lines hold only a date, so they get no timed reminder; use the emoji style or
  TaskNotes for that. The Obsidian Tasks plugin itself ignores `⏰` (it is written before the priority and dates, so the plugin still reads those); TaskForge reads it.
- Repeating tasks ("every Monday") aren't supported yet.
- Spoken English and German only, one language per note. How well switching works depends on the
  phone's speech recognizer, and both speech packs must be installed. The app's own screens are in English.
- Google lists only English and Korean as tested languages for Gemini Nano's Prompt API, so German
  notes may be split or sorted less reliably. Dates and times are still worked out by the app.
- Pebble: dictation needs the phone connected, because the Pebble app turns speech into text. Only
  notes already turned into text can wait on the watch. The phone must be Android; iOS has no PebbleKit 2.
- Geofence arrivals can take a minute or two, and need location services on.

## License

MIT. See [LICENSE](LICENSE). The parts of `pebble/` taken from Brain Dump (its images, icons and
screen layouts) belong to Adrien Thiery and aren't covered by it.
