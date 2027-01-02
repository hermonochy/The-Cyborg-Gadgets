# name: Sound meter
# icon: microphone
"""Shows loudness and spectrum of what the microphones hear."""
from watch import audio, display, dsp, system

system.keep_awake()
bars = [0.0] * 32

while True:
    sound = audio.listen(0.06)
    level = dsp.level(sound)
    spectrum = dsp.spectrum(sound)
    width, height = display.width(), display.height()
    display.clear("black")
    display.text("{:.0f} dB".format(level), width // 2, 10, "white", "huge", "center")
    step = width / len(bars)
    for index in range(len(bars)):
        # Four neighbouring frequencies to a bar.
        strength = max(spectrum[1 + index * 4:5 + index * 4]) ** 0.5 * 4
        bars[index] = max(strength, bars[index] * 0.8)
        length = int(min(1, bars[index]) * (height - 110))
        display.fill_rect(int(index * step) + 2, height - 20 - length, int(step) - 3, length, display.mix("accent", "red", index / len(bars)), 3)
    display.show()
