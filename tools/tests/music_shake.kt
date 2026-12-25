package com.vdl.kong520.ui

fun main() {
    var checks = 0
    fun expect(value: Boolean, message: String) {
        check(value) { message }
        checks++
    }
    val detector = MusicShake()
    expect(!detector.accept(2.8f, 2000), "threshold excluded")
    expect(!detector.accept(3f, 2000), "first event")
    expect(!detector.accept(3f, 2149), "events within 150 ms ignored")
    expect(!detector.accept(3f, 2150), "second event at interval")
    expect(detector.accept(3f, 2300), "third event triggers")
    expect(!detector.accept(3f, 2450), "cooldown first event")
    expect(!detector.accept(3f, 2600), "cooldown second event")
    expect(!detector.accept(3f, 2750), "cooldown suppresses third event")
    expect(!detector.accept(3f, 3500), "new window first")
    expect(!detector.accept(3f, 3650), "new window second")
    expect(!detector.accept(3f, 3800), "exact 1500 ms cooldown excluded")
    expect(!detector.accept(3f, 4000), "post cooldown first")
    expect(!detector.accept(3f, 4150), "post cooldown second")
    expect(detector.accept(3f, 4300), "post cooldown trigger")
    val window = MusicShake()
    expect(!window.accept(3f, 5000), "window first")
    expect(!window.accept(3f, 5500), "window second")
    expect(window.accept(3f, 6000), "exact 1000 ms window accepted")
    expect(!window.accept(3f, 8000), "expired window first")
    expect(!window.accept(3f, 9001), "expired window resets count")
    expect(!window.accept(3f, 9151), "expired window second")
    expect(window.accept(3f, 9301), "expired window third")
    println("PASS $checks music shake timing checks")
}
