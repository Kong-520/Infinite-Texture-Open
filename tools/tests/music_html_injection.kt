package com.vdl.kong520.web

fun main() {
    var checks = 0
    fun expect(value: Boolean, message: String) {
        check(value) { message }
        checks++
    }
    val document = "<!doctype html><HTML><HEAD lang=\"zh\"><script>startup()</script></HEAD></HTML>".toByteArray()
    val injected = MusicHtmlInjection.inject(document, "window.bridge=true;").toString(Charsets.UTF_8)
    expect(injected.contains("<HEAD lang=\"zh\"><script>window.bridge=true;</script><script>startup()"), "head injection")
    expect(injected.indexOf("window.bridge") < injected.indexOf("startup()"), "bridge precedes page scripts")
    expect(MusicHtmlInjection.inject("<body>plain</body>".toByteArray(), "x();").toString(Charsets.UTF_8) ==
        "<script>x();</script><body>plain</body>", "document without head receives prefix")
    val binary = byteArrayOf(0x0a, 0x80.toByte(), 0xff.toByte(), 0x20)
    val inserted = MusicHtmlInjection.inject(binary, "")
    expect(inserted.copyOfRange(17, inserted.size).contentEquals(binary), "non-UTF8 bytes remain untouched")
    val script = "window.bridge=true;"
    val hash = MusicHtmlInjection.scriptHash(script)
    expect(hash.startsWith("'sha256-") && hash.endsWith("'"), "script hash format")
    expect(MusicHtmlInjection.allowScriptHash("default-src 'self'; script-src 'self'; img-src data:", hash) ==
        "default-src 'self'; script-src 'self' $hash; img-src data:", "script-src hash")
    expect(MusicHtmlInjection.allowScriptHash("default-src 'self'; img-src data:", hash) ==
        "default-src 'self' $hash; img-src data:", "default-src fallback hash")
    val policies = MusicHtmlInjection.allowScriptHash("script-src 'self', default-src 'self'", hash)
    expect(policies == "script-src 'self' $hash, default-src 'self' $hash", "multiple policy hash")
    expect(MusicHtmlInjection.allowScriptHash("img-src data:", hash) == "img-src data:", "unrelated policy unchanged")
    expect(MusicHtmlInjection.allowScriptHash("SCRIPT-SRC 'self'", hash) == "SCRIPT-SRC 'self' $hash", "case-insensitive directive")
    expect(MusicHtmlInjection.allowScriptHash("script-src 'self'; script-src-elem 'self'; default-src 'none'", hash) ==
        "script-src 'self'; script-src-elem 'self' $hash; default-src 'none'", "script-src-elem precedence")
    println("PASS $checks music document-start script injection and CSP hash checks")
}
