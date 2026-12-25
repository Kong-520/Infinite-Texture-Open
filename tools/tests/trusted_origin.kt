package com.vdl.kong520.web

fun main() {
    var checks = 0
    fun expect(value: Boolean, message: String) {
        check(value) { message }
        checks++
    }
    val origin = checkNotNull(TrustedWebOrigin.from("https://Example.org/ui/index?a=%2f#old"))
    listOf("https://example.org", "https://EXAMPLE.org:443/a", "https://example.org/other?q=1").forEach {
        expect(origin.permits(it), "same origin $it")
    }
    listOf("http://example.org", "https://example.org:444", "https://example.org.other", "https://user@example.org",
        "https://example.org:0", "https://example.org:65536", "https://example.org/has space", "https://example.org\\other",
        "https://example.org/\nother", "javascript:alert(1)").forEach {
        expect(!origin.permits(it), "different or invalid origin $it")
    }
    expect(TrustedWebOrigin.documentIdentity("https://EXAMPLE.org:443/a/../ui?a=%2f#first") ==
        TrustedWebOrigin.documentIdentity("https://example.org/ui?a=%2f#second"), "fragment and normalized path identity")
    expect(TrustedWebOrigin.documentIdentity("https://example.org/ui?a=%2f") !=
        TrustedWebOrigin.documentIdentity("https://example.org/ui?a=%2F"), "raw query encoding retained")
    expect(TrustedWebOrigin.documentIdentity("https://example.org") == "https://example.org:443/", "empty path")
    val base = "https://example.org/ui/index?a=%2f#first"
    val redirects = mapOf("?b=%26" to "https://example.org/ui/index?b=%26", "#next" to "https://example.org/ui/index?a=%2f#next",
        "" to "https://example.org/ui/index?a=%2f", "../next?x=%20" to "https://example.org/next?x=%20",
        "/next" to "https://example.org/next", "//example.org/next" to "https://example.org/next",
        "https://other.org/next" to "https://other.org/next")
    redirects.forEach { (reference, expected) ->
        expect(TrustedWebOrigin.resolveHttps(base, reference) == expected, "redirect reference $reference")
    }
    expect(TrustedWebOrigin.resolveHttps(base, "http://example.org") == null, "HTTPS downgrade rejected")
    expect(TrustedWebOrigin.resolveHttps(base, "https://user@example.org") == null, "redirect credentials rejected")
    expect(TrustedWebOrigin.documentIdentity("https://[::1]/ui") == "https://[::1]:443/ui", "IPv6 identity")
    expect(TrustedWebOrigin.musicDocumentIdentity("http://Music.infinitex.icu#seed") ==
        TrustedWebOrigin.musicDocumentIdentity("http://music.infinitex.icu/"), "music empty path normalization")
    expect(TrustedWebOrigin.musicDocumentIdentity("HTTP://music.infinitex.icu:80/a/../?q=%2f#next") ==
        "http://music.infinitex.icu:80/?q=%2f", "music default port and raw query")
    expect(TrustedWebOrigin.musicDocumentIdentity("https://music.infinitex.icu") ==
        "https://music.infinitex.icu:443/", "music HTTPS identity")
    expect(TrustedWebOrigin.musicPermits("http://music.infinitex.icu/", "http://MUSIC.infinitex.icu:80/api/post"),
        "music POST same origin")
    listOf("https://music.infinitex.icu/api", "http://musicapi.infinitex.icu/api", "http://music.infinitex.icu:81/api",
        "http://user@music.infinitex.icu/api", "javascript:alert(1)").forEach {
        expect(!TrustedWebOrigin.musicPermits("http://music.infinitex.icu/", it), "music POST other origin $it")
    }
    listOf("about:blank", "data:text/plain,music", "javascript:void(0)", "music://play/1",
        "http:///missing-host", "https://music.infinitex.icu:65536", "http://bad host/").forEach {
        expect(TrustedWebOrigin.musicDocumentIdentity(it) == null, "non-HTTP or invalid music navigation $it")
    }
    println("PASS $checks trusted-origin checks")
}
