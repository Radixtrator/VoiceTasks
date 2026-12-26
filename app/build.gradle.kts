plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.compose.compiler)
}

android {
    namespace = "com.voicetasks"
    compileSdk = 37

    defaultConfig {
        applicationId = "com.voicetasks"
        minSdk = 31
        targetSdk = 36
        // Release builds pass these from the git tag (see .github/workflows/release.yml).
        versionCode = providers.gradleProperty("versionCode").map(String::toInt).getOrElse(1)
        versionName = providers.gradleProperty("versionName").getOrElse("1.0")
        // Phones only; the Gemma runtime adds ~30 MB per ABI.
        ndk { abiFilters += "arm64-v8a" }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            // Signed with the debug key so the release APK installs directly. CI installs the same
            // debug keystore from a secret, so GitHub releases update local builds and vice versa.
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        compose = true
    }

    // The Gemma model is loaded from a file at runtime, never bundled.
    androidResources {
        noCompress += listOf("task", "litertlm")
    }
}

/** Puts the built Pebble watchapp, if there is one, in the app's assets so the app can install it. */
abstract class BundlePebbleApp : DefaultTask() {
    @get:InputFiles
    abstract val watchapp: ConfigurableFileCollection

    @get:OutputDirectory
    abstract val assets: DirectoryProperty

    @TaskAction
    fun bundle() {
        val target = assets.get().file("VoiceTasks.pbw").asFile
        target.delete()
        val source = watchapp.files.firstOrNull { it.exists() }
        if (source != null) source.copyTo(target) else logger.warn("No Pebble watchapp to bundle: run `pebble build` in pebble/ first")
    }
}

val bundlePebbleApp = tasks.register<BundlePebbleApp>("bundlePebbleApp") {
    watchapp.from(rootProject.file("pebble/build/pebble.pbw"))
}

androidComponents {
    onVariants { it.sources.assets?.addGeneratedSourceDirectory(bundlePebbleApp, BundlePebbleApp::assets) }
}

dependencies {
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.lifecycle.runtime.ktx)
    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(libs.androidx.documentfile)
    implementation(platform(libs.androidx.compose.bom))
    implementation(libs.androidx.ui)
    implementation(libs.androidx.material3)
    implementation(libs.mlkit.genai.prompt)
    implementation(libs.mediapipe.tasks.genai)
    implementation(libs.play.services.wearable)
    implementation(libs.pebblekit2.client)
    implementation(libs.play.services.location)
    implementation(libs.kotlinx.coroutines.play.services)

    testImplementation(libs.junit)
    // Real org.json for unit tests; android.jar only ships stubs.
    testImplementation(libs.org.json)
}
