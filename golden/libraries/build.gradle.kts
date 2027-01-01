plugins {
    id("com.android.application")
}

android {
    namespace = "com.itechnika.hydroid.golden.libraries"
    compileSdk { version = release(37) { minorApiLevel = 2 } }

    defaultConfig {
        applicationId = "com.itechnika.hydroid.golden.libraries"
        minSdk = 24
        targetSdk = 37
        versionCode = 1
        versionName = "1.0"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    // What scripts/golden/gen_aapt2_table.py links with (LINK_FLAGS), as hydroid does no more than
    // the folders say.
    androidResources {
        additionalParameters += listOf(
            "--no-auto-version", "--no-version-vectors", "--no-version-transitions",
            "--no-resource-removal", "--no-resource-deduping",
        )
    }
    // Keep every resource, even unused ones: the golden dump walks all of R.
    buildTypes {
        debug { isMinifyEnabled = false }
    }
}

// Each version is exact. scripts/golden/gen_libraries.py writes what they bring to libraries.txt.
dependencies {
    implementation("androidx.appcompat:appcompat:1.8.0")
    implementation("com.google.android.material:material:1.14.0")
    androidTestImplementation("androidx.test:runner:1.6.2")
    androidTestImplementation("androidx.test.ext:junit:1.2.1")
}

// The libraries of the app in the order their res/ folders are merged in, the first over the
// others: "group:name:version", a tab and the .aar file (gen_libraries.py).
tasks.register("printLibraries") {
    val artifacts = configurations.named("debugRuntimeClasspath").map { classpath ->
        classpath.incoming.artifactView {
            attributes.attribute(Attribute.of("artifactType", String::class.java), "aar")
        }.artifacts
    }
    val libraries = artifacts.flatMap { it.resolvedArtifacts }.map { all ->
        all.map { "${it.id.componentIdentifier}\t${it.file}" }
    }
    doLast { libraries.get().forEach(::println) }
}
