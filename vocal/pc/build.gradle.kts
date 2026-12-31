plugins { kotlin("jvm") version "2.1.21"; id("org.jetbrains.kotlin.plugin.compose") version "2.1.21"; application }
dependencies {
    // 1.5.12 é a última versão que só depende do Maven Central; o app usa a mesma API.
    for (m in listOf("runtime:runtime", "ui:ui", "foundation:foundation", "material3:material3")) implementation("org.jetbrains.compose.$m-desktop:1.5.12")
    runtimeOnly("org.jetbrains.skiko:skiko-awt-runtime-linux-x64:0.7.85.4")
}
sourceSets["main"].kotlin.srcDirs("src", "../comum/src")
application { mainClass.set("vocal.TesteKt") }
tasks.named<JavaExec>("run") { workingDir = file(".."); maxHeapSize = "2g" }
