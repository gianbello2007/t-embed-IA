import org.jetbrains.kotlin.gradle.dsl.JvmTarget

plugins {
    id("org.jetbrains.kotlin.jvm")
}

kotlin { compilerOptions { jvmTarget.set(JvmTarget.JVM_17) } }
java {
    sourceCompatibility = JavaVersion.VERSION_17
    targetCompatibility = JavaVersion.VERSION_17
}

dependencies {
    api(libs.coroutines.core)
    testImplementation(kotlin("test"))
}

tasks.test {
    useJUnitPlatform()
    // The firmware on the simulator (docs/PHONE_APP.md, "Testes").
    val sim = providers.environmentVariable("TEMBED_SIM")
    val card = rootProject.file("../tests/sim/card")
    inputs.property("sim", sim.orElse(""))
    environment("TEMBED_CARD", card.path)
    environment("LC_ALL", "C.UTF-8")  // file names with accents
    outputs.upToDateWhen { false }
    testLogging {
        events("passed", "failed", "skipped")
        showStandardStreams = true
        exceptionFormat = org.gradle.api.tasks.testing.logging.TestExceptionFormat.FULL
    }
}
